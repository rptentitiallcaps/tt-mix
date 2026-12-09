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
    dynAtt = (float) (1.0 - std::exp (-1.0 / (sampleRate * 0.010)));
    dynRel = (float) (1.0 - std::exp (-1.0 / (sampleRate * 0.120)));
    needsSnap = true;
    reset();
}

void EqModule::reset() noexcept
{
    for (auto& band : states)
        for (auto& st : band)
            st.reset();
    for (auto& stage : hpfExtra)
        for (auto& st : stage)
            st.reset();
    for (auto& st : dynDetState)
        st.reset();
    dynEnv = { 0.0f, 0.0f };
    for (auto& r : firRing)
        r.fill (0.0f);
    firPos = 0;
    firDirty = true;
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
    firDirty = true;
}

void EqModule::rebuildLinearFir() noexcept
{
    // Symmetric 63-tap zero-phase FIR kernel sampled from the exact 8-band magnitude response (Hann-windowed).
    constexpr int fftN = 64;
    constexpr int halfBins = fftN / 2;
    std::array<double, halfBins + 1> mag {};
    for (int k = 0; k <= halfBins; ++k)
    {
        const double hz = std::max (5.0, (double) k * sampleRate / (double) fftN);
        double m = 1.0;
        for (int b = 0; b < numBands; ++b)
        {
            const auto& p = current[(size_t) b];
            const bool active = bandHasGain (b) ? (std::abs (p.gainDb) > 1.0e-4f) : p.on;
            if (active)
                m *= coeffs[(size_t) b].magnitude (sampleRate, hz);
        }
        mag[(size_t) k] = std::clamp (m, 0.001, 10.0);
    }

    constexpr double pi = 3.14159265358979323846;
    for (int n = 0; n < firTaps; ++n)
    {
        const int m = n - firHalf;
        double sum = mag[0] + (m % 2 == 0 ? mag[halfBins] : -mag[halfBins]);
        for (int k = 1; k < halfBins; ++k)
            sum += 2.0 * mag[(size_t) k] * std::cos (2.0 * pi * (double) k * (double) m / (double) fftN);
        const double win = 0.5 - 0.5 * std::cos (2.0 * pi * (double) n / (double) (firTaps - 1));
        firKernel[(size_t) n] = (float) ((sum / (double) fftN) * win);
    }
    firDirty = false;
}

void EqModule::process (float* const* channels, int numChannels, int numSamples) noexcept
{
    numChannels = std::min (numChannels, maxChannels);

    for (int start = 0; start < numSamples; start += chunk)
    {
        const int n = std::min (chunk, numSamples - start);
        if (advanceSmoothing())
            updateCoeffs();

        if (linearPhase)
        {
            if (firDirty)
                rebuildLinearFir();
            for (int i = 0; i < n; ++i)
            {
                const int wPos = firPos;
                for (int ch = 0; ch < numChannels; ++ch)
                {
                    auto& ring = firRing[(size_t) ch];
                    ring[(size_t) wPos] = channels[ch][start + i];
                    float acc = 0.0f;
                    int idx = wPos;
                    for (int t = 0; t < firTaps; ++t)
                    {
                        acc += ring[(size_t) idx] * firKernel[(size_t) t];
                        if (--idx < 0)
                            idx = firTaps - 1;
                    }
                    channels[ch][start + i] = acc;
                }
                if (++firPos >= firTaps)
                    firPos = 0;
            }
            continue;
        }

        for (int b = 0; b < numBands; ++b)
        {
            const auto& band = current[(size_t) b];
            const int dynSlot = (b == 2 ? 0 : (b == 4 ? 1 : -1));
            const bool hasDyn = dynSlot >= 0 && std::abs (dynAmount[(size_t) dynSlot]) > 0.05f;
            const bool active = bandHasGain (b) ? (std::abs (band.gainDb) > 1.0e-4f || hasDyn) : band.on;
            if (! active)
                continue;

            BiquadCoeffs c = coeffs[(size_t) b];
            if (hasDyn)
            {
                const auto detC = BiquadCoeffs::bandPass (sampleRate, band.freq, std::max (0.5, (double) band.q));
                float& env = dynEnv[(size_t) dynSlot];
                auto& dst = dynDetState[(size_t) dynSlot];
                for (int i = 0; i < n; ++i)
                {
                    const float mono = numChannels > 1 ? 0.5f * (channels[0][start + i] + channels[1][start + i])
                                                       : channels[0][start + i];
                    const float det = std::abs (dst.process (mono, detC));
                    env += (det > env ? dynAtt : dynRel) * (det - env);
                }
                const float detDb = 20.0f * std::log10 (std::max (env, 1.0e-6f));
                const float strength = std::clamp ((detDb + 36.0f) / 24.0f, 0.0f, 1.0f);
                BandParams mod = band;
                mod.gainDb = std::clamp (band.gainDb + dynAmount[(size_t) dynSlot] * strength, -18.0f, 18.0f);
                c = makeCoeffs (b, mod, sampleRate);
            }

            const int extraHpfStages = (b == 0 ? (hpfSlope == 2 ? 3 : (hpfSlope == 1 ? 1 : 0)) : 0);
            const BiquadCoeffs cExtra = extraHpfStages > 0 ? BiquadCoeffs::highPass (sampleRate, band.freq, 0.707) : c;

            for (int ch = 0; ch < numChannels; ++ch)
            {
                auto& st = states[(size_t) b][(size_t) ch];
                float* data = channels[ch] + start;
                for (int i = 0; i < n; ++i)
                {
                    float y = st.process (data[i], c);
                    for (int s = 0; s < extraHpfStages; ++s)
                        y = hpfExtra[(size_t) s][(size_t) ch].process (y, cExtra);
                    data[i] = y;
                }
            }
        }
    }
}
} // namespace ttmix::dsp
