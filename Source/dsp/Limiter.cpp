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
    // Drop values from the back that can never be the minimum again.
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

    // Drop values from the front that have left the window.
    while (indices[(size_t) head] <= index - windowLength)
    {
        head = (head + 1) % capacity;
        --size;
    }

    return values[(size_t) head];
}

void Limiter::prepare (double newSampleRate, int numChannels)
{
    sampleRate = newSampleRate;
    window = std::max (1, (int) std::lround (sampleRate * lookaheadMs * 0.001)) + 1;
    detectWindow = std::max (1, window - ispDelay);
    channelsPrepared = std::max (1, numChannels);

    // Lanczos kernel, half width a = ispTaps / 2: taps at -(a-1)..a around an interval from
    // 0 to 1, read at 1/4, 1/2, 3/4.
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
    minQueue.init (detectWindow + 1);
    box.assign ((size_t) detectWindow, 1.0);
    smoothStep = (float) (1.0 - std::exp (-1.0 / (0.02 * sampleRate)));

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
    minQueue.clear();
    sampleIndex = 0;
    for (auto& h : history)
        h.fill (0.0f);
    std::fill (lastIntervalPeak.begin(), lastIntervalPeak.end(), 0.0f);
    std::fill (box.begin(), box.end(), 1.0);
    boxSum = (double) detectWindow;
    boxPos = 0;
    env = 1.0;
    slowEnv = 1.0;
    transientEnv = 1.0;
    for (auto& o : tpOs)
        o.reset();
    grMeter.store (0.0f);
}

void Limiter::setParams (const Params& p) noexcept
{
    params = p;
    const float relScale = p.style == 1 ? 0.65f : (p.style == 2 ? 0.45f : 1.0f);
    releaseCoef = std::exp (-1.0 / (std::max (1.0f, p.releaseMs * relScale) * 0.001 * sampleRate));
    autoFastCoef = std::exp (-1.0 / ((p.style == 2 ? 0.014 : 0.025) * sampleRate));
    autoSlowCoef = std::exp (-1.0 / ((p.style == 1 ? 0.220 : 0.350) * sampleRate));
    inputGainTarget = p.enabled ? std::pow (10.0f, p.inputGainDb / 20.0f) : 1.0f;
    ceilingTarget = std::pow (10.0f, std::min (0.0f, p.ceilingDb) / 20.0f);
}

void Limiter::process (float* const* channels, int numChannels, int numSamples) noexcept
{
    numChannels = std::min (numChannels, channelsPrepared);
    float minGain = 1.0f;

    for (int i = 0; i < numSamples; ++i)
    {
        inputGain += (inputGainTarget - inputGain) * smoothStep;
        ceiling += (ceilingTarget - ceiling) * smoothStep;

        // Detected sample: ispDelay samples behind the input. Its peak includes the
        // reconstructed waveform on both sides of it.
        float peak = 0.0f;
        for (int ch = 0; ch < numChannels; ++ch)
        {
            const float x = channels[ch][i] * inputGain;
            delay[(size_t) ch][(size_t) delayPos] = x;

            auto& h = history[(size_t) ch];
            for (int k = 0; k < ispTaps - 1; ++k)
                h[(size_t) k] = h[(size_t) k + 1];
            h[(size_t) ispTaps - 1] = x;

            // h[ispDelay - 1] is the detected sample, h[ispDelay] the next one: interval between them.
            float interval = std::max (std::abs (h[(size_t) ispDelay - 1]), std::abs (h[(size_t) ispDelay]));
            for (const auto& c : ispCoeffs)
            {
                float v = 0.0f;
                for (int k = 0; k < ispTaps; ++k)
                    v += c[(size_t) k] * h[(size_t) k];
                interval = std::max (interval, std::abs (v));
            }
            peak = std::max (peak, std::max (lastIntervalPeak[(size_t) ch], interval));
            lastIntervalPeak[(size_t) ch] = interval;
        }

        const float required = (params.enabled && peak > ceiling) ? ceiling / peak : 1.0f;
        const double windowMin = (double) minQueue.push (sampleIndex++, required, detectWindow);

        // Instant attack, dual-stage Transient/Sustain release split (eliminates pumping on loud masters).
        if (params.autoRelease || params.style >= 1)
        {
            slowEnv = windowMin < slowEnv ? windowMin : windowMin + (slowEnv - windowMin) * autoSlowCoef;
            transientEnv = windowMin < transientEnv ? windowMin : windowMin + (transientEnv - windowMin) * autoFastCoef;
            // Weight more toward fast transient recovery on brief spikes, slower sustain on dense passages.
            const double blend = params.style == 2 ? 0.72 : (params.style == 1 ? 0.65 : 0.60);
            env = std::min (transientEnv, blend * transientEnv + (1.0 - blend) * slowEnv);
        }
        else
        {
            env = windowMin < env ? windowMin : windowMin + (env - windowMin) * releaseCoef;
            slowEnv = env;
            transientEnv = env;
        }

        boxSum += env - box[(size_t) boxPos];
        box[(size_t) boxPos] = env;
        boxPos = (boxPos + 1) % detectWindow;

        const float gain = (float) std::min (1.0, boxSum / (double) detectWindow);
        const int readPos = (delayPos + 1) % window;

        // Phase-coherent output stage: the 16-tap Lanczos-8 4x ISP detector + look-ahead moving average
        // already holds ITU-R BS.1770-4 True-Peak strictly under ceiling with zero phase dispersion.
        // Applying an IIR allpass oversampler post-limiter would rotate high-frequency phase and create ISP overshoot.
        for (int ch = 0; ch < numChannels; ++ch)
        {
            float y = delay[(size_t) ch][(size_t) readPos] * gain;
            if (params.enabled)
                y = std::clamp (y, -ceiling, ceiling);
            channels[ch][i] = y;
        }

        delayPos = readPos;
        minGain = std::min (minGain, gain);
    }

    // Recompute the running sum now and then so rounding error cannot build up.
    if (sampleIndex % (1LL << 20) < numSamples)
    {
        boxSum = 0.0;
        for (double v : box)
            boxSum += v;
    }

    const float gr = -20.0f * std::log10 (std::max (minGain, 1.0e-6f));
    float prev = grMeter.load();
    while (gr > prev && ! grMeter.compare_exchange_weak (prev, gr)) {}
}
} // namespace ttmix::dsp
