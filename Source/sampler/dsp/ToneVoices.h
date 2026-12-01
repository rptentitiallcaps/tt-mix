#pragma once

// Phase 0 test voices for Bep Anh Trung 2: a small polyphonic sine/triangle tone so the
// instrument can be checked in a DAW (MIDI in, sound out) before the sample engine exists.
// Real-time safe: fixed voice pool, no allocation after construction, no locks.

#include <array>
#include <cstdint>

namespace ttmix::sampler
{
class ToneVoices
{
public:
    static constexpr int maxVoices = 16;

    void prepare (double sampleRate) noexcept;
    void reset() noexcept;

    void noteOn (int note, float velocity) noexcept;  // velocity 0..1
    void noteOff (int note) noexcept;
    void allNotesOff() noexcept;

    // Adds the voices into left/right (stereo, same signal). gainLinear is smoothed.
    void render (float* left, float* right, int numSamples, float gainLinear) noexcept;

    int activeVoices() const noexcept;

private:
    struct Voice
    {
        int note = -1;
        float velocity = 0.0f;
        double phase = 0.0, increment = 0.0;
        float env = 0.0f;
        bool releasing = false;
        uint32_t age = 0;
    };

    std::array<Voice, maxVoices> voices {};
    double sampleRate = 44100.0;
    float attackStep = 0.0f, releaseCoeff = 0.0f;
    float gainSmoothed = 1.0f, gainCoeff = 0.0f;
    uint32_t counter = 0;
};
} // namespace ttmix::sampler
