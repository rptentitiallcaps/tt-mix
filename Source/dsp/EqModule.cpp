#include "EqModule.h"

namespace ttmix::dsp
{
EqModule::BandType EqModule::bandType (int band) noexcept
{
    switch (band)
    {
        case 0: return BandType::HighPass;
        case 1: return BandType::LowShelf;
        case 6: return BandType::HighShelf;
        case 7: return BandType::LowPass;
        default: return BandType::Peak;
    }
}

bool EqModule::bandHasGain (int band) noexcept
{
    const auto t = bandType (band);
    return t != BandType::HighPass && t != BandType::LowPass;
}

BiquadCoeffs EqModule::makeCoeffs (int band, const BandParams& p, double sr) noexcept
{
    // Gain bands are always running: switched off they glide to 0 dB, which is an exact identity.
    const double gain = p.on ? (double) p.gainDb : 0.0;

    switch (bandType (band))
    {
        case BandType::HighPass:  return p.on ? BiquadCoeffs::highPass (sr, p.freq, p.q) : BiquadCoeffs {};
        case BandType::LowPass:   return p.on ? BiquadCoeffs::lowPass (sr, p.freq, p.q) : BiquadCoeffs {};
        case BandType::LowShelf:  return BiquadCoeffs::lowShelf (sr, p.freq, p.q, gain);
        case BandType::HighShelf: return BiquadCoeffs::highShelfMatched (sr, p.freq, p.q, gain);
        case BandType::Peak:      return BiquadCoeffs::peakMatched (sr, p.freq, p.q, gain);
    }
    return {};
}

double EqModule::magnitudeDb (const Settings& s, double sr, double freq) noexcept
{
    double mag = 1.0;
    for (int b = 0; b < numBands; ++b)
        if (s[(size_t) b].on)
            mag *= makeCoeffs (b, s[(size_t) b], sr).magnitude (sr, freq);

    return 20.0 * std::log10 (std::max (mag, 1.0e-9));
}

void EqModule::prepare (double newSampleRate) noexcept
{
    sampleRate = newSampleRate;
    // About 20 ms time constant, evaluated once per chunk.
    smoothCoef = 1.0 - std::exp (-(double) chunk / (sampleRate * 0.02));
    needsSnap = true;
    reset();
}

void EqModule::reset() noexcept
{
    for (auto& band : states)
        for (auto& st : band)
            st.reset();
}

bool EqModule::advanceSmoothing() noexcept
{
    if (needsSnap)
    {
        current = target;
        needsSnap = false;
        return true;
    }

    const double k = smoothCoef;
    bool changed = false;
    for (size_t b = 0; b < (size_t) numBands; ++b)
    {
        auto& c = current[b];
        const auto& t = target[b];

        // Gain bands glide their gain to 0 dB instead of switching abruptly.
        if (bandHasGain ((int) b))
        {
            const float tGain = t.on ? t.gainDb : 0.0f;
            const float cGain = c.on ? c.gainDb : 0.0f;
            const float nextGain = std::abs (tGain - cGain) < 1.0e-4f ? tGain : cGain + (float) ((tGain - cGain) * k);
            if (nextGain != c.gainDb || ! c.on)
            {
                c.gainDb = nextGain;
                c.on = true;
                changed = true;
            }
        }
        else
        {
            // A filter switched back on starts from silence, not from its state of long ago.
            if (t.on && ! c.on)
                for (auto& st : states[b])
                    st.reset();
            if (c.on != t.on)
            {
                c.on = t.on;
                changed = true;
            }
            c.gainDb = 0.0f;
        }

        if (std::abs (t.freq - c.freq) > 1.0e-3f)
        {
            const double logF = std::log (c.freq) + (std::log (t.freq) - std::log (c.freq)) * k;
            c.freq = (float) std::exp (logF);
            changed = true;
        }
        else if (c.freq != t.freq)
        {
            c.freq = t.freq;
            changed = true;
        }

        if (std::abs (t.q - c.q) > 1.0e-4f)
        {
            c.q = c.q + (float) ((t.q - c.q) * k);
            changed = true;
        }
        else if (c.q != t.q)
        {
            c.q = t.q;
            changed = true;
        }
    }
    return changed;
}

void EqModule::updateCoeffs() noexcept
{
    for (int b = 0; b < numBands; ++b)
        coeffs[(size_t) b] = makeCoeffs (b, current[(size_t) b], sampleRate);
}

void EqModule::process (float* const* channels, int numChannels, int numSamples) noexcept
{
    numChannels = std::min (numChannels, maxChannels);

    for (int start = 0; start < numSamples; start += chunk)
    {
        const int n = std::min (chunk, numSamples - start);
        if (advanceSmoothing())
            updateCoeffs();

        for (int b = 0; b < numBands; ++b)
        {
            const auto& band = current[(size_t) b];
            const bool active = bandHasGain (b) ? std::abs (band.gainDb) > 1.0e-4f : band.on;
            if (! active)
                continue;

            const auto& c = coeffs[(size_t) b];

            for (int ch = 0; ch < numChannels; ++ch)
            {
                auto& st = states[(size_t) b][(size_t) ch];
                float* data = channels[ch] + start;
                for (int i = 0; i < n; ++i)
                    data[i] = st.process (data[i], c);
            }
        }
    }
}
} // namespace ttmix::dsp
