#include "LoudnessMeter.h"

#include <cmath>

namespace ttmix::dsp
{
namespace
{
    constexpr double absoluteGateLufs = -70.0;

    inline double powerToLufs (double power) noexcept
    {
        return power > 0.0 ? -0.691 + 10.0 * std::log10 (power) : (double) LoudnessMeter::silenceLufs;
    }

    inline double lufsToPower (double lufs) noexcept
    {
        return std::pow (10.0, (lufs + 0.691) / 10.0);
    }
}

void LoudnessMeter::prepare (double newSampleRate, int maxBlockSize, int numChannels)
{
    sampleRate = newSampleRate;
    channelsPrepared = std::clamp (numChannels, 1, maxChannels);
    maxBlock = std::max (1, maxBlockSize);

    // K-weighting filters for any sample rate (same design as libebur128).
    {
        const double pi = BiquadCoeffs::pi;
        double f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554196;
        double K = std::tan (pi * f0 / sampleRate);
        const double Vh = std::pow (10.0, G / 20.0);
        const double Vb = std::pow (Vh, 0.4996667741545416);
        double a0 = 1.0 + K / Q + K * K;
        preFilter = { (Vh + Vb * K / Q + K * K) / a0, 2.0 * (K * K - Vh) / a0, (Vh - Vb * K / Q + K * K) / a0,
                      2.0 * (K * K - 1.0) / a0, (1.0 - K / Q + K * K) / a0 };

        f0 = 38.13547087602444;
        Q = 0.5003270373238773;
        K = std::tan (pi * f0 / sampleRate);
        a0 = 1.0 + K / Q + K * K;
        rlbFilter = { 1.0, -2.0, 1.0, 2.0 * (K * K - 1.0) / a0, (1.0 - K / Q + K * K) / a0 };
    }

    blockLength = std::max (1, (int) std::lround (sampleRate * 0.1));
    gatedPowers.clear();
    gatedPowers.reserve (maxGatedBlocks);

    oversampler = std::make_unique<juce::dsp::Oversampling<float>> (
        (size_t) channelsPrepared, 2, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true);
    oversampler->initProcessing ((size_t) maxBlock);
    scratch.setSize (channelsPrepared, maxBlock);

    resetState();
}

void LoudnessMeter::resetState() noexcept
{
    for (auto& s : preState) s.reset();
    for (auto& s : rlbState) s.reset();
    blockFill = 0;
    blockEnergy = 0.0;
    recentBlocks.fill (0.0);
    recentPos = 0;
    recentCount = 0;
    gatedPowers.clear();
    lraHist.fill (0u);
    truePeakLinear = 0.0f;
    if (oversampler != nullptr)
        oversampler->reset();

    momentary.store (silenceLufs);
    shortTerm.store (silenceLufs);
    integrated.store (silenceLufs);
    truePeak.store (silenceLufs);
    lra.store (0.0f);
}

void LoudnessMeter::finishBlock() noexcept
{
    recentBlocks[(size_t) recentPos] = blockEnergy / (double) blockLength;
    recentPos = (recentPos + 1) % shortTermBlocks;
    recentCount = std::min (recentCount + 1, shortTermBlocks);
    blockEnergy = 0.0;
    blockFill = 0;

    auto meanOfLast = [this] (int count)
    {
        double sum = 0.0;
        for (int k = 1; k <= count; ++k)
            sum += recentBlocks[(size_t) ((recentPos - k + shortTermBlocks) % shortTermBlocks)];
        return sum / (double) count;
    };

    if (recentCount < momentaryBlocks)
        return;

    const double mPower = meanOfLast (momentaryBlocks);
    const double stLufs = powerToLufs (meanOfLast (recentCount));
    momentary.store ((float) powerToLufs (mPower));
    shortTerm.store ((float) stLufs);

    // Stage K3: EBU Tech 3342 Loudness Range (LRA) via zero-alloc 0.5-LU histogram of 3 s blocks.
    if (recentCount == shortTermBlocks && stLufs > absoluteGateLufs)
    {
        const int bin = std::clamp ((int) std::floor ((stLufs + 70.0) * 2.0), 0, lraBins - 1);
        ++lraHist[(size_t) bin];
    }

    // Integrated loudness: 400 ms windows with 75 % overlap, absolute then relative gate.
    if (powerToLufs (mPower) > absoluteGateLufs && gatedPowers.size() < gatedPowers.capacity())
        gatedPowers.push_back (mPower);

    if (gatedPowers.empty())
        return;

    double sum = 0.0;
    for (double p : gatedPowers)
        sum += p;
    const double relativeGate = powerToLufs (sum / (double) gatedPowers.size()) - 10.0;
    const double gatePower = lufsToPower (relativeGate);

    double gatedSum = 0.0;
    int gatedCount = 0;
    for (double p : gatedPowers)
    {
        if (p > gatePower)
        {
            gatedSum += p;
            ++gatedCount;
        }
    }

    if (gatedCount > 0)
    {
        const double intLufs = powerToLufs (gatedSum / (double) gatedCount);
        integrated.store ((float) intLufs);

        // Compute LRA (95th - 10th percentile of 3 s short-term blocks above relative gate intLufs - 20 LU).
        const int minBin = std::clamp ((int) std::floor ((intLufs - 20.0 + 70.0) * 2.0), 0, lraBins - 1);
        uint32_t total = 0;
        for (int b = minBin; b < lraBins; ++b)
            total += lraHist[(size_t) b];
        if (total >= 2)
        {
            const uint32_t t10 = std::max<uint32_t> (1u, (total * 10u + 99u) / 100u);
            const uint32_t t95 = std::max<uint32_t> (1u, (total * 95u + 99u) / 100u);
            uint32_t acc = 0;
            int b10 = minBin, b95 = minBin;
            bool got10 = false;
            for (int b = minBin; b < lraBins; ++b)
            {
                acc += lraHist[(size_t) b];
                if (! got10 && acc >= t10) { b10 = b; got10 = true; }
                if (acc >= t95) { b95 = b; break; }
            }
            lra.store (std::max (0.0f, (float) (b95 - b10) * 0.5f));
        }
    }
}

void LoudnessMeter::measureTruePeak (const float* const* channels, int numChannels, int numSamples) noexcept
{
    for (int ch = 0; ch < channelsPrepared; ++ch)
        scratch.copyFrom (ch, 0, channels[std::min (ch, numChannels - 1)], numSamples);

    juce::dsp::AudioBlock<float> block (scratch.getArrayOfWritePointers(), (size_t) channelsPrepared, (size_t) numSamples);
    auto up = oversampler->processSamplesUp (block);

    for (size_t ch = 0; ch < up.getNumChannels(); ++ch)
    {
        const float* data = up.getChannelPointer (ch);
        for (size_t i = 0; i < up.getNumSamples(); ++i)
            truePeakLinear = std::max (truePeakLinear, std::abs (data[i]));
    }

    truePeak.store (20.0f * std::log10 (std::max (truePeakLinear, 1.0e-5f)));
}

void LoudnessMeter::process (const float* const* channels, int numChannels, int numSamples) noexcept
{
    if (resetRequested.exchange (false))
        resetState();

    numChannels = std::min (numChannels, channelsPrepared);
    if (numChannels <= 0)
        return;

    for (int start = 0; start < numSamples; start += maxBlock)
    {
        const int n = std::min (maxBlock, numSamples - start);
        const float* offset[maxChannels] {};
        for (int ch = 0; ch < numChannels; ++ch)
            offset[ch] = channels[ch] + start;
        measureTruePeak (offset, numChannels, n);
    }

    for (int i = 0; i < numSamples; ++i)
    {
        double sumSquares = 0.0;
        for (int ch = 0; ch < numChannels; ++ch)
        {
            const float k = rlbState[(size_t) ch].process (preState[(size_t) ch].process (channels[ch][i], preFilter), rlbFilter);
            sumSquares += (double) k * (double) k;
        }

        blockEnergy += sumSquares;
        if (++blockFill >= blockLength)
            finishBlock();
    }
}
} // namespace ttmix::dsp
