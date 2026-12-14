#pragma once

// Voice engine of Bep Anh Trung 2. Real-time rules: everything is allocated in prepare();
// noteOn/noteOff/render never allocate, lock or touch the disk.
//
// Threads:
//  - audio thread: setSnapshot, noteOn, noteOff, render
//  - disk thread:  serviceStreams (fills the voices' ring buffers from the files)
//  - UI thread:    padLevel, activeVoices (read-only atomics)

#include "Kit.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <vector>

namespace ttmix::sampler
{
class SamplerEngine
{
public:
    static constexpr int maxVoices = 64;
    static constexpr int ringFrames = 1 << 16; // per voice and channel, streamed part of a sample
    static constexpr int chunkFrames = 512;     // render() works in chunks of at most this

    void prepare (double sampleRate);
    void reset() noexcept;

    // Kit to play from now on. Must stay alive until the engine is given another one.
    void setSnapshot (const KitSnapshot* kit) noexcept { snapshot = kit; }
    const KitSnapshot* getSnapshot() const noexcept { return snapshot; }

    void noteOn (int slot, float velocity) noexcept;   // slot = pad index or previewSlot
    void noteOff (int slot) noexcept;
    void allNotesOff() noexcept;                        // releases everything quickly

    // Keys mode (snapshot->keys): the source pad played across the keyboard. Notes are moved
    // into the scale here; note-off finds the same note even if the scale changed meanwhile.
    void keyOn (int note, float velocity) noexcept;
    void keyOff (int note) noexcept;
    // Tempo from the host this block (0 = none: the kit's song tempo is used). Tape-synced pads
    // follow it.
    void setHostTempo (double bpm) noexcept { hostTempo = bpm; }
    // Quarter notes in a bar (host time signature; 4 when unknown). Lap o counts bars with it.
    void setBeatsPerBar (double beats) noexcept { beatsPerBar = beats > 0.0 ? beats : 4.0; }
    // Position of the DAW at the first sample of the block, in quarter notes, and the start of
    // the current bar (ppq < 0: transport stopped, the engine's own clock runs on). A Lap o pad
    // with a launch (next beat / bar) waits for the next line of this grid.
    void setTransport (double ppq, double barStartPpq) noexcept;
    double getGridBeat() const noexcept { return gridBeat; }

    // Modulation sources from MIDI and the host (0..1).
    void setModWheel (float v) noexcept { modWheel = v; }
    void setAftertouch (float v) noexcept { aftertouch = v; }
    void setMacro (int index, float v) noexcept
    {
        if (index >= 0 && index < numMacros)
            macros[(size_t) index] = v;
    }

    void setPitchBend (float amount) noexcept { bend = amount < -1.0f ? -1.0f : (amount > 1.0f ? 1.0f : amount); } // -1..1

    // Adds into outs[2 * o] (left) and outs[2 * o + 1] (right) for o < numPairs.
    // A pad routed to an output that is missing plays on output 0.
    void render (float* const* outs, int numPairs, int numSamples) noexcept;

    // Lay mau lai: records one pad after its FX (source = pad) or the whole kit (source = -1)
    // into a buffer made in prepare (maxCaptureSeconds). UI thread: start, stop, then take once
    // captureReady() (the audio thread confirms the stop; it also stops when the buffer is full).
    static constexpr double maxCaptureSeconds = 30.0;
    void startCapture (int source) noexcept;
    void stopCapture() noexcept { captureWanted.store (captureOff); }
    bool isCapturing() const noexcept { return captureWanted.load() != captureOff || captureRunning.load(); }
    bool captureReady() const noexcept { return captureDone.load(); }
    double capturedSeconds() const noexcept { return (double) captureLength.load() / sampleRate; }
    // Copies the recording (frames) and clears the ready flag. UI thread.
    void takeCapture (std::vector<float>& left, std::vector<float>& right);
    double getSampleRate() const noexcept { return sampleRate; }

    // Disk thread: one pass over the streaming voices. Returns true when it read something.
    bool serviceStreams() noexcept;
    // Sample the disk thread is reading right now (the GC must not free it).
    const SampleData* sampleInUseByDisk() const noexcept { return diskBusy.load(); }

    int activeVoices() const noexcept { return voicesActive.load (std::memory_order_relaxed); }
    float padLevel (int slot) const noexcept { return levels[(size_t) slot].load (std::memory_order_relaxed); }
    int underruns() const noexcept { return underrunCount.load (std::memory_order_relaxed); }

private:
    enum class Stage : uint8_t { Off, Attack, Decay, Sustain, Release, Kill };

