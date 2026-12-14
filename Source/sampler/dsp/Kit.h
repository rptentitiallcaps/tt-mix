#pragma once

// Pad settings and the snapshot of a whole kit handed to the audio thread.
// Pad settings are kit data, not host parameters (128 pads x 15 settings would flood the DAW).

#include "SampleData.h"
#include "Stretch.h"
#include "PadFx.h"

#include <array>
#include <cstdint>

namespace ttmix::sampler
{
constexpr int numPads = 128;         // 16 pads x 8 banks
constexpr int padsPerBank = 16;
constexpr int previewSlot = numPads; // extra slot used to audition samples from the library
constexpr int keysSlot = numPads + 1; // the keys' own sound (piano...), apart from the pads
constexpr int keyZoneBase = numPads + 2; // a folder dropped on the keys: one sound per zone
constexpr int numKeyZones = 64;
constexpr int numSlots = keyZoneBase + numKeyZones;
constexpr int numOutputs = 16;       // stereo outputs: main + 15
constexpr int numChokeGroups = 8;

// Modulation of a pad. Values stored in kits: never renumber.
enum class ModSource : int { None = 0, Lfo1, Lfo2, Env1, Env2, Velocity, ModWheel, Aftertouch, Random,
                             Macro1, Macro2, Macro3, Macro4 };
constexpr int numModSources = 13;
enum class ModTarget : int { None = 0, Pitch, Cutoff, Volume, Pan, Resonance, Start };
constexpr int numModTargets = 7;
constexpr int numMacros = 4;
constexpr int modRoutesPerPad = 4;
constexpr int maxLayers = 4; // the pad's own sample + 3 more

struct LfoSettings
{
    int shape = 0;            // 0 sine, 1 triangle, 2 saw down, 3 square, 4 random steps
    float rateHz = 2.0f;      // 0.05..30 when free
    bool sync = false;        // rate from the song tempo
    int division = 4;         // sync: 0 = 4 bars, 1 = 2 bars, 2 = 1 bar, 3 = 1/2, 4 = 1/4, 5 = 1/8, 6 = 1/16, 7 = 1/32
    bool retrigger = true;    // restarts with each note
};

struct ModEnvSettings
{
    float attackMs = 5.0f;    // 0..5000
    float decayMs = 300.0f;   // 5..10000 (falls to 0)
};

struct ModRoute
{
    int source = 0;           // ModSource
    int target = 0;           // ModTarget
    float amount = 0.0f;      // -1..1 of the target's range
};

struct VelocityRange
{
    int lo = 0, hi = 127;
};

struct PadSettings
{
    float start = 0.0f, end = 1.0f;     // fraction of the sample
    float tune = 0.0f;                  // semitones, -24..24
    float fine = 0.0f;                  // cents, -100..100
    float gainDb = 0.0f;                // -60..12
    float pan = 0.0f;                   // -1..1
    float attackMs = 0.5f;              // 0.3..2000
    float decayMs = 2000.0f;            // 5..10000
    float sustain = 1.0f;               // 0..1
    float releaseMs = 80.0f;            // 5..5000
    float cutoffHz = 20000.0f;          // 40..20000 (20000 = open)
    float resonance = 0.0f;             // 0..1
    int filterMode = 0;                 // 0 = LP12, 1 = LP24, 2 = HP12, 3 = BP12
    float velToVol = 0.7f;              // 0..1
    int choke = 0;                      // 0 = none, 1..8
    bool mono = false;                  // a new hit on this pad cuts the previous one
    bool oneShot = true;                // plays to the end, ignores note-off
    bool phaseInvert = false;           // auto/manual polarity invert (e.g. Kick/808 phase align)
    int output = 0;                     // 0 = main, 1..15 = extra outputs
    int loopBars = 0;                   // Lap o: 0 = off, else loopLengthBars index (loops while held)
    int loopStart = 0;                  // Lap o launch: 0 = at once, 1 = next beat, 2 = next bar

    // Co gian (stretch)
    int stretch = 0;                    // StretchMode
    bool sync = false;                  // follow the song tempo
    float sourceBpm = 0.0f;             // tempo of the sample, 0 = detected
    bool followKey = false;             // move to the song key (shortest way)
    GrainSettings grain;                // Hat

    // Dieu che (modulation)
    std::array<LfoSettings, 2> lfo {};
    std::array<ModEnvSettings, 2> modEnv {};
    std::array<ModRoute, modRoutesPerPad> mod {};

