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
    channelsPrepared = std::max (1, numChannels);

    delay.assign ((size_t) channelsPrepared, std::vector<float> ((size_t) window, 0.0f));
    minQueue.init (window + 1);
    box.assign ((size_t) window, 1.0);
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
    std::fill (box.begin(), box.end(), 1.0);
    boxSum = (double) window;
    boxPos = 0;
    env = 1.0;
    grMeter.store (0.0f);
}

void Limiter::setParams (const Params& p) noexcept
{
    params = p;
    releaseCoef = std::exp (-1.0 / (std::max (1.0f, p.releaseMs) * 0.001 * sampleRate));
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

        float peak = 0.0f;
        for (int ch = 0; ch < numChannels; ++ch)
        {
            const float x = channels[ch][i] * inputGain;
            delay[(size_t) ch][(size_t) delayPos] = x;
            peak = std::max (peak, std::abs (x));
        }

        const float required = (params.enabled && peak > ceiling) ? ceiling / peak : 1.0f;
        const double windowMin = (double) minQueue.push (sampleIndex++, required, window);

        // Instant attack, exponential release.
        env = windowMin < env ? windowMin : windowMin + (env - windowMin) * releaseCoef;

        boxSum += env - box[(size_t) boxPos];
        box[(size_t) boxPos] = env;
        boxPos = (boxPos + 1) % window;

        const float gain = (float) std::min (1.0, boxSum / (double) window);
        const int readPos = (delayPos + 1) % window;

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