    struct Voice
    {
        Stage stage = Stage::Off;
        int slot = -1;
        SampleData* sample = nullptr;
        double pos = 0.0, inc = 1.0;
        int64_t startFrame = 0, endFrame = 0, streamFrom = 0;
        float velocity = 1.0f, env = 0.0f;
        float gainL = 0.0f, gainR = 0.0f;   // smoothed per sample
        float cutoff = 20000.0f;            // smoothed per block
        float ic1[2] {}, ic2[2] {};         // SVF stage 1 state
        float ic1b[2] {}, ic2b[2] {};       // SVF stage 2 state (LP24)
        uint32_t age = 0;
        int pendingSlot = -1;               // note waiting for this voice to finish its fade
        float pendingVelocity = 0.0f;
        int pendingKey = -1;
        float pendingFrom = 0.0f, pendingTo = 0.0f;
        int keyNote = -1;                   // keys mode: the (scaled) note this voice plays
        float semis = 0.0f, targetSemis = 0.0f, glideStep = 0.0f; // keys pitch above the root
        SlotPlay play;                      // how the slot played when the note started
        int keyRoot = 60;                   // keys: root note of the zone this voice plays
        double time = 0.0;                  // seconds since the note started (mod envelopes)
        double lfoPhase[2] {};
        float lfoHold[2] {};                // random-step LFO value
        float noteRandom = 0.0f;            // -1..1, fixed per note
        float resonanceMod = 0.0f;
        bool released = false;
        bool gainSet = false;               // gains jump to target on the first block (keeps the attack)
        // Lap o: output frames since the loop last started; the old read head fading out.
        double loopClock = 0.0;
        double xfPos = 0.0;
        int xfLeft = 0, xfLength = 0;
    };

    // Shared between the audio thread and the disk thread, one per voice.
    struct StreamSlot
    {
        std::atomic<SampleData*> sample { nullptr };
        std::atomic<uint64_t> state { 0 };     // generation (24 bits) << 40 | frames filled up to
        std::atomic<int64_t> readPos { 0 };    // frames before this are no longer needed
        std::vector<float> ring[2];
    };

    static constexpr int stateShift = 40;
    static constexpr uint64_t filledMask = (uint64_t (1) << stateShift) - 1;

    void startVoice (int index, int slot, float velocity, int keyNote = -1, float fromSemis = 0.0f, float toSemis = 0.0f) noexcept;
    void renderChunk (float* const* outs, int numPairs, int numSamples) noexcept;
    SampleData* pickLayer (int slot, float velocity) noexcept;
    float nextRandom() noexcept; // -1..1
    void modValues (Voice&, const PadSettings&, double tempo, float* targets) noexcept;
    void startNote (int slot, float velocity, int keyNote, float fromSemis, float toSemis) noexcept;
    void noteOnNow (int slot, float velocity) noexcept;
    double nextLine (int mode, double from) const noexcept;   // next beat (1) or bar (2) line at or after `from`
    double currentTempo() const noexcept;
    void cancelPending (int slot) noexcept;
    int monoKeyVoice() const noexcept;
    void glideTo (Voice&, float semis) const noexcept;
    void stopVoice (Voice&, int index) noexcept;
    void seekStream (Voice&, int index) noexcept; // the disk thread reads on from v.pos
    void killVoice (Voice&) noexcept;
    int findVoice() noexcept;
    float frameAt (const Voice&, int index, int64_t frame, int ch, int64_t filled) const noexcept;

    double sampleRate = 44100.0;
    const KitSnapshot* snapshot = nullptr;
    std::array<Voice, maxVoices> voices {};
    std::array<StreamSlot, maxVoices> streams {};
    std::array<std::atomic<float>, numSlots> levels {};
    std::atomic<SampleData*> diskBusy { nullptr };
    std::atomic<int> voicesActive { 0 };
    std::atomic<int> underrunCount { 0 };
    std::vector<float> diskScratch[2];
    uint32_t ageCounter = 0;
    float bend = 0.0f, bendSmoothed = 0.0f;
    double hostTempo = 0.0;
    double beatsPerBar = 4.0;

    // Lap o hits waiting for their beat / bar line.
    struct Pending
    {
        int slot = -1;           // -1 = free
        int mode = 0;            // 1 = beat, 2 = bar
        float velocity = 0.0f;
        double target = 0.0;     // in quarter notes on the grid
    };
    static constexpr int maxPending = 16;
    std::array<Pending, maxPending> pending {};
    int numPending = 0;
    double gridBeat = 0.0, gridBarStart = 0.0;
    float modWheel = 0.0f, aftertouch = 0.0f;
    std::array<float, numMacros> macros {};
    std::array<uint8_t, numSlots> roundRobin {};
    uint32_t rngState = 0x9e3779b9u;
    double clockSeconds = 0.0;              // for LFOs that do not restart with the note

    // Pads with FX or sends play into their own bus first. 2 channels x chunkFrames each.
    std::vector<float> padBus;
    std::array<bool, numPads> routed {};
    std::vector<float> sendBus;
    static constexpr int captureOff = -2;
    std::vector<float> capture[2];
    std::atomic<int> captureWanted { captureOff };   // set by the UI
    std::atomic<bool> captureRunning { false }, captureDone { false };
    std::atomic<int64_t> captureLength { 0 };
    int captureSource = captureOff;                  // audio thread's copy for this chunk
    std::array<int8_t, 128> keyMap {};       // incoming note -> note played (-1 = not held)
    std::array<int8_t, 32> heldKeys {};      // played notes held, oldest first (mono/slide)
    int numHeld = 0;
    float killStep = 0.01f;
    float gainCoef = 0.01f;
};
} // namespace ttmix::sampler