    // Lop (layers): velocity range of the pad's sample (0) and of the extra layers (1..3).
    // Layers whose range holds the velocity take turns (round robin).
    std::array<VelocityRange, maxLayers> layerVel {};
};

// Lap o: the pad's region repeats every N bars of the song while the pad is held. Index stored
// in kits: never renumber. 0 = off.
inline constexpr std::array<double, 6> loopLengthBars { 0.0, 0.25, 0.5, 1.0, 2.0, 4.0 };
constexpr int numLoopLengths = (int) loopLengthBars.size();
constexpr int numLoopStarts = 3;

// Frames (at sampleRate) of one loop: bars at the tempo, beatsPerBar quarter notes in a bar.
inline double loopPeriodFrames (int loopBars, double tempo, double beatsPerBar, double sampleRate) noexcept
{
    if (loopBars <= 0 || loopBars >= numLoopLengths)
        return 0.0;
    const double bpm = tempo > 0.0 ? tempo : 120.0;
    const double beats = beatsPerBar > 0.0 ? beatsPerBar : 4.0;
    return loopLengthBars[(size_t) loopBars] * beats * 60.0 / bpm * sampleRate;
}

// Range of each mod target at amount 1.
constexpr float modPitchRange = 24.0f;    // semitones
constexpr float modCutoffRange = 5.0f;    // octaves
constexpr float modVolumeRange = 24.0f;   // dB
constexpr float modVolumeBoostMax = 6.0f; // dB: modulation may cut by the full range but boost only this much
inline float volumeModDb (float mod) noexcept
{
    const float db = mod * modVolumeRange;
    return db < -modVolumeRange ? -modVolumeRange : (db > modVolumeBoostMax ? modVolumeBoostMax : db);
}


// Keys mode: one pad's sample played across the keyboard.
struct KeysSettings
{
    bool enabled = false;     // on: every MIDI note plays the keys, not the pads
    int sourcePad = 0;
    int rootNote = 60;        // the note that plays the sample at its own pitch
    int mode = 0;             // 0 = poly, 1 = mono, 2 = slide (legato, no retrigger)
    float glideMs = 60.0f;    // 0..2000, mono and slide
    int scale = 0;            // Scale (Scales.h)
    int scaleKey = 0;         // 0 = C
    int bendRange = 2;        // semitones, 0..24
    bool multi = false;       // multi-sample: the pads of the source pad's bank share the keyboard,
                              // each from its detected note (zones below)
    bool split = true;        // on: notes below keysSplitNote still play the pads (one MIDI track
                              // plays drums and keys); off: every note plays the keys
    bool followSong = false;  // the scale lock takes the song's key (and major / minor when off)
    int output = 0;           // 0 = main (1-2), 1..15 = extra stereo outputs (Out 7 = 6)
};

// Scale lock the keys play with: their own, or the song's key when they follow it.
inline void keysScaleFor (const KeysSettings& k, int songKey, bool songMinor, int& scale, int& key) noexcept
{
    scale = k.scale;
    key = k.scaleKey;
    if (! k.followSong || songKey < 0)
        return;
    key = songKey;
    if (scale == 0)
        scale = songMinor ? 5 : 4; // Scale::Minor / Scale::Major
}

// With split keys, the pads keep C1..D#2 (bank A) and everything below; the keys start at E2.
constexpr int keysSplitNote = 52;

// Root note for the keys from a sample's analysis (-1 = unknown), kept within C2..C6.
inline int rootNoteFor (const SampleInfo& info) noexcept
{
    int root = -1;
    if (info.note >= 0.0f)
        root = (int) (info.note + 0.5f);
    else if (info.keyTonic >= 0)
        root = 60 + info.keyTonic - (info.keyTonic > 6 ? 12 : 0);
    if (root < 0)
        return -1;
    while (root < 36)
        root += 12;
    while (root > 84)
        root -= 12;
    return root;
}

// Where a MIDI note goes.
enum class NoteRoute { Pad, Keys };
inline NoteRoute routeNote (int note, const KeysSettings& k) noexcept
{
    if (! k.enabled)
        return NoteRoute::Pad;
    return k.split && note < keysSplitNote ? NoteRoute::Pad : NoteRoute::Keys;
}

// The song: tempo when the DAW gives none (standalone), and key the samples follow.
struct SongSettings
{
    double tempo = 120.0;     // 40..240
    int key = -1;             // pitch class, -1 = none
    bool minor = true;
    int genreIndex = 0;       // active GenrePreset index for GỢI Ý locking
};

// How a slot plays its sample in the snapshot (worked out on the message thread).
struct SlotPlay
{
    bool baked = false;       // the sample is a render: tempo and tune are already in it
    float extraSemis = 0.0f;  // key shift played in real time (tape)
    float tapeBpm = 0.0f;     // tape sync: speed = song tempo / tapeBpm (0 = off)
};

// Default note of a pad: bank A pad 1 = C1 (36), counting up through the banks and wrapping
// past 127 so all 128 pads have a note.
inline int defaultNoteForPad (int pad) noexcept { return (36 + pad) % 128; }

struct KitSnapshot
{
    std::array<PadSettings, numSlots> pads {};
    std::array<SampleData*, numSlots> samples {};
    std::array<int16_t, 128> noteToPad {}; // -1 = no pad
    KeysSettings keys;
    std::array<SlotPlay, numSlots> play {};
    double songTempo = 120.0; // used when the host gives no tempo

    // Extra layers of each slot (index 1..3 of PadSettings::layerVel), null = none.
    std::array<std::array<SampleData*, maxLayers - 1>, numSlots> layers {};

    // Multi-sample keys: for each played note, the pad and its root note (-1 = no zone).
    std::array<int16_t, 128> zonePad {};
    std::array<int8_t, 128> zoneRoot {};
    bool keyZones = false;    // the zones are the keys' own sounds (a folder), not the pads
    int songKey = -1;         // the song's key, for keys that follow it (keysScaleFor)
    bool songMinor = true;

    // FX: settings and the running chain of each pad (null = no FX), and the 2 send buses.
    std::array<PadFxSettings, numPads> fx {};
    std::array<FxChain*, numPads> fxChain {};
    std::array<std::array<FxSlotSettings, fxSlotsPerPad>, numSends> sendFx {};
    std::array<FxChain*, numSends> sendChain {};

    KitSnapshot()
    {
        noteToPad.fill (-1);
        zonePad.fill (-1);
        zoneRoot.fill (0);
        for (int p = 0; p < numPads; ++p)
            noteToPad[(size_t) defaultNoteForPad (p)] = (int16_t) p;
        pads[previewSlot].oneShot = true;
        pads[previewSlot].mono = true;
    }
};
} // namespace ttmix::sampler
