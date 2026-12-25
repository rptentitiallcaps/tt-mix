#include "EqModule.h"

#include <algorithm>
#include <cmath>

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

void EqModule::fftInPlace (std::complex<double>* data, int n, bool inverse) noexcept
{
    // Precomputed twiddle table up to 4096 (zero runtime std::cos/std::sin inside butterfly!).
    struct TwiddleCache
    {
        enum { kMaxN = 4096 };
        double cosT[kMaxN / 2] {};
        double sinT[kMaxN / 2] {};
        TwiddleCache() noexcept
        {
            constexpr double twoPi = 6.283185307179586476925;
            for (int k = 0; k < kMaxN / 2; ++k)
            {
                const double ang = twoPi * (double) k / (double) kMaxN;
                cosT[k] = std::cos (ang);
                sinT[k] = std::sin (ang);
            }
        }
        static const TwiddleCache& get() noexcept
        {
            static const TwiddleCache c;
            return c;
        }
    };

    for (int i = 1, j = 0; i < n; ++i)
    {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j)
            std::swap (data[i], data[j]);
    }

    const auto& tw = TwiddleCache::get();
    const double sign = inverse ? 1.0 : -1.0;
    const bool useCache = (n <= TwiddleCache::kMaxN);
    for (int len = 2; len <= n; len <<= 1)
    {
        const int half = len >> 1;
        if (useCache)
        {
            const int stride = TwiddleCache::kMaxN / len;
            for (int i = 0; i < n; i += len)
            {
                for (int j = 0; j < half; ++j)
                {
                    const int idx = j * stride;
                    const std::complex<double> w (tw.cosT[idx], sign * tw.sinT[idx]);
                    const auto u = data[i + j];
                    const auto v = data[i + j + half] * w;
                    data[i + j] = u + v;
                    data[i + j + half] = u - v;
                }
            }
        }
        else
        {
            constexpr double twoPi = 6.283185307179586476925;
            const double ang = (inverse ? twoPi : -twoPi) / (double) len;
            const std::complex<double> wlen (std::cos (ang), std::sin (ang));
            for (int i = 0; i < n; i += len)
            {
                std::complex<double> w (1.0, 0.0);
                for (int j = 0; j < half; ++j)
                {
                    const auto u = data[i + j];
                    const auto v = data[i + j + half] * w;
                    data[i + j] = u + v;
                    data[i + j + half] = u - v;
                    w *= wlen;
                }
            }
        }
    }

    if (inverse)
    {
        const double invN = 1.0 / (double) n;
        for (int i = 0; i < n; ++i)
            data[i] *= invN;
    }
}

void EqModule::prepare (double newSampleRate) noexcept
{
    sampleRate = std::max (8000.0, newSampleRate);
    smoothCoef = 1.0 - std::exp (-(double) chunk / (sampleRate * 0.02));
    dynAtt = (float) (1.0 - std::exp (-1.0 / (sampleRate * 0.010)));
    dynRel = (float) (1.0 - std::exp (-1.0 / (sampleRate * 0.120)));
    f0LpC = BiquadCoeffs::lowPass (sampleRate, 320.0, 0.707);
    f0LpS.reset();

    // Pre-allocate all partitioned FFT buffers here (strictly 0 heap allocation in process()).
    if (! lpPrepared)
    {
        designBuf.assign ((size_t) lpDesignFft, { 0.0, 0.0 });
        firTime.assign ((size_t) lpTaps, 0.0f);
        for (auto& h : partH)
            h.assign ((size_t) lpFftN, { 0.0, 0.0 });
        for (auto& chFdl : fdl)
            for (auto& slot : chFdl)
                slot.assign ((size_t) lpFftN, { 0.0, 0.0 });
        fftScratch.assign ((size_t) lpFftN, { 0.0, 0.0 });
        lpPrepared = true;
    }

    needsSnap = true;
    reset();
}

