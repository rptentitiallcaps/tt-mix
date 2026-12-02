#pragma once

// Co gian: offline renders that change the length (tempo) and the pitch of a sample apart.
// Run on the loader threads, never on the audio thread. "Bang" (tape) is not here: it is plain
// resampling and plays in real time in the engine.

#include <cstdint>
#include <vector>

namespace ttmix::sampler
{
// Values are stored in kits: never renumber.
enum class StretchMode : int
{
    Tape = 0,   // Bang: speed and pitch together (real time)
    Beat = 1,   // slices stay as they are, moved to the new grid
    Tonal = 2,  // Giu tong: phase vocoder with phase locking, transients reset
    Voice = 3,  // Giong: pitch-synchronous overlap-add, keeps the formants
    Grain = 4   // Hat: granular cloud
};
constexpr int numStretchModes = 5;

struct GrainSettings
{
    float sizeMs = 80.0f;    // 10..500
    float density = 4.0f;    // grains overlapping, 1..8
    float spread = 0.1f;     // random position, 0..1
    bool reverse = false;
    bool freeze = false;     // every grain from the same place (freezeAt)
    float freezeAt = 0.0f;   // fraction of the sample
};

struct StretchJob
{
    StretchMode mode = StretchMode::Tonal;
    double timeRatio = 1.0;  // output length / input length (0.25..4)
    double semitones = 0.0;  // -24..24
    GrainSettings grain;
};

// in[0..numChannels) hold `length` frames. out[0..numChannels) are resized to the new length.
// Returns false (out untouched) for a bad job.
bool renderStretch (const std::vector<float>* in, int numChannels, int64_t length, double sampleRate,
                    const StretchJob&, std::vector<float>* out);
} // namespace ttmix::sampler
