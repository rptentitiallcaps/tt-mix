#include "Limiter.h"

#include <algorithm>
#include <cmath>

namespace ttmix::dsp
{
void Limiter::MinQueue::init (int cap)
{
    capacity = cap;
    values.assign ((size_t) cap, 1.0f);
    indices.assign ((size_t) cap, 0);
    clear();
}

float Limiter::MinQueue::push (long long index, float value, int windowLength) noexcept
{
    while (size > 0)
    {
        const int back = (head + size - 1) % capacity;
        if (values[(size_t) back] < value)
            break;
        --size;
    }

    const int pos = (head + size) % capacity;
    values[(size_t) pos] = value;
    indices[(size_t) pos] = index;
    ++size;

    while (indices[(size_t) head] <= index - windowLength)
    {
        head = (head + 1) % capacity;
        --size;
    }

    return values[(size_t) head];
}

void Limiter::prepare (double newSampleRate, int numChannels)
{
    sampleRate = std::max (8000.0, newSampleRate);
    window = std::max (1, (int) std::lround (sampleRate * lookaheadMs * 0.001)) + 1;
    detectWindow = std::max (1, window - ispDelay);
    channelsPrepared = std::clamp (numChannels, 1, 2);

    // 16-tap Lanczos-8 4x inter-sample peak interpolation kernel.
    constexpr int a = ispTaps / 2;
    for (int ph = 0; ph < ispPhases; ++ph)
    {
        const double t = (ph + 1) * 0.25;
        double sum = 0.0;
        std::array<double, ispTaps> c {};
        for (int k = 0; k < ispTaps; ++k)
        {
            const double x = t - (double) (k - (a - 1));
            const double pix = 3.14159265358979323846 * x;
            c[(size_t) k] = std::abs (x) < 1.0e-9 ? 1.0
                          : (std::abs (x) >= (double) a ? 0.0 : (double) a * std::sin (pix) * std::sin (pix / (double) a) / (pix * pix));
            sum += c[(size_t) k];
        }
        for (int k = 0; k < ispTaps; ++k)
            ispCoeffs[(size_t) ph][(size_t) k] = (float) (c[(size_t) k] / sum);
    }
    history.assign ((size_t) channelsPrepared, {});
    lastIntervalPeak.assign ((size_t) channelsPrepared, 0.0f);

    delay.assign ((size_t) channelsPrepared, std::vector<float> ((size_t) window, 0.0f));
    for (int ch = 0; ch < 2; ++ch)
    {
        minQueues[(size_t) ch].init (detectWindow + 1);
        boxes[(size_t) ch].assign ((size_t) detectWindow, 1.0);
    }
    smoothStep = (float) (1.0 - std::exp (-1.0 / (0.02 * sampleRate)));
    dcR = (float) std::exp (-2.0 * 3.14159265358979323846 * 10.0 / sampleRate);

    setParams (params);
    inputGain = inputGainTarget;
    ceiling = ceilingTarget;
    reset();
}

void Limiter::reset() noexcept
{
    for (auto& d : delay)
        std::fill (d.begin(), d.end(), 0.0f);
    delayPos = 0;
    for (auto& mq : minQueues)
        mq.clear();
    sampleIndex = 0;
    for (auto& h : history)
        h.fill (0.0f);
    std::fill (lastIntervalPeak.begin(), lastIntervalPeak.end(), 0.0f);
    for (int ch = 0; ch < 2; ++ch)
    {
        std::fill (boxes[(size_t) ch].begin(), boxes[(size_t) ch].end(), 1.0);
        boxSums[(size_t) ch] = (double) detectWindow;
        envCh[(size_t) ch] = 1.0;
        slowEnvCh[(size_t) ch] = 1.0;
        transientEnvCh[(size_t) ch] = 1.0;
    }
    boxPos = 0;
    dcX1.fill (0.0f);
    dcY1.fill (0.0f);
    for (auto& o : tpOs)
        o.reset();
    grMeter.store (0.0f);
    statusLevel.store (0, std::memory_order_relaxed);
}

void Limiter::setParams (const Params& p) noexcept
{
    params = p;
    // 0=Transparent, 1=Punchy, 2=Modern Loud, 3=Dynamic, 4=Safe
    float relScale = 1.0f;
    double fastSec = 0.025, slowSec = 0.350;
    if (p.style == 1)      { relScale = 0.65f; fastSec = 0.022; slowSec = 0.220; }
    else if (p.style == 2) { relScale = 0.45f; fastSec = 0.014; slowSec = 0.300; }
    else if (p.style == 3) { relScale = 0.55f; fastSec = 0.012; slowSec = 0.180; } // Dynamic: quick transient pop
    else if (p.style == 4) { relScale = 1.45f; fastSec = 0.045; slowSec = 0.550; } // Safe: zero distortion broadcast
    releaseCoef = std::exp (-1.0 / (std::max (1.0f, p.releaseMs * relScale) * 0.001 * sampleRate));
    autoFastCoef = std::exp (-1.0 / (fastSec * sampleRate));
    autoSlowCoef = std::exp (-1.0 / (slowSec * sampleRate));
    inputGainTarget = p.enabled ? std::pow (10.0f, p.inputGainDb / 20.0f) : 1.0f;
    ceilingTarget = std::pow (10.0f, std::min (0.0f, p.ceilingDb) / 20.0f);
}

void Limiter::process (float* const* channels, int numChannels, int numSamples) noexcept
{
    numChannels = std::min (numChannels, channelsPrepared);
    float minGain = 1.0f;
    const double tLink = std::clamp ((double) params.transientLink, 0.0, 1.0);
    const double rLink = std::clamp ((double) params.releaseLink, 0.0, 1.0);
    const double blend = params.style == 2 ? 0.72 : (params.style == 1 ? 0.65 : (params.style == 3 ? 0.78 : (params.style == 4 ? 0.40 : 0.60)));

    for (int i = 0; i < numSamples; ++i)
    {
        inputGain += (inputGainTarget - inputGain) * smoothStep;
        ceiling += (ceilingTarget - ceiling) * smoothStep;

        std::array<float, 2> chPeak { 0.0f, 0.0f };
        float maxPeak = 0.0f;
        for (int ch = 0; ch < numChannels; ++ch)
        {
            float raw = std::isfinite (channels[ch][i]) ? channels[ch][i] : 0.0f;
            if (params.dcFilter)
            {
                const float hp = raw - dcX1[(size_t) ch] + dcR * dcY1[(size_t) ch];
                dcX1[(size_t) ch] = raw;
                dcY1[(size_t) ch] = std::abs (hp) < 1.0e-18f ? 0.0f : hp;
                raw = dcY1[(size_t) ch];
            }
            const float x = raw * inputGain;
            delay[(size_t) ch][(size_t) delayPos] = x;

            auto& h = history[(size_t) ch];
            for (int k = 0; k < ispTaps - 1; ++k)
                h[(size_t) k] = h[(size_t) k + 1];
            h[(size_t) ispTaps - 1] = x;

            float interval = std::max (std::abs (h[(size_t) ispDelay - 1]), std::abs (h[(size_t) ispDelay]));
            for (const auto& c : ispCoeffs)
            {
                float v = 0.0f;
                for (int k = 0; k < ispTaps; ++k)
                    v += c[(size_t) k] * h[(size_t) k];
                interval = std::max (interval, std::abs (v));
            }
            const float p = std::max (lastIntervalPeak[(size_t) ch], interval);
            lastIntervalPeak[(size_t) ch] = interval;
            chPeak[(size_t) ch] = p;
            maxPeak = std::max (maxPeak, p);
        }

        const long long idx = sampleIndex++;
        std::array<double, 2> winMin { 1.0, 1.0 };
        for (int ch = 0; ch < numChannels; ++ch)
        {
            const float effPeak = (float) ((1.0 - tLink) * (double) chPeak[(size_t) ch] + tLink * (double) maxPeak);
            const float required = (params.enabled && effPeak > ceiling) ? ceiling / effPeak : 1.0f;
            winMin[(size_t) ch] = (double) minQueues[(size_t) ch].push (idx, required, detectWindow);
        }

        // Dual-stage release per channel, then link release stages using releaseLink (Pro-L 2 split linking).
        for (int ch = 0; ch < numChannels; ++ch)
        {
            const double wm = winMin[(size_t) ch];
            auto& slowE = slowEnvCh[(size_t) ch];
            auto& trE = transientEnvCh[(size_t) ch];
            auto& e = envCh[(size_t) ch];
            if (params.autoRelease || params.style >= 1)
            {
                slowE = wm < slowE ? wm : wm + (slowE - wm) * autoSlowCoef;
                trE = wm < trE ? wm : wm + (trE - wm) * autoFastCoef;
                e = std::min (trE, blend * trE + (1.0 - blend) * slowE);
            }
            else
            {
                e = wm < e ? wm : wm + (e - wm) * releaseCoef;
                slowE = e;
                trE = e;
            }
        }

        if (numChannels == 2 && rLink > 0.0)
        {
            const double sharedMin = std::min (envCh[0], envCh[1]);
            for (int ch = 0; ch < 2; ++ch)
                envCh[(size_t) ch] = (1.0 - rLink) * envCh[(size_t) ch] + rLink * sharedMin;
        }

        const int readPos = (delayPos + 1) % window;
        const float unityScale = (params.unityGain && inputGain > 1.0e-5f) ? (1.0f / inputGain) : 1.0f;

        for (int ch = 0; ch < numChannels; ++ch)
        {
            const double e = envCh[(size_t) ch];
            boxSums[(size_t) ch] += e - boxes[(size_t) ch][(size_t) boxPos];
            boxes[(size_t) ch][(size_t) boxPos] = e;
            const float gain = (float) std::min (1.0, boxSums[(size_t) ch] / (double) detectWindow);
            minGain = std::min (minGain, gain);

            const float dryDelayed = delay[(size_t) ch][(size_t) readPos];
            float wet = dryDelayed * gain;
            if (params.enabled)
                wet = std::clamp (wet, -ceiling, ceiling);

            if (params.auditionDelta)
                channels[ch][i] = (dryDelayed - wet) * unityScale;
            else
                channels[ch][i] = wet * unityScale;
        }

        boxPos = (boxPos + 1) % detectWindow;
        delayPos = readPos;
    }

    if (sampleIndex % (1LL << 20) < numSamples)
    {
        for (int ch = 0; ch < numChannels; ++ch)
        {
            double s = 0.0;
            for (double v : boxes[(size_t) ch])
                s += v;
            boxSums[(size_t) ch] = s;
        }
    }

    const float gr = -20.0f * std::log10 (std::max (minGain, 1.0e-6f));
    statusLevel.store (gr < 0.25f ? 0 : (gr <= 6.0f ? 1 : 2), std::memory_order_relaxed);
    float prev = grMeter.load();
    while (gr > prev && ! grMeter.compare_exchange_weak (prev, gr)) {}
}
} // namespace ttmix::dsp
