#include "Compressor.h"
#include "FastMath.h"

#include <algorithm>
#include <cmath>

namespace ttmix::dsp
{
namespace
{
    inline float dbToGain (float db) noexcept { return fastDbToGain (db); }
    inline float gainToDb (float g) noexcept { return fastGainToDb (g); }

    inline float timeCoef (double sampleRate, float ms) noexcept
    {
        return (float) std::exp (-1.0 / (std::max (0.01, (double) ms) * 0.001 * sampleRate));
    }
}

float Compressor::gainReductionDb (float levelDb, const Params& p) noexcept
{
    const float ratio = std::max (1.0f, p.ratio);
    const Circuit mode = p.fetMode ? Circuit::FET : p.circuit;

    if (p.autoRatio || p.rvoxMode)
    {
        // R-Axx / R-Vox dynamic progressive ratio: gentle near threshold, smoothly climbs toward Inf:1 on heavy peaks.
        const float knee = std::max (8.0f, p.kneeDb);
        const float over = levelDb - p.thresholdDb;
        const float softOver = over <= -knee * 0.5f ? 0.0f
                             : (over >= knee * 0.5f ? over
                                : (over + knee * 0.5f) * (over + knee * 0.5f) / (2.0f * knee));
        if (softOver <= 0.0f)
            return 0.0f;
        const float dynRatio = 1.5f + softOver * 0.45f;
        const float slope = 1.0f - 1.0f / std::max (1.5f, dynRatio);
        return slope * softOver;
    }

    if (mode == Circuit::VariMu)
    {
        // Progressive Fairchild-style transfer curve: ratio ramps smoothly with drive above threshold.
        const float knee = std::max (12.0f, p.kneeDb);
        const float over = levelDb - p.thresholdDb;
        const float softOver = over <= -knee * 0.5f ? 0.0f
                             : (over >= knee * 0.5f ? over
                                : (over + knee * 0.5f) * (over + knee * 0.5f) / (2.0f * knee));
        if (softOver <= 0.0f)
            return 0.0f;
        const float prog = 1.0f - std::exp (-softOver / 10.0f);
        const float effRatio = 1.0f + (ratio - 1.0f) * (0.35f + 0.65f * prog);
        const float slope = 1.0f - 1.0f / std::max (1.0f, effRatio);
        return slope * softOver;
    }

    const float slope = 1.0f - 1.0f / ratio;
    const float over = levelDb - p.thresholdDb;
    float knee = std::max (0.0f, p.kneeDb);
    if (mode == Circuit::FET)
        knee = std::min (knee, 2.0f);
    else if (mode == Circuit::Opto)
        knee = std::max (knee, 10.0f);

    if (knee > 0.0f && std::abs (over) <= knee * 0.5f)
    {
        const float x = over + knee * 0.5f;
        return slope * x * x / (2.0f * knee);
    }

    return over > 0.0f ? slope * over : 0.0f;
}

void Compressor::prepare (double newSampleRate) noexcept
{
    sampleRate = std::max (8000.0, newSampleRate);
    smoothStep = (float) (1.0 - std::exp (-1.0 / (0.02 * sampleRate)));
    rmsCoef = timeCoef (sampleRate, 12.0f);
    optoSlowRelCoef = timeCoef (sampleRate, 900.0f);
    gateAttCoef = 1.0f - timeCoef (sampleRate, 2.0f);
    gateRelCoef = 1.0f - timeCoef (sampleRate, 110.0f);
    dcR = (float) std::exp (-2.0 * 3.14159265358979323846 * 15.0 / sampleRate);
    setParams (params);
    makeupGain = makeupTarget;
    mixCur = mixTarget;
    reset();
}

void Compressor::reset() noexcept
{
    envDb = 0.0f;
    optoMemoryDb = 0.0f;
    rmsSq = 0.0f;
    dcX1.fill (0.0f);
    dcY1.fill (0.0f);
    gateEnv = 1.0f;
    grMeter.store (0.0f);
    statusLevel.store (0, std::memory_order_relaxed);
}

void Compressor::setParams (const Params& p) noexcept
{
    params = p;
    const Circuit mode = effectiveCircuit (p);
    if (mode == Circuit::FET)
    {
        // Map attack knob (0.1..100 ms) into clean FET range (0.4..4.0 ms) so peak detection
        // catches vocal transients without waveform-rate IMD buzzing.
        const float norm = std::clamp ((p.attackMs - 0.1f) / 99.9f, 0.0f, 1.0f);
        const float fetAttackMs = 0.4f + norm * 3.6f;
        const float fetReleaseMs = std::clamp (p.releaseMs, 60.0f, 1100.0f);
        attackCoef = timeCoef (sampleRate, fetAttackMs);
        releaseCoef = timeCoef (sampleRate, fetReleaseMs);
    }
    else if (mode == Circuit::Opto)
    {
        // LA-2A optical T4B cell: musical ~10 ms attack, 60 ms fast release + slow tail.
        const float optoAtt = std::clamp (p.attackMs, 4.0f, 40.0f);
        const float optoFastRel = std::clamp (p.releaseMs * 0.6f, 45.0f, 250.0f);
        attackCoef = timeCoef (sampleRate, optoAtt);
        releaseCoef = timeCoef (sampleRate, optoFastRel);
        optoSlowRelCoef = timeCoef (sampleRate, std::clamp (p.releaseMs * 6.0f, 500.0f, 2500.0f));
    }
    else if (mode == Circuit::VariMu)
    {
        // Fairchild-style tube envelope: smooth attack, gentle dual release.
        const float vmAtt = std::clamp (p.attackMs, 1.0f, 60.0f);
        const float vmRel = std::clamp (p.releaseMs, 80.0f, 1200.0f);
        attackCoef = timeCoef (sampleRate, vmAtt);
        releaseCoef = timeCoef (sampleRate, vmRel);
        optoSlowRelCoef = timeCoef (sampleRate, std::clamp (vmRel * 3.0f, 350.0f, 2400.0f));
    }
    else
    {
        attackCoef = timeCoef (sampleRate, p.attackMs);
        releaseCoef = timeCoef (sampleRate, p.releaseMs);
    }
    float autoMakeupDb = 0.0f;
    if (p.autoMakeup || p.rvoxMode)
    {
        const float effRatio = (p.autoRatio || p.rvoxMode) ? 4.5f : std::max (1.0f, p.ratio);
        const float estGr = std::max (0.0f, (-12.0f - p.thresholdDb)) * (1.0f - 1.0f / effRatio) * 0.45f;
        autoMakeupDb = std::clamp (estGr, 0.0f, 18.0f);
    }
    makeupTarget = dbToGain (p.makeupDb + autoMakeupDb);
    mixTarget = std::clamp (p.mix, 0.0f, 1.0f);
}

void Compressor::process (float* const* channels, int numChannels, int numSamples) noexcept
{
    sanitizeBuffer (channels, numChannels, numSamples);
    float maxGr = 0.0f;
    const Circuit mode = effectiveCircuit (params);
    const int nc = std::min (numChannels, 2);

    for (int i = 0; i < numSamples; ++i)
    {
        float peak = 0.0f;
        float sq = 0.0f;
        for (int ch = 0; ch < numChannels; ++ch)
        {
            const float s = channels[ch][i];
            peak = std::max (peak, std::abs (s));
            sq += s * s;
        }
        const float meanSq = numChannels > 0 ? sq / (float) numChannels : 0.0f;
        rmsSq = meanSq + (rmsSq - meanSq) * rmsCoef;

        // Opto & Vari-Mu use weighted RMS+Peak detection for musical program response.
        float det = peak;
        if (mode == Circuit::Opto)
            det = 0.72f * std::sqrt (std::max (0.0f, rmsSq)) * 1.41421356f + 0.28f * peak;
        else if (mode == Circuit::VariMu)
            det = 0.50f * std::sqrt (std::max (0.0f, rmsSq)) * 1.41421356f + 0.50f * peak;

        const float target = gainReductionDb (gainToDb (det), params);

        if (mode == Circuit::Opto || mode == Circuit::VariMu)
        {
            // Two-stage program-dependent release: fast initial recovery, slow photocell/tube tail.
            if (target > envDb)
            {
                envDb = target + (envDb - target) * attackCoef;
                optoMemoryDb = std::max (optoMemoryDb, envDb * (mode == Circuit::Opto ? 0.55f : 0.35f));
            }
            else
            {
                optoMemoryDb *= optoSlowRelCoef;
                const float floorTarget = std::max (target, optoMemoryDb);
                envDb = floorTarget + (envDb - floorTarget) * releaseCoef;
            }
        }
        else
        {
            const float coef = target > envDb ? attackCoef : releaseCoef;
            envDb = target + (envDb - target) * coef;
        }

        makeupGain += (makeupTarget - makeupGain) * smoothStep;
        mixCur += (mixTarget - mixCur) * smoothStep;

        float gateG = 1.0f;
        if (params.rvoxMode && params.rvoxGateDb > -79.0f)
        {
            // R-Vox soft-knee downward expander (2:1 below gate threshold, gentle noise-floor cleanup).
            const float inDb = gainToDb (det);
            const float under = params.rvoxGateDb - inDb;
            const float tgtGate = under > 0.0f ? dbToGain (-std::min (24.0f, under * 0.85f)) : 1.0f;
            gateEnv += (tgtGate > gateEnv ? gateAttCoef : gateRelCoef) * (tgtGate - gateEnv);
            gateG = gateEnv;
        }

        const float wetGain = dbToGain (-envDb) * makeupGain * gateG;
        const float gain = 1.0f + (wetGain - 1.0f) * mixCur;

        if (params.rvoxMode)
        {
            // Built-in soft output ceiling so R-Vox 1-slider mode never clips.
            const float ceilLin = dbToGain (std::min (0.0f, params.makeupDb <= 0.0f ? params.makeupDb : -0.3f));
            for (int ch = 0; ch < numChannels; ++ch)
            {
                const float y = channels[ch][i] * gain;
                const float ay = std::abs (y);
                channels[ch][i] = ay > ceilLin * 0.9f
                                      ? (y >= 0.0f ? 1.0f : -1.0f) * (ceilLin * 0.9f + ceilLin * 0.1f * std::tanh ((ay - ceilLin * 0.9f) / std::max (1.0e-5f, ceilLin * 0.1f)))
                                      : y;
            }
        }
        else if (mode == Circuit::VariMu)
        {
            // Subtle even-order tube harmonic sheen scaled by GR depth (kept gentle, DC-blocked).
            const float sheen = std::clamp (envDb / 24.0f, 0.0f, 0.35f) * 0.025f * mixCur;
            for (int ch = 0; ch < numChannels; ++ch)
            {
                const float y = channels[ch][i] * gain;
                if (ch < nc && sheen > 1.0e-5f)
                {
                    const float yc = std::clamp (y, -2.0f, 2.0f);
                    const float warm = y + sheen * yc * yc;
                    const float hp = warm - dcX1[(size_t) ch] + dcR * dcY1[(size_t) ch];
                    dcX1[(size_t) ch] = warm;
                    dcY1[(size_t) ch] = hp;
                    channels[ch][i] = hp;
                }
                else
                {
                    channels[ch][i] = y;
                }
            }
        }
        else
        {
            for (int ch = 0; ch < numChannels; ++ch)
                channels[ch][i] *= gain;
        }

        maxGr = std::max (maxGr, envDb);
    }

    statusLevel.store (maxGr < 0.4f ? 0 : (maxGr <= 8.0f ? 1 : 2), std::memory_order_relaxed);
    float prev = grMeter.load();
    while (maxGr > prev && ! grMeter.compare_exchange_weak (prev, maxGr)) {}
}
} // namespace ttmix::dsp
