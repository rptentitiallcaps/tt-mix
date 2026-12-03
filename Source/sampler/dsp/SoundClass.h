#pragma once

// What a one-shot is, from the sound itself: a few measures of its shape (attack, decay, how low,
// how bright, how many hits at the start, does the pitch fall) and simple rules on them.
// Offline, on the loader thread. Never on the audio thread.

#include "SampleTags.h"

#include <array>
#include <cstdint>

namespace ttmix::sampler
{
struct SoundFeatures
{
    double seconds = 0.0;
    float attackMs = 0.0f;       // start of the sound to its loudest 5 ms
    float decaySeconds = 0.0f;   // loudest point to 30 dB below it (or to the end)
    float sustain = 0.0f;        // level 250..500 ms after the peak / the peak (0 if shorter)
    float brightHz = 0.0f;       // RMS frequency of the first 150 ms (higher = brighter, noise ~ sr / 4)
    float lowRatio = 0.0f;       // share of the energy under ~120 Hz, first 300 ms
    float bodyRatio = 0.0f;      // share of the energy in 150..400 Hz, first 300 ms (snare body)
    int earlyHits = 0;           // hits in the first 60 ms (a clap has 3 or more)
    float pitchDropSemis = 0.0f; // fall of the low pitch from 5..30 ms to 60..150 ms (kicks fall)
    bool pitched = false;        // the analysis found a note
    float levelDb = -120.0f;     // RMS of the first 300 ms in dB (full scale = 0), -120 = not measured
    std::array<float, 6> bands {}; // share of the energy per band (sums to 1): <120, <400, <1.5k, <5k, <10k, above
};

constexpr int numBands = 6;

SoundFeatures measureSound (const float* mono, int64_t length, double sampleRate, float note);

// The kind of one-shot the features describe (Tag::Other: no idea).
Tag classifySound (const SoundFeatures&, float note);

// Name and sound together: the name wins when it says something, unless the sound clearly says
// otherwise (a drum name on a long tonal sound), and a vague name (KEYS) takes the sound's
// more precise instrument.
Tag combineTags (Tag fromName, Tag fromSound, double seconds);
} // namespace ttmix::sampler
