#pragma once

// What a sample is: tempo (loops), key (loops, chords) and note (one-shots, 808s).
// Offline, on the loader thread. Never on the audio thread.

#include <array>
#include <cstdint>

namespace ttmix::sampler
{
struct SampleInfo
{
    double bpm = 0.0;        // 0 = not a loop / unknown
    int keyTonic = -1;       // pitch class 0 = C .. 11, -1 = unknown
    bool keyMinor = false;
    float note = -1.0f;      // MIDI note (fractional) of a pitched one-shot, -1 = none
    int soundClass = -1;     // Tag of a one-shot by its sound (SoundClass.h), -1 = not classified
    float levelDb = -120.0f; // level of a one-shot's first 300 ms (dB), -120 = not measured
    std::array<float, 6> bands {}; // spectrum shares of a one-shot (SoundClass.h), all 0 = not measured
};

// Tempo from the autocorrelation of the onset curve (70..180 BPM). When the file holds a whole
// number of beats close to that tempo, the tempo is snapped to it (loops are cut on the beat).
double detectBpm (const float* mono, int64_t length, double sampleRate);

// Key by chroma and the Krumhansl-Kessler profiles. Returns false when there is too little tone.
bool detectKey (const float* mono, int64_t length, double sampleRate, int& tonic, bool& minor);

// Fundamental (YIN, 25..1500 Hz) of the steady part, about 80 ms after the attack. -1 when unpitched.
float detectNote (const float* mono, int64_t length, double sampleRate);

// All of the above, with the choices made for the kind of sample: one hit (short, or fewer than
// 4 attacks) gets a note; a loop gets tempo and key.
SampleInfo analyseSample (const float* mono, int64_t length, double sampleRate);

// Pitch class name with mode, e.g. "A" + minor.
const char* pitchClassName (int pc);

// Semitones (-6..+5) that move a sample in (tonic, minor) onto a song in (songTonic, songMinor),
// matching relative keys when the modes differ.
int semitonesToKey (int tonic, bool minor, int songTonic, bool songMinor);
} // namespace ttmix::sampler
