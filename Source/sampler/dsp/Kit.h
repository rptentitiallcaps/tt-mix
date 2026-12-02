#pragma once

// Pad settings and the snapshot of a whole kit handed to the audio thread.
// Pad settings are kit data, not host parameters (128 pads x 15 settings would flood the DAW).

#include "SampleData.h"
#include "Stretch.h"

#include <array>
#include <cstdint>

namespace ttmix::sampler
{
constexpr int numPads = 128;         // 16 pads x 8 banks
constexpr int padsPerBank = 16;
constexpr int previewSlot = numPads; // extra slot used to audition samples from the library
constexpr int numSlots = numPads + 1;
constexpr int numOutputs = 16;       // stereo outputs: main + 15
constexpr int numChokeGroups = 8;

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
    float velToVol = 0.7f;              // 0..1
    int choke = 0;                      // 0 = none, 1..8
    bool mono = false;                  // a new hit on this pad cuts the previous one
    bool oneShot = true;                // plays to the end, ignores note-off
    int output = 0;                     // 0 = main, 1..15 = extra outputs

    // Co gian (stretch)
    int stretch = 0;                    // StretchMode
    bool sync = false;                  // follow the song tempo
    float sourceBpm = 0.0f;             // tempo of the sample, 0 = detected
    bool followKey = false;             // move to the song key (shortest way)
    GrainSettings grain;                // Hat
};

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
};

// The song: tempo when the DAW gives none (standalone), and key the samples follow.
struct SongSettings
{
    double tempo = 120.0;     // 40..240
    int key = -1;             // pitch class, -1 = none
    bool minor = true;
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

    KitSnapshot()
    {
        noteToPad.fill (-1);
        for (int p = 0; p < numPads; ++p)
            noteToPad[(size_t) defaultNoteForPad (p)] = (int16_t) p;
        pads[previewSlot].oneShot = true;
        pads[previewSlot].mono = true;
    }
};
} // namespace ttmix::sampler
