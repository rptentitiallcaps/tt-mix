#pragma once

#include "Oversampler.h"

#include <array>
#include <atomic>
#include <vector>

namespace ttmix::dsp
{
// Look-ahead peak limiter.
// Gain path: required gain -> sliding minimum over the look-ahead window -> release
// smoothing -> moving average over the same window. The moving average guarantees the
// gain has fully reached its target when the peak leaves the delay line, so the output
// stays under the ceiling without hard clipping (a final clamp only catches rounding).
// The delay is always running, also when the limiter is off, so latency never changes.
// Peaks are detected between samples too (4x, Lanczos-8 interpolation), so the ceiling holds
// as a true-peak (dBTP) ceiling, not only on the stored samples.
class Limiter
{
public:
    struct Params
    {
        bool enabled = true;
        float inputGainDb = 0.0f;
        float ceilingDb = -1.0f;
        float releaseMs = 50.0f;
        bool autoRelease = false;
        int style = 0; // 0 = Transparent, 1 = Punchy, 2 = Modern Loud, 3 = Dynamic, 4 = Safe
        float transientLink = 1.0f; // 0..1 Pro-L 2 transient stereo link
        float releaseLink = 1.0f;   // 0..1 Pro-L 2 release stereo link
        bool dcFilter = true;       // 10 Hz DC offset filter pre-detector
        bool auditionDelta = false; // hear only peaks removed by limiting
        bool unityGain = false;     // 1:1 loudness-matched audition
    };

    static constexpr double lookaheadMs = 1.5;

    void prepare (double sampleRate, int numChannels);
    void reset() noexcept;
    void setParams (const Params& p) noexcept;
    void process (float* const* channels, int numChannels, int numSamples) noexcept;

    int getLatencySamples() const noexcept { return window - 1; }
    float popGainReductionDb() noexcept { return grMeter.exchange (0.0f); }
    int getStatusLevel() const noexcept { return statusLevel.load (std::memory_order_relaxed); }

private:
    struct MinQueue
    {
        std::vector<float> values;
        std::vector<long long> indices;
        int head = 0, size = 0, capacity = 0;

        void init (int cap);
        void clear() noexcept { head = size = 0; }
        float push (long long index, float value, int windowLength) noexcept;
    };

    // Inter-sample detection: 16 taps (Lanczos-8) around each sample interval, 3 phases
    // (1/4, 1/2, 3/4). Shorter kernels miss up to 0.5 dB on content close to Nyquist.
    static constexpr int ispTaps = 16, ispPhases = 3, ispDelay = ispTaps / 2;
    std::array<std::array<float, ispTaps>, ispPhases> ispCoeffs {};
    std::vector<std::array<float, ispTaps>> history; // last input samples per channel, oldest first
    std::vector<float> lastIntervalPeak;             // per channel, interval ending at the detected sample

    double sampleRate = 44100.0;
    int window = 1;       // audio delay length
    int detectWindow = 1; // gain path length: the detection runs ispDelay samples behind
    int channelsPrepared = 0;
    Params params;

    std::vector<std::vector<float>> delay;
    int delayPos = 0;

    std::array<MinQueue, 2> minQueues;
    long long sampleIndex = 0;

    std::array<std::vector<double>, 2> boxes;
    std::array<double, 2> boxSums { 0.0, 0.0 };
    int boxPos = 0;

    std::array<double, 2> envCh { 1.0, 1.0 };
    std::array<double, 2> slowEnvCh { 1.0, 1.0 };
    std::array<double, 2> transientEnvCh { 1.0, 1.0 };
    std::array<float, 2> dcX1 { 0.0f, 0.0f }, dcY1 { 0.0f, 0.0f };
    float dcR = 0.9985f;
    double releaseCoef = 0.0;
    double autoFastCoef = 0.0, autoSlowCoef = 0.0;
    std::array<Oversampler4x, 2> tpOs;
    float inputGain = 1.0f, inputGainTarget = 1.0f;
    float ceiling = 1.0f, ceilingTarget = 1.0f;
    float smoothStep = 0.001f;

    std::atomic<float> grMeter { 0.0f };
    std::atomic<int> statusLevel { 0 };
};
} // namespace ttmix::dsp
