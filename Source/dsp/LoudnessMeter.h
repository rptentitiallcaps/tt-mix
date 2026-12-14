#pragma once

#include "Biquad.h"

#include <array>
#include <atomic>
#include <memory>
#include <vector>

#include <juce_dsp/juce_dsp.h>

namespace ttmix::dsp
{
// ITU-R BS.1770 / EBU R128 loudness meter: momentary (400 ms), short-term (3 s),
// gated integrated loudness and 4x oversampled true peak.
// process() runs on the audio thread and never allocates; getters are thread-safe.
class LoudnessMeter
{
public:
    static constexpr int maxChannels = 2;
    static constexpr float silenceLufs = -100.0f;

    void prepare (double sampleRate, int maxBlockSize, int numChannels);
    void process (const float* const* channels, int numChannels, int numSamples) noexcept;

    void requestReset() noexcept { resetRequested.store (true); }

    float getMomentaryLufs() const noexcept { return momentary.load(); }
    float getShortTermLufs() const noexcept { return shortTerm.load(); }
    float getIntegratedLufs() const noexcept { return integrated.load(); }
    float getTruePeakDb() const noexcept { return truePeak.load(); }
    float getLraLu() const noexcept { return lra.load(); }
    float getPsrDb() const noexcept
    {
        const float st = shortTerm.load();
        const float tp = truePeak.load();
        return (st > -70.0f && tp > -70.0f) ? std::max (0.0f, tp - st) : 0.0f;
    }

private:
    static constexpr int shortTermBlocks = 30; // 30 x 100 ms
    static constexpr int momentaryBlocks = 4;  // 4 x 100 ms
    static constexpr size_t maxGatedBlocks = 72000; // 2 hours of 100 ms steps
    static constexpr int lraBins = 140; // -70.0 .. 0.0 LUFS in 0.5 LU steps (zero-alloc EBU Tech 3342)

    void resetState() noexcept;
    void finishBlock() noexcept;
    void measureTruePeak (const float* const* channels, int numChannels, int numSamples) noexcept;

    double sampleRate = 48000.0;
    int channelsPrepared = 0;
    int maxBlock = 0;

    BiquadCoeffs preFilter, rlbFilter;
    std::array<BiquadState, maxChannels> preState {}, rlbState {};

    int blockLength = 4800;
    int blockFill = 0;
    double blockEnergy = 0.0;

    std::array<double, shortTermBlocks> recentBlocks {};
    int recentPos = 0;
    int recentCount = 0;

    std::vector<double> gatedPowers;
    std::array<uint32_t, lraBins> lraHist {};

    std::unique_ptr<juce::dsp::Oversampling<float>> oversampler;
    juce::AudioBuffer<float> scratch;
    float truePeakLinear = 0.0f;

    std::atomic<bool> resetRequested { false };
    std::atomic<float> momentary { silenceLufs }, shortTerm { silenceLufs },
                       integrated { silenceLufs }, truePeak { silenceLufs },
                       lra { 0.0f };
};
} // namespace ttmix::dsp
