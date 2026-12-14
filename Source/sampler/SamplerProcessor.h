#pragma once

// Bep Anh Trung 2: sampling instrument (VSTi) sharing the core of Bep Anh Trung.
// Samples are read from the user's pack folders (start in memory, rest streamed from disk).

#include "KitModel.h"
#include "PackLibrary.h"
#include "dsp/NoteRepeat.h"
#include "dsp/PatternPlayer.h"
#include "dsp/SamplerEngine.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>

#include <deque>

namespace ttmix::sampler
{
// Parameter IDs are permanent once released (old projects depend on them).
namespace ids
{
    inline constexpr const char* outGain = "out_gain";
    inline constexpr const char* macro[4] = { "macro1", "macro2", "macro3", "macro4" };
}

class SamplerProcessor : public juce::AudioProcessor
{
public:
    SamplerProcessor();
    ~SamplerProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    using AudioProcessor::processBlock;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.5; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // Plays a file from the library once (the preview slot), at the song's tempo (loops) and key
    // (loops and pitched sounds). Message thread.
    void preview (const juce::File&, bool loop = false, bool pitched = false);
    void stopPreview()
    {
        previewPath = {}; // a sample still loading must not start after the stop
        previewRequest.store (2);
    }
    // Plays part of a file (a chop slice); the file is loaded whole. Message thread.
    void previewSlice (const juce::File&, float start, float end);

    // A pad hit from the UI (always the pad, also in keys mode). Message thread.
    void triggerPad (int pad, bool down, float velocity = 0.85f);
    // Lock-free panic stop: immediately silences all pads, loops, previews & held keys on audio thread.
    void stopAllSound() noexcept;
    // Flag a pad to auto-select Gate (oneShot = false) if the newly loaded sample is long (>= 1.5 s) or a loop.
    void markAutoGateOnLoad (int pad) noexcept
    {
        if (pad >= 0 && pad < numPads)
            autoGateOnLoad[(size_t) pad] = true;
    }
    // A note of the keys from the UI (on-screen or computer keyboard), never a pad. velocity 0 = off.
    void playKey (int note, float velocity);
    // LAP (note repeat): held pads (UI and MIDI) play again every step (NoteRepeat::stepBeats).
    void setRepeat (bool on) { repeat.store (on); }
    bool getRepeat() const noexcept { return repeat.load(); }
    void setRepeatStep (int i) { repeatStep.store (juce::jlimit (0, NoteRepeat::numSteps - 1, i)); }
    int getRepeatStep() const noexcept { return repeatStep.load(); }
    void setRepeatSwing (float s) { repeatSwing.store (juce::jlimit (0.0f, 0.75f, s)); }
    float getRepeatSwing() const noexcept { return repeatSwing.load(); }

    // Tab VE pattern sequencer controls (thread-safe).
    void setPatternPlaying (bool on) noexcept { patternPlaying.store (on, std::memory_order_release); }
    bool isPatternPlaying() const noexcept { return patternPlaying.load (std::memory_order_acquire); }
    void setPatternRecording (bool on) noexcept { patternRecording.store (on, std::memory_order_release); }
    bool isPatternRecording() const noexcept { return patternRecording.load (std::memory_order_acquire); }
    void setPatternSwing (float s) noexcept { patternSwing.store (juce::jlimit (0.0f, 0.75f, s), std::memory_order_relaxed); }
    float getPatternSwing() const noexcept { return patternSwing.load (std::memory_order_relaxed); }
    int getPatternStep() const noexcept { return patternStep.load (std::memory_order_relaxed); }
    void requestPatternSlot (int slot) noexcept
    {
        requestedPatternSlot.store (juce::jlimit (0, numPatternSlots - 1, slot), std::memory_order_release);
    }
    int getPlayingPatternSlot() const noexcept { return playingPatternSlot.load (std::memory_order_relaxed); }
    int getPendingPatternSlot() const noexcept { return pendingPatternSlot.load (std::memory_order_relaxed); }
    int importRecentToPattern();
    juce::File exportPatternMidi (int filterOutput = -1);
    juce::File exportSingleTrackMidi (int rowIndex); // >= 0: pad row, -1: PHIM lane
    juce::File exportPatternWav (int bars = 1);      // 1-click offline 24-bit WAV loop bounce for DAW drag
    // The keys' own sound: the root note follows the sample once it is analysed. Message thread.
    void assignKeysSound (const juce::File&, Tag);
    // Several sounds on the keys (a folder dropped on them): each on the note in its name
    // ("Cello_C3"), or the note it plays; notes between take the nearest sound. Message thread.
    struct KeysLoad
    {
        int sounds = 0, lowest = -1, highest = -1;
    };
    KeysLoad assignKeysFiles (const juce::Array<juce::File>&);
    static juce::Array<juce::File> soundsIn (const juce::File& folder); // sorted by name
    juce::String keysSoundName() const;    // the keys' sound or folder, empty: none
    // MIDI learn for the macros: the next CC moved is bound to macro i (-1 cancels).
    void learnMacro (int i) { learning.store (i); }
    int getLearning() const noexcept { return learning.load(); }
    int getMacroCC (int i) const noexcept { return macroCC[(size_t) i].load(); }
    void clearMacroCC (int i) { macroCC[(size_t) i].store (-1); }

    // Ghi lai y tuong: the notes played in the last 60 s (host MIDI and pad clicks).
    int notesInLastMinute() const;
    juce::File keepLastMinute();           // a .mid in the temp folder (none: no notes)

