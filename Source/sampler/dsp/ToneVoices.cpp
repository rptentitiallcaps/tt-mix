#include "ToneVoices.h"

#include <cmath>

namespace ttmix::sampler
{
namespace
{
    constexpr double twoPi = 6.283185307179586;
    constexpr float silence = 1.0e-5f;
}

void ToneVoices::prepare (double sr) noexcept
{
    sampleRate = sr > 0.0 ? sr : 44100.0;
    attackStep = (float) (1.0 / (0.003 * sampleRate));                // 3 ms linear attack
    releaseCoeff = (float) std::exp (-1.0 / (0.060 * sampleRate));     // ~60 ms exponential release
    gainCoeff = (float) std::exp (-1.0 / (0.020 * sampleRate));        // 20 ms gain smoothing
    reset();
}

void ToneVoices::reset() noexcept
{
    for (auto& v : voices)
        v = Voice {};
    counter = 0;
}

void ToneVoices::noteOn (int note, float velocity) noexcept
{
    if (note < 0 || note > 127)
        return;

    // Reuse the voice already on this note, else a free one, else steal the oldest.
    Voice* target = nullptr;
    for (auto& v : voices)
        if (v.note == note) { target = &v; break; }
    if (target == nullptr)
        for (auto& v : voices)
            if (v.note < 0) { target = &v; break; }
    if (target == nullptr)
    {
        target = &voices[0];
        for (auto& v : voices)
            if (v.age < target->age)
                target = &v;
    }

    const double hz = 440.0 * std::pow (2.0, (note - 69) / 12.0);
    if (target->note != note)
        target->env = 0.0f;
    target->note = note;
    target->velocity = velocity < 0.0f ? 0.0f : (velocity > 1.0f ? 1.0f : velocity);
    target->increment = hz / sampleRate;
    target->releasing = false;
    target->age = ++counter;
}

void ToneVoices::noteOff (int note) noexcept
{
    for (auto& v : voices)
        if (v.note == note)
            v.releasing = true;
}

void ToneVoices::allNotesOff() noexcept
{
    for (auto& v : voices)
        if (v.note >= 0)
            v.releasing = true;
}

void ToneVoices::render (float* left, float* right, int numSamples, float gainLinear) noexcept
{
    for (int i = 0; i < numSamples; ++i)
    {
        gainSmoothed = gainLinear + gainCoeff * (gainSmoothed - gainLinear);
        float sum = 0.0f;

        for (auto& v : voices)
        {
            if (v.note < 0)
                continue;

            if (v.releasing)
            {
                v.env *= releaseCoeff;
                if (v.env < silence)
                {
                    v = Voice {};
                    continue;
                }
            }
            else if (v.env < 1.0f)
            {
                v.env += attackStep;
                if (v.env > 1.0f)
                    v.env = 1.0f;
            }

            // Sine with a little triangle in it: easy to hear on small speakers.
            const double p = v.phase;
            const float s = (float) std::sin (twoPi * p);
            const float tri = (float) (p < 0.5 ? 4.0 * p - 1.0 : 3.0 - 4.0 * p);
            sum += (0.8f * s + 0.2f * tri) * v.env * v.velocity * 0.25f;

            v.phase += v.increment;
            if (v.phase >= 1.0)
                v.phase -= 1.0;
        }

        const float out = sum * gainSmoothed;
        left[i] += out;
        if (right != nullptr && right != left)
            right[i] += out;
    }
}

int ToneVoices::activeVoices() const noexcept
{
    int n = 0;
    for (auto& v : voices)
        if (v.note >= 0)
            ++n;
    return n;
}
} // namespace ttmix::sampler
