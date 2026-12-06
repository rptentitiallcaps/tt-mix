#pragma once

// LAP (note repeat): while pads are held they play again every step (1/4 .. 1/32, triplets too).
// With the DAW's transport running the repeats fall on its grid (beat position); without it
// they count from the press. Audio thread, no allocation.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace ttmix::sampler
{
class NoteRepeat
{
public:
    // Step lengths in quarter notes. Index stored with the project: never renumber.
    static constexpr std::array<double, 6> stepBeats { 1.0, 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0, 0.125 };
    static constexpr int numSteps = (int) stepBeats.size();
    static constexpr int defaultStep = 3; // 1/16
    static constexpr const char* stepNames[numSteps] = { "1/4", "1/8", "1/8T", "1/16", "1/16T", "1/32" };

    void setStep (int index) noexcept
    {
        index = std::clamp (index, 0, numSteps - 1);
        if (index == step)
            return;
        step = index;
        if (active && grid) // onto the new grid, from where the block starts
            nextBeat = std::ceil (blockPpq / beats() - 1.0e-9) * beats();
    }
    int getStep() const noexcept { return step; }
    double beats() const noexcept { return stepBeats[(size_t) step]; }

    // Start of each block: tempo, sample rate, and the host's beat position at the block's
    // first sample when its transport runs (negative: no grid, count from the press).
    void beginBlock (int64_t blockStartSample, double tempo, double sampleRate, double ppq) noexcept
    {
        blockStart = blockStartSample;
        samplesPerBeat = 60.0 / (tempo > 0.0 ? tempo : 120.0) * (sampleRate > 0.0 ? sampleRate : 44100.0);
        const bool wasGrid = grid;
        grid = ppq >= 0.0;
        blockPpq = grid ? ppq : 0.0;
        if (! active)
            return;
        if (grid)
        {
            // Transport just started, or jumped (a loop in the DAW): next line of the grid.
            if (! wasGrid || nextBeat < blockPpq - 1.0e-6 || nextBeat > blockPpq + 2.0 * beats() + 1.0e-6)
                nextBeat = std::ceil (blockPpq / beats() - 1.0e-9) * beats();
        }
        else if (wasGrid)
            nextSample = (double) blockStart + beats() * samplesPerBeat;
    }

    // The first pad went down (none was held), `offset` samples into the block. The press
    // itself plays at once; repeats follow.
    void start (int offset) noexcept
    {
        active = true;
        stepCounter = 0;
        if (grid)
        {
            const double at = blockPpq + offset / samplesPerBeat;
            nextBeat = std::ceil (at / beats() - 1.0e-9) * beats();
            if (nextBeat - at < 0.25 * beats()) // too close to the press: it would flam
                nextBeat += beats();
        }
        else
            nextSample = (double) (blockStart + offset) + beats() * samplesPerBeat;
    }

    void stop() noexcept { active = false; }
    bool isActive() const noexcept { return active; }

    void setSwing (float s) noexcept { swing = std::clamp (s, 0.0f, 0.75f); }
    float getSwing() const noexcept { return swing; }

    // Samples from `offset` in this block to the next repeat (0 = now).
    int samplesToNext (int offset) const noexcept
    {
        const double swingBeats = (swing > 0.0f && isOddNext()) ? (double) swing * 0.5 * beats() : 0.0;
        const double d = grid ? ((nextBeat + swingBeats) - blockPpq) * samplesPerBeat - offset
                              : (nextSample + swingBeats * samplesPerBeat) - (double) (blockStart + offset);
        return d <= 0.0 ? 0 : (int) std::min (1.0e9, std::ceil (d - 1.0e-6));
    }

    // MPC-style velocity groove: subtle accent on even grid steps, softer ghost feel on swung off-beats.
    float velocityScale() const noexcept
    {
        if (swing <= 0.01f)
            return 1.0f;
        return isOddNext() ? (1.0f - 0.24f * swing) : 1.0f;
    }

    // The repeat due at this point played: schedules the next.
    void fired() noexcept
    {
        ++stepCounter;
        if (grid)
            nextBeat += beats();
        else
            nextSample += beats() * samplesPerBeat;
    }

private:
    bool isOddNext() const noexcept
    {
        if (grid)
        {
            const int64_t idx = (int64_t) std::llround (nextBeat / beats());
            return (idx & 1) != 0;
        }
        return (stepCounter & 1) == 0;
    }

    int step = defaultStep;
    float swing = 0.0f;
    int64_t stepCounter = 0;
    bool active = false, grid = false;
    double samplesPerBeat = 22050.0, blockPpq = 0.0;
    int64_t blockStart = 0;
    double nextBeat = 0.0, nextSample = 0.0;
};
} // namespace ttmix::sampler