void EqModule::resetLinearState() noexcept
{
    for (auto& chFdl : fdl)
        for (auto& slot : chFdl)
            std::fill (slot.begin(), slot.end(), std::complex<double> { 0.0, 0.0 });
    for (auto& a : inAccum) a.fill (0.0f);
    for (auto& p : prevInBlock) p.fill (0.0f);
    for (auto& o : outReady) o.fill (0.0f);
    fdlPos = 0;
    accumPos = 0;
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
    dynEnv.fill (0.0f);
    f0LpS.reset();
    f0Prev = 0.0f;
    f0SamplesSinceZc = 0;
    f0TrackHz = 115.0f;
    f0MinHz = 115.0f;
    autoHpfHz.store (86.0f, std::memory_order_relaxed);
    resetLinearState();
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
    if (! lpPrepared)
        return;

    // 1. Sample exact combined 8-band magnitude response on a 4096-point grid (11.7 Hz @ 48 kHz).
    const int extraHpfStages = (hpfSlope == 2 ? 3 : (hpfSlope == 1 ? 1 : 0));
    const BiquadCoeffs hpfExtraC = (current[0].on && extraHpfStages > 0)
                                       ? BiquadCoeffs::highPass (sampleRate, current[0].freq, 0.707)
                                       : BiquadCoeffs {};

    bool anyActive = false;
    for (int b = 0; b < numBands; ++b)
    {
        const auto& p = current[(size_t) b];
        if (bandHasGain (b) ? (std::abs (p.gainDb) > 1.0e-3f) : p.on)
            anyActive = true;
    }
    firIsFlat = ! anyActive;
    if (firIsFlat)
    {
        firDirty = false;
        return;
    }

    constexpr int halfDesign = lpDesignFft / 2;
    for (int k = 0; k <= halfDesign; ++k)
    {
        const double hz = std::max (5.0, (double) k * sampleRate / (double) lpDesignFft);
        double m = 1.0;
        for (int b = 0; b < numBands; ++b)
        {
            const auto& p = current[(size_t) b];
            const bool active = bandHasGain (b) ? (std::abs (p.gainDb) > 1.0e-4f) : p.on;
            if (active)
            {
                m *= coeffs[(size_t) b].magnitude (sampleRate, hz);
                if (b == 0 && extraHpfStages > 0)
                {
                    const double em = hpfExtraC.magnitude (sampleRate, hz);
                    for (int s = 0; s < extraHpfStages; ++s)
                        m *= em;
                }
            }
        }
        const double clamped = std::clamp (m, 1.0e-4, 6.0);
        designBuf[(size_t) k] = { clamped, 0.0 };
        if (k > 0 && k < halfDesign)
            designBuf[(size_t) (lpDesignFft - k)] = { clamped, 0.0 };
    }

    // 2. Inverse FFT -> zero-phase impulse centered at 0 -> shift to lpHalf and Hamming-window over 2048 taps
    //    (narrower main lobe than Hann -> < 0.25 dB accuracy down to 100 Hz).
    fftInPlace (designBuf.data(), lpDesignFft, true);
    constexpr double twoPi = 6.283185307179586476925;
    for (int n = 0; n < lpTaps; ++n)
    {
        const int srcIdx = (n - lpHalf + lpDesignFft) & (lpDesignFft - 1);
        const double win = 0.54 - 0.46 * std::cos (twoPi * (double) n / (double) (lpTaps - 1));
        firTime[(size_t) n] = (float) (designBuf[(size_t) srcIdx].real() * win);
    }

    // 3. Partition the 2048-tap FIR into 4 x 512-sample blocks and pre-transform each to 1024-pt FFT.
    for (int p = 0; p < lpParts; ++p)
    {
        auto& hp = partH[(size_t) p];
        std::fill (hp.begin(), hp.end(), std::complex<double> { 0.0, 0.0 });
        for (int i = 0; i < lpBlock; ++i)
            hp[(size_t) i] = { (double) firTime[(size_t) (p * lpBlock + i)], 0.0 };
        fftInPlace (hp.data(), lpFftN, false);
    }

    firDirty = false;
}

void EqModule::processLinearBlock (int numChannels) noexcept
{
    for (int ch = 0; ch < numChannels; ++ch)
    {
        auto& curFdl = fdl[(size_t) ch][(size_t) fdlPos];
        for (int i = 0; i < lpBlock; ++i)
        {
            curFdl[(size_t) i] = { (double) prevInBlock[(size_t) ch][(size_t) i], 0.0 };
            curFdl[(size_t) (lpBlock + i)] = { (double) inAccum[(size_t) ch][(size_t) i], 0.0 };
        }
        prevInBlock[(size_t) ch] = inAccum[(size_t) ch];
        fftInPlace (curFdl.data(), lpFftN, false);

        std::fill (fftScratch.begin(), fftScratch.end(), std::complex<double> { 0.0, 0.0 });
        for (int p = 0; p < lpParts; ++p)
        {
            const int slot = (fdlPos - p + lpParts) % lpParts;
            const auto& xk = fdl[(size_t) ch][(size_t) slot];
            const auto& hk = partH[(size_t) p];
            for (int k = 0; k < lpFftN; ++k)
                fftScratch[(size_t) k] += xk[(size_t) k] * hk[(size_t) k];
        }
        fftInPlace (fftScratch.data(), lpFftN, true);

        // Overlap-save: valid linear convolution output is the second half [lpBlock .. lpFftN - 1].
        for (int i = 0; i < lpBlock; ++i)
            outReady[(size_t) ch][(size_t) i] = (float) fftScratch[(size_t) (lpBlock + i)].real();
    }
    fdlPos = (fdlPos + 1) % lpParts;
}

