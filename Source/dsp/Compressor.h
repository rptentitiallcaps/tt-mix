#pragma once

#include <atomic>

namespace ttmix::dsp
{
// Feed-forward compressor, stereo-linked peak detector, soft knee, parallel mix.
class Compressor
{
public:
    struct Params
    {
        float thresholdDb = -18.0f;
        float ratio = 3.0f;
        float attackMs = 10.0f;
        float releaseMs = 100.0f;
        float kneeDb = 6.0f;
        float makeupDb = 0.0f;
        float mix = 1.0f; // 0..1
        bool fetMode = false; // 1176-style microsecond attack & punchy knee
    };

    // Static gain reduction in dB (positive number) for an input level in dBFS.
    static float gainReductionDb (float levelDb, const Params& p) noexcept;

    void prepare (double sampleRate) noexcept;
    void reset() noexcept;
    void setParams (const Params& p) noexcept;
    void process (float* const* channels, int numChannels, int numSamples) noexcept;

    // Largest gain reduction since the last call (dB, positive). Safe from any thread.
    float popGainReductionDb() noexcept { return grMeter.exchange (0.0f); }

private:
    double sampleRate = 44100.0;
    Params params;
    float attackCoef = 0.0f, releaseCoef = 0.0f;
    float envDb = 0.0f;
    float makeupGain = 1.0f, makeupTarget = 1.0f;
    float mixCur = 1.0f, mixTarget = 1.0f;
    float smoothStep = 0.001f;
    std::atomic<float> grMeter { 0.0f };
};
} // namespace ttmix::dsp