    // Lay mau lai: writes the engine's recording as a WAV (silence trimmed) in
    // Documents/Bep Anh Trung 2/Resample and returns it (none: nothing heard).
    juce::File saveRecording (const juce::String& name);

    // UI choices kept with the project: pad layout (keylayout::PadLayout), computer keyboard on.
    std::atomic<int> padLayout { 0 };
    std::atomic<bool> computerKeys { true };

    // Host tempo seen by the last block (0 = none).
    double getHostBpm() const noexcept { return hostBpm.load(); }

    juce::AudioProcessorValueTreeState state;
    juce::MidiKeyboardState keyboard; // pads clicked in the UI and notes from the host
    SamplerEngine engine;
    PackLibrary library;
    KitModel kit { engine };

private:
    class DiskThread : public juce::Thread
    {
    public:
        explicit DiskThread (SamplerEngine& e) : juce::Thread ("BAT2 disk"), engine (e) {}
        void run() override
        {
            while (! threadShouldExit())
                if (! engine.serviceStreams())
                    wait (2);
        }

    private:
        SamplerEngine& engine;
    };

    // Moves the macro parameters to the values set by learned CCs (message thread).
    class CcTimer : public juce::Timer
    {
    public:
        explicit CcTimer (SamplerProcessor& p) : owner (p) {}
        void timerCallback() override
        {
            owner.applyCcValues();
            owner.drainNotes();
            owner.drainRecordedSteps();
            owner.pollMcpCommands();
        }

    private:
        SamplerProcessor& owner;
    };
    void applyCcValues();
    void drainNotes();
    void drainRecordedSteps();
    void pollMcpCommands();
    void publishPatternBank (const PatternBank& b);

    struct NoteEvent
    {
        double time = 0.0;   // seconds on the audio clock
        int note = 0;
        float velocity = 0.0f; // 0 = note off
    };

    static BusesProperties makeBuses();
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    DiskThread disk { engine };
    std::atomic<float>* outGainDb = nullptr;
    std::array<std::atomic<float>*, numMacros> macroValue {};
    std::array<std::atomic<int>, numMacros> macroCC { -1, -1, -1, -1 };
    std::array<std::atomic<float>, numMacros> ccPending { -1.0f, -1.0f, -1.0f, -1.0f }; // -1 = none
    std::atomic<int> learning { -1 };
    float aftertouchPoly = 0.0f, aftertouchChannel = 0.0f;
    CcTimer ccTimer { *this };
    juce::AbstractFifo noteFifo { 2048 };
    std::array<NoteEvent, 2048> noteEvents {};
    std::deque<NoteEvent> recentNotes;      // message thread
    std::atomic<double> audioClock { 0.0 };
    int64_t samplesPlayed = 0;
    double currentRate = 44100.0;
    void pushNote (double time, int note, float velocity) noexcept;
    std::atomic<int> previewRequest { 0 }; // 1 = start, 2 = stop
    juce::AbstractFifo padFifo { 128 };     // UI pad hits: velocity (0..127) << 16 | pad * 2 + (down ? 1 : 0)
    std::array<int, 128> padEvents {};
    juce::AbstractFifo keyFifo { 128 };     // UI keys: note << 8 | velocity (0..127, 0 = off)
    std::array<int, 128> keyEvents {};
    std::atomic<bool> repeat { false };
    std::atomic<int> repeatStep { NoteRepeat::defaultStep };
    std::atomic<float> repeatSwing { 0.0f };
    std::array<float, numPads> uiHeld {};   // audio thread: velocity of pads held in the UI (0 = up)
    std::array<float, numPads> midiHeld {}; // audio thread: velocity of pads held by MIDI notes
    int numHeld = 0;                        // pads held by either
    NoteRepeat repeater;
    PatternPlayer patternPlayer;
    std::array<PatternBank, 2> patternBankBuf {};
    std::atomic<int> patternReadIdx { 0 };
    std::atomic<int> requestedPatternSlot { 0 };
    std::atomic<int> playingPatternSlot { 0 };
    std::atomic<int> pendingPatternSlot { -1 };
    std::atomic<bool> patternPlaying { false };
    std::atomic<bool> patternRecording { false };
    std::atomic<float> patternSwing { 0.0f };
    std::atomic<int> patternStep { -1 };
    struct RecHit { int pad = 0; int step = 0; uint8_t vel = 100; };
    juce::AbstractFifo recFifo { 128 };
    std::array<RecHit, 128> recEvents {};
    void pushRecHit (int pad, uint8_t vel) noexcept;
    void holdPad (std::array<float, numPads>& which, int pad, float velocity, int offset) noexcept;
    bool keysAutoRoot = false;              // message thread
    bool zoneOctaveCheck = false;           // message thread: fix the zones' octave once they load
    void checkZoneOctave();
    std::atomic<double> hostBpm { 0.0 };
    std::atomic<int> statesPending { 0 };   // setStateInformation calls waiting for the message thread
    std::atomic<bool> stopAllRequested { false };
    std::array<bool, numPads> autoGateOnLoad {}; // message thread only
    juce::String previewPath;
    float outGainSmoothed = 1.0f, gainCoef = 0.01f;
    int mcpSlot = -1;
    uint32_t mcpLastSeq = 0;
    double lastSeqPpq = -1.0;

    JUCE_DECLARE_WEAK_REFERENCEABLE (SamplerProcessor)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SamplerProcessor)
};
} // namespace ttmix::sampler