void EqModule::process (float* const* channels, int numChannels, int numSamples,
                        const float* const* sidechain, int sidechainChannels) noexcept
{
    numChannels = std::min (numChannels, maxChannels);

    // Pitch-Based Auto-HPF (VoiceAssist style): estimate fundamental f0 on <320 Hz lowpassed mono
    // and steer band 0 HPF smoothly to 0.75 * f0_min clamped to [60, 130] Hz (zero alloc).
    if (autoHpf && numChannels > 0)
    {
        float rmsSq = 0.0f;
        for (int i = 0; i < numSamples; ++i)
        {
            const float m = numChannels > 1 ? 0.5f * (channels[0][i] + channels[1][i]) : channels[0][i];
            const float lp = f0LpS.process (std::isfinite (m) ? m : 0.0f, f0LpC);
            rmsSq += lp * lp;
            ++f0SamplesSinceZc;
            if (f0Prev <= 0.0f && lp > 0.0f)
            {
                if (f0SamplesSinceZc > 0)
                {
                    const float instHz = (float) sampleRate / (float) f0SamplesSinceZc;
                    if (instHz >= 75.0f && instHz <= 320.0f)
                    {
                        f0TrackHz += 0.08f * (instHz - f0TrackHz);
                        if (rmsSq / (float) (i + 1) > 1.0e-5f)
                            f0MinHz = std::min (f0MinHz * 1.0005f, std::max (75.0f, f0TrackHz));
                    }
                }
                f0SamplesSinceZc = 0;
            }
            f0Prev = lp;
        }
        const float desiredHpf = std::clamp (0.75f * f0MinHz, 60.0f, 130.0f);
        autoHpfHz.store (desiredHpf, std::memory_order_relaxed);
        target[0].on = true;
        target[0].freq = desiredHpf;
    }

    const bool doMs = (msMode != 0 && numChannels == 2);

    // Optional Mid/Side encode (processed in-place, decoded cleanly at exit).
    if (doMs)
    {
        for (int i = 0; i < numSamples; ++i)
        {
            const float l = channels[0][i], r = channels[1][i];
            channels[0][i] = 0.5f * (l + r); // Mid
            channels[1][i] = 0.5f * (l - r); // Side
        }
    }

    const int chStart = (doMs && msMode == 2) ? 1 : 0;
    const int chEnd = (doMs && msMode == 1) ? 1 : numChannels;

    for (int start = 0; start < numSamples; start += chunk)
    {
        const int n = std::min (chunk, numSamples - start);
        if (advanceSmoothing())
            updateCoeffs();

        if (linearPhase && lpPrepared)
        {
            if (firDirty)
                rebuildLinearFir();
            if (firIsFlat)
                continue;
            for (int i = 0; i < n; ++i)
            {
                for (int ch = 0; ch < numChannels; ++ch)
                {
                    inAccum[(size_t) ch][(size_t) accumPos] = channels[ch][start + i];
                    if (ch >= chStart && ch < chEnd)
                        channels[ch][start + i] = outReady[(size_t) ch][(size_t) accumPos];
                }
                if (++accumPos >= lpBlock)
                {
                    accumPos = 0;
                    processLinearBlock (numChannels);
                }
            }
            continue;
        }

        const bool useSc = extSc && sidechain != nullptr && sidechainChannels > 0;

        for (int b = 0; b < numBands; ++b)
        {
            const auto& band = current[(size_t) b];
            const int dynSlot = (b >= 1 && b <= 6) ? (b - 1) : -1;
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
                    float mono = 0.0f;
                    if (useSc)
                        mono = sidechainChannels > 1 ? 0.5f * (sidechain[0][start + i] + sidechain[1][start + i])
                                                     : sidechain[0][start + i];
                    else
                        mono = numChannels > 1 ? 0.5f * (channels[0][start + i] + channels[1][start + i])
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

            for (int ch = chStart; ch < chEnd; ++ch)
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

    if (doMs)
    {
        for (int i = 0; i < numSamples; ++i)
        {
            const float m = channels[0][i], s = channels[1][i];
            channels[0][i] = m + s;
            channels[1][i] = m - s;
        }
    }
}
} // namespace ttmix::dsp
