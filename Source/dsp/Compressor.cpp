#include "Compressor.h"

#include <algorithm>
#include <cmath>

namespace ttmix::dsp
{
namespace
{
    inline float dbToGain (float db) noexcept { return std::pow (10.0f, db / 20.0f); }
    inline float gainToDb (float g) noexcept { return 20.0f * std::log10 (std::max (g, 1.0e-9f)); }

    inline float timeCoef (double sampleRate, float ms) noexcept
    {
        return (float) std::exp (-1.0 / (std::max (0.01, (double) ms) * 0.001 * sampleRate));
    }
}

float Compressor::gainReductionDb (float levelDb, const Params& p) noexcept
{
    const float ratio = std::max (1.0f, p.ratio);
    const float slope = 1.0f - 1.0f / ratio;
    const float over = levelDb - p.thresholdDb;
    const float knee = std::max (0.0f, p.kneeDb);

    if (knee > 0.0f && std::abs (over) <= knee * 0.5f)
    {
        const float x = over + knee * 0.5f;
        return slope * x * x / (2.0f * knee);
    }

    return over > 0.0f ? slope * over : 0.0f;
}

void Compressor::prepare (double newSampleRate) noexcept
{
    sampleRate = newSampleRate;
    smoothStep = (float) (1.0 - std::exp (-1.0 / (0.02 * sampleRate)));
    setParams (params);
    makeupGain = makeupTarget;
    mixCur = mixTarget;
    reset();
}

void Compressor::reset() noexcept
{
    envDb = 0.0f;
    grMeter.store (0.0f);
}

void Compressor::setParams (const Params& p) noexcept
{
    params = p;
    attackCoef = timeCoef (sampleRate, p.attackMs);
    releaseCoef = timeCoef (sampleRate, p.releaseMs);
    makeupTarget = dbToGain (p.makeupDb);
    mixTarget = std::clamp (p.mix, 0.0f, 1.0f);
}

void Compressor::process (float* const* channels, int numChannels, int numSamples) noexcept
{
    float maxGr = 0.0f;

    for (int i = 0; i < numSamples; ++i)
    {
        float peak = 0.0f;
        for (int ch = 0; ch < numChannels; ++ch)
            peak = std::max (peak, std::abs (channels[ch][i]));

        const float target = gainReductionDb (gainToDb (peak), params);
        const float coef = target > envDb ? attackCoef : releaseCoef;
        envDb = target + (envDb - target) * coef;

        makeupGain += (makeupTarget - makeupGain) * smoothStep;
        mixCur += (mixTarget - mixCur) * smoothStep;

        const float wetGain = dbToGain (-envDb) * makeupGain;
        const float gain = 1.0f + (wetGain - 1.0f) * mixCur;

        for (int ch = 0; ch < numChannels; ++ch)
            channels[ch][i] *= gain;

        maxGr = std::max (maxGr, envDb);
    }

    float prev = grMeter.load();
    while (maxGr > prev && ! grMeter.compare_exchange_weak (prev, maxGr)) {}
}
} // namespace ttmix::dsp
