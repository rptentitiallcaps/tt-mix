// Stereo Imager, Unmask, Multiband Dynamics, Mid/Side EQ, Dither, Reference Match.

#include "DspUtil.h"
#include "Modules.h"
#include "Oversampler.h"

namespace ttmix::dsp
{
namespace
{
// Linkwitz-Riley 4th order section (two Butterworth biquads).
struct Lr4
{
    Biquad a, b;
    void set (const BiquadCoeffs& c) noexcept { a.set (c); b.set (c); }
    void reset() noexcept { a.reset(); b.reset(); }
    float process (float x) noexcept { return b.process (a.process (x)); }
};

// ---- Stereo imager ------------------------------------------------------------------

class Imager final : public ModuleDsp
{
public:
    enum { width, bassMono, monoFreq, balance };

    void prepare (double sr, int, int) override
    {
        sampleRate = sr;
        widthS.setTime (sr, 20.0);
        balS.setTime (sr, 20.0);
        bassS.setTime (sr, 20.0);
        reset();
    }
    void reset() noexcept override
    {
        sideHp.reset();
        lastFreq = -1.0f;
        widthS.snap (-1.0f);
    }
    void process (const float* v, const ProcessContext&, float* const* ch, int nch, int n) noexcept override
    {
        if (nch < 2)
            return;
        if (widthS.cur < 0.0f)
        {
            widthS.snap (v[width] / 100.0f);
            balS.snap (v[balance] / 100.0f);
            bassS.snap (isOn (v[bassMono]) ? 1.0f : 0.0f);
        }
        widthS.set (v[width] / 100.0f);
        balS.set (v[balance] / 100.0f);
        bassS.set (isOn (v[bassMono]) ? 1.0f : 0.0f);
        if (std::abs (lastFreq - v[monoFreq]) > 0.5f)
        {
            lastFreq = v[monoFreq];
            sideHp.set (BiquadCoeffs::highPass (sampleRate, lastFreq, 0.7071));
        }

        double lr = 0.0, ll = 0.0, rr = 0.0;
        for (int i = 0; i < n; ++i)
        {
            const float l = ch[0][i], r = ch[1][i];
            const float mid = 0.5f * (l + r);
            const float side = 0.5f * (l - r);
            const float hp = sideHp.process (side);
            const float b = bassS.next();
            const float s = (side + (hp - side) * b) * widthS.next();
            const float bal = balS.next();
            const float outL = (mid + s) * std::min (1.0f, 1.0f - bal);
            const float outR = (mid - s) * std::min (1.0f, 1.0f + bal);
            ch[0][i] = outL;
            ch[1][i] = outR;
            lr += (double) outL * outR;
            ll += (double) outL * outL;
            rr += (double) outR * outR;
        }
        setMeter (ll * rr > 1.0e-12 ? (float) (lr / std::sqrt (ll * rr)) : 1.0f);
    }

private:
    double sampleRate = 44100.0;
    Lr4 sideHp;
    Smooth widthS, balS, bassS;
    float lastFreq = -1.0f;
};

// ---- Unmask -------------------------------------------------------------------------
// Dips this track (beat, bus) in the bands the linked vocal track is using right now.

class Unmask final : public ModuleDsp
{
public:
    enum { amount, sensitivity, focus };
    static constexpr int numBands = 6;
    static constexpr float centres[numBands] = { 250.0f, 500.0f, 1000.0f, 2000.0f, 4000.0f, 8000.0f };

    void prepare (double sr, int, int) override
    {
        sampleRate = sr;
        reset();
    }
    void reset() noexcept override
    {
        for (auto& b : filters)
            for (auto& f : b)
                f.reset();
        gains.fill (0.0f);
        shown.fill (100.0f);
    }
    void process (const float* v, const ProcessContext& ctx, float* const* ch, int nch, int n) noexcept override
    {
        const float maxDip = v[amount] / 100.0f * 5.0f; // per band; neighbours overlap to ~8 dB
        const float thr = -60.0f + (100.0f - v[sensitivity]) * 0.4f;
        const bool presence = choiceIndex (v[focus], 2) == 1;
        const float coef = 1.0f - std::exp (-(float) n / (float) (sampleRate * 0.08));
        float deepest = 0.0f;

        for (int b = 0; b < numBands; ++b)
        {
            float target = 0.0f;
            if (ctx.linkedVocalBands != nullptr && (! presence || (b >= 2 && b <= 4)))
            {
                const float level = (*ctx.linkedVocalBands)[(size_t) b];
                target = -maxDip * clampf ((level - thr) / 24.0f, 0.0f, 1.0f);
            }
            gains[(size_t) b] += coef * (target - gains[(size_t) b]);
            deepest = std::max (deepest, -gains[(size_t) b]);

            if (std::abs (gains[(size_t) b] - shown[(size_t) b]) > 0.02f)
            {
                shown[(size_t) b] = gains[(size_t) b];
                const auto c = BiquadCoeffs::peak (sampleRate, centres[b], 1.2, gains[(size_t) b]);
                for (auto& f : filters[(size_t) b])
                    f.set (c);
            }
        }

        const int nc = std::min (nch, 2);
        for (int c = 0; c < nc; ++c)
            for (int b = 0; b < numBands; ++b)
            {
                auto& f = filters[(size_t) b][(size_t) c];
                for (int i = 0; i < n; ++i)
                    ch[c][i] = f.process (ch[c][i]);
            }
        pushMeterMax (deepest);
    }

private:
    double sampleRate = 44100.0;
    std::array<std::array<Biquad, 2>, numBands> filters;
    std::array<float, numBands> gains {}, shown {};
};

// ---- Multiband dynamics (upward + downward, 3 bands) --------------------------------

class Multiband final : public ModuleDsp
{
public:
    enum { depth, time, upward, downward, output, xLow, xHigh,
           lowDown, lowUp, lowGain, midDown, midUp, midGain, highDown, highUp, highGain };

    void prepare (double sr, int, int) override
    {
        sampleRate = sr;
        depthS.setTime (sr, 20.0);
        outS.setTime (sr, 20.0);
        reset();
    }
    void reset() noexcept override
    {
        for (auto& c : chans)
            for (auto& f : c.f)
                f.reset();
        envs.fill (0.0f);
        lastLow = lastHigh = -1.0f;
        depthS.snap (-1.0f);
    }
    void process (const float* v, const ProcessContext&, float* const* ch, int nch, int n) noexcept override
    {
        const float f1 = clampf (v[xLow], 20.0f, 2000.0f);
        const float f2 = std::max (v[xHigh], f1 * 2.0f);
        if (std::abs (f1 - lastLow) > 0.5f || std::abs (f2 - lastHigh) > 0.5f)
        {
            lastLow = f1;
            lastHigh = f2;
            const auto lp1 = BiquadCoeffs::lowPass (sampleRate, f1, 0.7071), hp1 = BiquadCoeffs::highPass (sampleRate, f1, 0.7071);
            const auto lp2 = BiquadCoeffs::lowPass (sampleRate, f2, 0.7071), hp2 = BiquadCoeffs::highPass (sampleRate, f2, 0.7071);
            for (auto& c : chans)
            {
                c.f[0].set (lp1);
                c.f[1].set (hp1);
                c.f[2].set (lp2);
                c.f[3].set (hp2);
                c.f[4].set (lp2); // all-pass for the low band: LP + HP at f2
                c.f[5].set (hp2);
            }
        }
        if (depthS.cur < 0.0f)
        {
            depthS.snap (v[depth] / 100.0f);
            outS.snap (dbToGain (v[output]));
        }
        depthS.set (v[depth] / 100.0f);
        outS.set (dbToGain (v[output]));

        const float t = clampf (v[time] / 100.0f, 0.1f, 10.0f);
        const float att = onePoleCoef (sampleRate, 3.0 * t), rel = onePoleCoef (sampleRate, 80.0 * t);
        const float downRatio = 1.0f + v[downward] / 100.0f * 9.0f;
        const float upAmount = v[upward] / 100.0f;
        const float downSlope = 1.0f - 1.0f / downRatio;
        const float thrDown[3] = { v[lowDown], v[midDown], v[highDown] };
        const float thrUp[3] = { v[lowUp], v[midUp], v[highUp] };
        const float bandGain[3] = { dbToGain (v[lowGain]), dbToGain (v[midGain]), dbToGain (v[highGain]) };
        const int nc = std::min (nch, 2);
        float maxGr = 0.0f;

        for (int i = 0; i < n; ++i)
        {
            float bands[2][3] {};
            float peak[3] {};
            for (int c = 0; c < nc; ++c)
            {
                auto& s = chans[(size_t) c];
                const float x = ch[c][i];
                const float low = s.f[0].process (x);
                const float rest = s.f[1].process (x);
                bands[c][1] = s.f[2].process (rest);
                bands[c][2] = s.f[3].process (rest);
                bands[c][0] = s.f[4].process (low) + s.f[5].process (low);
                for (int b = 0; b < 3; ++b)
                    peak[b] = std::max (peak[b], std::abs (bands[c][b]));
            }

            const float d = depthS.next();
            const float o = outS.next();
            float gain[3];
            for (int b = 0; b < 3; ++b)
            {
                float& e = envs[(size_t) b];
                e += (peak[b] > e ? att : rel) * (peak[b] - e);
                const float level = gainToDb (e);
                float g = 0.0f;
                if (level > thrDown[b])
                {
                    g -= (level - thrDown[b]) * downSlope;
                    maxGr = std::max (maxGr, -g);
                }
                else if (level < thrUp[b] && level > -70.0f)
                {
                    g += std::min (18.0f, (thrUp[b] - level) * upAmount * 0.75f);
                }
                gain[b] = dbToGain (g) * bandGain[b];
            }

            for (int c = 0; c < nc; ++c)
            {
                const float dry = bands[c][0] + bands[c][1] + bands[c][2];
                const float wet = bands[c][0] * gain[0] + bands[c][1] * gain[1] + bands[c][2] * gain[2];
                ch[c][i] = (dry + (wet - dry) * d) * o;
            }
        }
        pushMeterMax (maxGr);
    }

private:
    struct Chan
    {
        std::array<Lr4, 6> f;
    };

    double sampleRate = 44100.0;
    std::array<Chan, 2> chans;
    std::array<float, 3> envs {};
    Smooth depthS, outS;
    float lastLow = -1.0f, lastHigh = -1.0f;
};

// ---- Mid/Side EQ (mastering) --------------------------------------------------------

class MsEq final : public ModuleDsp
{
public:
    enum { midLowFreq, midLowGain, midBellFreq, midBellGain, midHighFreq, midHighGain,
           sideLowCut, sideBellFreq, sideBellGain, sideHighFreq, sideHighGain, numParams };

    void prepare (double sr, int, int) override
    {
        sampleRate = sr;
        for (auto& s : smooth)
            s.setTime (sr, 30.0);
        reset();
    }
    void reset() noexcept override
    {
        for (auto& f : mid)
            f.reset();
        for (auto& f : side)
            f.reset();
        first = true;
    }
    void process (const float* v, const ProcessContext&, float* const* ch, int nch, int n) noexcept override
    {
        for (int k = 0; k < numParams; ++k)
        {
            if (first)
                smooth[(size_t) k].snap (v[k]);
            smooth[(size_t) k].set (v[k]);
        }
        first = false;

        for (int start = 0; start < n; start += 32)
        {
            const int end = std::min (n, start + 32);
            std::array<float, numParams> p {};
            for (int k = 0; k < numParams; ++k)
                p[(size_t) k] = smooth[(size_t) k].advance (end - start);

            mid[0].set (BiquadCoeffs::lowShelf (sampleRate, p[midLowFreq], 0.707, p[midLowGain]));
            mid[1].set (BiquadCoeffs::peak (sampleRate, p[midBellFreq], 0.8, p[midBellGain]));
            mid[2].set (BiquadCoeffs::highShelf (sampleRate, p[midHighFreq], 0.707, p[midHighGain]));
            side[0].set (p[sideLowCut] > 21.0f ? BiquadCoeffs::highPass (sampleRate, p[sideLowCut], 0.707) : BiquadCoeffs {});
            side[1].set (BiquadCoeffs::peak (sampleRate, p[sideBellFreq], 0.8, p[sideBellGain]));
            side[2].set (BiquadCoeffs::highShelf (sampleRate, p[sideHighFreq], 0.707, p[sideHighGain]));

            for (int i = start; i < end; ++i)
            {
                if (nch < 2)
                {
                    float m = ch[0][i];
                    for (auto& f : mid)
                        m = f.process (m);
                    ch[0][i] = m;
                    continue;
                }
                float m = 0.5f * (ch[0][i] + ch[1][i]);
                float s = 0.5f * (ch[0][i] - ch[1][i]);
                for (auto& f : mid)
                    m = f.process (m);
                for (auto& f : side)
                    s = f.process (s);
                ch[0][i] = m + s;
                ch[1][i] = m - s;
            }
        }
    }

private:
    double sampleRate = 44100.0;
    std::array<Biquad, 3> mid, side;
    std::array<Smooth, numParams> smooth;
    bool first = true;
};

// ---- Dither -------------------------------------------------------------------------

class Dither final : public ModuleDsp
{
public:
    enum { bits, shaping };

    void prepare (double, int, int) override { reset(); }
    void reset() noexcept override
    {
        for (auto& h : errHist)
            h.fill (0.0f);
    }
    void process (const float* v, const ProcessContext&, float* const* ch, int nch, int n) noexcept override
    {
        static constexpr int depths[] = { 24, 20, 16, 12, 8 };
        const int b = depths[choiceIndex (v[bits], 5)];
        const float q = std::ldexp (1.0f, -(b - 1));
        const bool shape = isOn (v[shaping]);
        const int nc = std::min (nch, 2);
        // Stage K1: 3rd-order Lipshitz/Wannamaker psychoacoustic noise-shaping coefficients
        // H(z) = 1 - 1.623 z^-1 + 0.982 z^-2 - 0.109 z^-3 (pushes quantization noise > 14 kHz).
        static constexpr float c1 = 1.623f, c2 = -0.982f, c3 = 0.109f;
        for (int c = 0; c < nc; ++c)
        {
            auto& e = errHist[(size_t) c];
            for (int i = 0; i < n; ++i)
            {
                const float fb = shape ? (c1 * e[0] + c2 * e[1] + c3 * e[2]) : 0.0f;
                const float x = ch[c][i] - fb;
                const float d = (noise.next() - noise.next()) * 0.5f * q;
                const float y = std::round ((x + d) / q) * q;
                const float err = clampf (y - x, -2.0f * q, 2.0f * q);
                e[2] = e[1];
                e[1] = e[0];
                e[0] = err;
                ch[c][i] = clampf (y, -1.0f, 1.0f - q);
            }
        }
    }

private:
    std::array<std::array<float, 3>, 2> errHist {};
    Noise noise;
};

// ---- Reference match ----------------------------------------------------------------
// Compares the long-term tonal balance of this track with a reference song and applies a
// smooth corrective EQ (10 octave bands). The overall level difference is ignored.

constexpr int refBands = 10;
constexpr float refCentres[refBands] = { 31.5f, 63.0f, 125.0f, 250.0f, 500.0f, 1000.0f, 2000.0f, 4000.0f, 8000.0f, 16000.0f };

class ReferenceMatch final : public ModuleDsp
{
public:
    enum { amount, speed };

    void prepare (double sr, int, int) override
    {
        sampleRate = sr;
        for (int b = 0; b < refBands; ++b)
            analysis[(size_t) b].set (BiquadCoeffs::bandPass (sr, std::min ((double) refCentres[b], sr * 0.45), 1.4));
        reset();
    }
    void reset() noexcept override
    {
        for (auto& f : analysis)
            f.reset();
        for (auto& b : eq)
            for (auto& f : b)
                f.reset();
        power.fill (0.0f);
        gains.fill (0.0f);
        shown.fill (100.0f);
        for (auto& l : liveBands)
            l.store (-100.0f);
    }
    void setExtraData (const float* data, int n) noexcept override
    {
        for (int b = 0; b < refBands; ++b)
            reference[(size_t) b].store (b < n ? data[b] : -100.0f);
    }
    int getExtraData (float* out, int max) const noexcept override
    {
        // Input bands, then the applied correction.
        int k = 0;
        for (int b = 0; b < refBands && k < max; ++b)
            out[k++] = liveBands[(size_t) b].load();
        for (int b = 0; b < refBands && k < max; ++b)
            out[k++] = applied[(size_t) b].load();
        return k;
    }

    void process (const float* v, const ProcessContext&, float* const* ch, int nch, int n) noexcept override
    {
        const int nc = std::min (nch, 2);
        const float tau = 1.0f + (100.0f - v[speed]) / 100.0f * 9.0f; // 1..10 s averaging
        const float coef = 1.0f - std::exp (-1.0f / (tau * (float) sampleRate));

        for (int i = 0; i < n; ++i)
        {
            const float mono = nc > 1 ? 0.5f * (ch[0][i] + ch[1][i]) : ch[0][i];
            for (int b = 0; b < refBands; ++b)
            {
                const float y = analysis[(size_t) b].process (mono);
                power[(size_t) b] += coef * (y * y - power[(size_t) b]);
            }
        }

        // Difference to the reference, with the average offset removed (tonal balance only).
        std::array<float, refBands> diff {};
        float mean = 0.0f;
        int used = 0;
        for (int b = 0; b < refBands; ++b)
        {
            const float in = 10.0f * std::log10 (power[(size_t) b] + 1.0e-12f);
            liveBands[(size_t) b].store (in);
            const float ref = reference[(size_t) b].load();
            if (ref > -90.0f && in > -90.0f)
            {
                diff[(size_t) b] = ref - in;
                mean += diff[(size_t) b];
                ++used;
            }
        }
        if (used > 0)
            mean /= (float) used;

        const float amt = v[amount] / 100.0f;
        const float blockCoef = 1.0f - std::exp (-(float) n / (float) (sampleRate * 0.3));
        for (int b = 0; b < refBands; ++b)
        {
            const bool valid = used > 2 && reference[(size_t) b].load() > -90.0f;
            const float target = valid ? clampf (diff[(size_t) b] - mean, -9.0f, 9.0f) * amt : 0.0f;
            gains[(size_t) b] += blockCoef * (target - gains[(size_t) b]);
            applied[(size_t) b].store (gains[(size_t) b]);
            if (std::abs (gains[(size_t) b] - shown[(size_t) b]) > 0.02f && refCentres[b] < sampleRate * 0.45)
            {
                shown[(size_t) b] = gains[(size_t) b];
                const auto c = BiquadCoeffs::peak (sampleRate, refCentres[b], 1.0, gains[(size_t) b]);
                for (auto& f : eq[(size_t) b])
                    f.set (c);
            }
        }

        for (int c = 0; c < nc; ++c)
            for (int b = 0; b < refBands; ++b)
            {
                auto& f = eq[(size_t) b][(size_t) c];
                for (int i = 0; i < n; ++i)
                    ch[c][i] = f.process (ch[c][i]);
            }
    }

private:
    double sampleRate = 44100.0;
    std::array<Biquad, refBands> analysis;
    std::array<std::array<Biquad, 2>, refBands> eq;
    std::array<float, refBands> power {}, gains {}, shown {};
    std::array<std::atomic<float>, refBands> reference {}, liveBands {}, applied {};
};
} // namespace

void ReferenceAnalyser::prepare (double sampleRate)
{
    for (int b = 0; b < refBands; ++b)
    {
        filters[(size_t) b].set (BiquadCoeffs::bandPass (sampleRate, std::min ((double) refCentres[b], sampleRate * 0.45), 1.4));
        filters[(size_t) b].reset();
    }
    sums.fill (0.0);
    count = 0;
}

void ReferenceAnalyser::push (const float* mono, int numSamples) noexcept
{
    for (int i = 0; i < numSamples; ++i)
        for (int b = 0; b < refBands; ++b)
        {
            const double y = filters[(size_t) b].process (mono[i]);
            sums[(size_t) b] += y * y;
        }
    count += numSamples;
}

std::array<float, 10> ReferenceAnalyser::result() const
{
    std::array<float, 10> out {};
    for (int b = 0; b < refBands; ++b)
        out[(size_t) b] = count > 0 ? (float) (10.0 * std::log10 (sums[(size_t) b] / (double) count + 1.0e-12)) : -100.0f;
    return out;
}

std::array<float, 10> analyseReferenceBands (const float* mono, int numSamples, double sampleRate)
{
    ReferenceAnalyser a;
    a.prepare (sampleRate);
    a.push (mono, numSamples);
    return a.result();
}

ModuleInfo makeImagerInfo()
{
    return { "imager", "Stereo Imager", "Imager", "\xc4\x90\xe1\xbb\x99 r\xe1\xbb\x99ng stereo (M/S), gom bass v\xe1\xbb\x81 mono, c\xc3\xa2n tr\xc3\xa1i ph\xe1\xba\xa3i. \xc4\x90o t\xc6\xb0\xc6\xa1ng quan pha", Category::Master, "imager_on", true,
             {
                 P::pct ("imager_width", "Imager Width", "Width", 0.0f, 200.0f, 100.0f),
                 P::toggle ("imager_bass_mono", "Imager Bass Mono", "Bass Mono", false),
                 P::hz ("imager_mono_freq", "Imager Mono Freq", "Mono Below", 20.0f, 500.0f, 120.0f),
                 P::pct ("imager_balance", "Imager Balance", "Balance", -100.0f, 100.0f, 0.0f),
             },
             [] { return std::make_unique<Imager>(); }, MeterKind::Correlation };
}

ModuleInfo makeUnmaskInfo()
{
    return { "unmask", "Unmask", "Unmask", "\xc4\x90\xe1\xba\xb7t tr\xc3\xaan beat ho\xe1\xba\xb7" "c bus: t\xe1\xbb\xb1 nh\xc6\xb0\xe1\xbb\x9dng ch\xe1\xbb\x97 cho vocal. C\xe1\xba\xa7n m\xe1\xbb\x99t B\xe1\xba\xbfp Anh Trung kh\xc3\xa1" "c \xe1\xbb\x9f vai tr\xc3\xb2 Vocal trong c\xc3\xb9ng project", Category::Master, "unmask_on", true,
             {
                 P::pct ("unmask_amount", "Unmask Amount", "Amount", 0.0f, 100.0f, 50.0f),
                 P::pct ("unmask_sensitivity", "Unmask Sensitivity", "Sensitivity", 0.0f, 100.0f, 50.0f),
                 P::choice ("unmask_focus", "Unmask Focus", "Focus", "Full|Presence", 0),
             },
             [] { return std::make_unique<Unmask>(); }, MeterKind::GainReduction };
}

ModuleInfo makeMultibandInfo()
{
    return { "mband", "Multiband", "Multiband", "N\xc3\xa9n 3 d\xe1\xba\xa3i l\xc3\xaan v\xc3\xa0 xu\xe1\xbb\x91ng (ki\xe1\xbb\x83u OTT): k\xc3\xa9o chi ti\xe1\xba\xbft nh\xe1\xbb\x8f l\xc3\xaan, \xc4\x91\xc3\xa8 \xc4\x91\xe1\xbb\x89nh xu\xe1\xbb\x91ng", Category::Master, "mband_on", true,
             {
                 P::pct ("mband_depth", "Multiband Depth", "Depth", 0.0f, 100.0f, 50.0f).inGroup ("DYNAMICS"),
                 P::make ("mband_time", "Multiband Time", "Time", 10.0f, 1000.0f, 100.0f, Unit::Percent).skew (100.0f).inGroup ("DYNAMICS"),
                 P::pct ("mband_upward", "Multiband Upward", "Upward", 0.0f, 100.0f, 50.0f).inGroup ("DYNAMICS"),
                 P::pct ("mband_downward", "Multiband Downward", "Downward", 0.0f, 100.0f, 50.0f).inGroup ("DYNAMICS"),
                 P::db ("mband_output", "Multiband Output", "Output", -24.0f, 12.0f, 0.0f).inGroup ("DYNAMICS"),
                 P::hz ("mband_xlow", "Multiband Low X", "Low / Mid", 40.0f, 1000.0f, 150.0f).inGroup ("CROSSOVER"),
                 P::hz ("mband_xhigh", "Multiband High X", "Mid / High", 1000.0f, 12000.0f, 2500.0f).inGroup ("CROSSOVER"),
                 P::db ("mband_low_down", "Multiband Low Down Thr", "Down Thr", -60.0f, 0.0f, -24.0f).inGroup ("LOW"),
                 P::db ("mband_low_up", "Multiband Low Up Thr", "Up Thr", -80.0f, -10.0f, -40.0f).inGroup ("LOW"),
                 P::db ("mband_low_gain", "Multiband Low Gain", "Gain", -12.0f, 12.0f, 0.0f).inGroup ("LOW"),
                 P::db ("mband_mid_down", "Multiband Mid Down Thr", "Down Thr", -60.0f, 0.0f, -24.0f).inGroup ("MID"),
                 P::db ("mband_mid_up", "Multiband Mid Up Thr", "Up Thr", -80.0f, -10.0f, -40.0f).inGroup ("MID"),
                 P::db ("mband_mid_gain", "Multiband Mid Gain", "Gain", -12.0f, 12.0f, 0.0f).inGroup ("MID"),
                 P::db ("mband_high_down", "Multiband High Down Thr", "Down Thr", -60.0f, 0.0f, -28.0f).inGroup ("HIGH"),
                 P::db ("mband_high_up", "Multiband High Up Thr", "Up Thr", -80.0f, -10.0f, -44.0f).inGroup ("HIGH"),
                 P::db ("mband_high_gain", "Multiband High Gain", "Gain", -12.0f, 12.0f, 0.0f).inGroup ("HIGH"),
             },
             [] { return std::make_unique<Multiband>(); }, MeterKind::GainReduction };
}

ModuleInfo makeMsEqInfo()
{
    return { "mseq", "M/S EQ", "MSEQ", "EQ master t\xc3\xa1" "ch Mid (gi\xe1\xbb\xaf" "a) v\xc3\xa0 Side (hai b\xc3\xaan): c\xe1\xba\xaft tr\xe1\xba\xa7m Side, m\xe1\xbb\x9f kh\xc3\xb4ng kh\xc3\xad", Category::Master, "mseq_on", true,
             {
                 P::hz ("mseq_mid_low_freq", "MSEQ Mid Low Freq", "Low Freq", 30.0f, 500.0f, 100.0f).inGroup ("MID"),
                 P::db ("mseq_mid_low_gain", "MSEQ Mid Low Gain", "Low", -12.0f, 12.0f, 0.0f).inGroup ("MID"),
                 P::hz ("mseq_mid_bell_freq", "MSEQ Mid Bell Freq", "Bell Freq", 200.0f, 8000.0f, 1000.0f).inGroup ("MID"),
                 P::db ("mseq_mid_bell_gain", "MSEQ Mid Bell Gain", "Bell", -12.0f, 12.0f, 0.0f).inGroup ("MID"),
                 P::hz ("mseq_mid_high_freq", "MSEQ Mid High Freq", "High Freq", 2000.0f, 20000.0f, 10000.0f).inGroup ("MID"),
                 P::db ("mseq_mid_high_gain", "MSEQ Mid High Gain", "High", -12.0f, 12.0f, 0.0f).inGroup ("MID"),
                 P::hz ("mseq_side_lowcut", "MSEQ Side Low Cut", "Low Cut", 20.0f, 500.0f, 20.0f).inGroup ("SIDE"),
                 P::hz ("mseq_side_bell_freq", "MSEQ Side Bell Freq", "Bell Freq", 200.0f, 8000.0f, 2000.0f).inGroup ("SIDE"),
                 P::db ("mseq_side_bell_gain", "MSEQ Side Bell Gain", "Bell", -12.0f, 12.0f, 0.0f).inGroup ("SIDE"),
                 P::hz ("mseq_side_high_freq", "MSEQ Side High Freq", "High Freq", 2000.0f, 20000.0f, 10000.0f).inGroup ("SIDE"),
                 P::db ("mseq_side_high_gain", "MSEQ Side High Gain", "High", -12.0f, 12.0f, 0.0f).inGroup ("SIDE"),
             },
             [] { return std::make_unique<MsEq>(); }, MeterKind::None };
}

ModuleInfo makeDitherInfo()
{
    return { "dither", "Dither", "Dither", "Dither TPDF khi xu\xe1\xba\xa5t file 16/24 bit. \xc4\x90\xe1\xba\xb7t cu\xe1\xbb\x91i chu\xe1\xbb\x97i master", Category::Utility, "dither_on", true,
             {
                 P::choice ("dither_bits", "Dither Bits", "Bits", "24|20|16|12|8", 2),
                 P::toggle ("dither_shaping", "Dither Noise Shaping", "Shaping", true),
             },
             [] { return std::make_unique<Dither>(); }, MeterKind::None };
}

ModuleInfo makeRefMatchInfo()
{
    return { "refmatch", "Reference Match", "RefMatch", "So m\xc3\xa0u ti\xe1\xba\xbfng v\xe1\xbb\x9bi b\xc3\xa0i tham chi\xe1\xba\xbfu v\xc3\xa0 t\xe1\xbb\xb1 EQ cho gi\xe1\xbb\x91ng (10 d\xe1\xba\xa3i qu\xc3\xa3ng t\xc3\xa1m)", Category::Master, "refmatch_on", true,
             {
                 P::pct ("refmatch_amount", "RefMatch Amount", "Amount", 0.0f, 100.0f, 50.0f),
                 P::pct ("refmatch_speed", "RefMatch Speed", "Speed", 0.0f, 100.0f, 50.0f),
             },
             [] { return std::make_unique<ReferenceMatch>(); }, MeterKind::None };
}

// ---- Master Clipper (soft/hard clip before limiter, 4x polyphase IIR oversampled, zero latency) ----

namespace
{
class Clipper final : public ModuleDsp
{
public:
    enum { drive, ceiling, softness, mix };

    void prepare (double sr, int, int) override
    {
        driveS.setTime (sr, 20.0);
        ceilS.setTime (sr, 20.0);
        mixS.setTime (sr, 20.0);
        reset();
    }
    void reset() noexcept override
    {
        for (auto& o : os)
            o.reset();
        for (auto& a : adaa)
            a.reset();
        driveS.snap (-1.0f);
    }
    int getLatencySamples() const noexcept override { return 0; }

    static double clipF (double x, double soft) noexcept
    {
        // Unit-ceiling normalized soft/hard clipper (ceiling c = 1.0); scaled by osCeil outside.
        const double ax = std::abs (x);
        const double k = 1.0 - 0.5 * soft;
        if (ax <= k)
            return x;
        const double sign = x >= 0.0 ? 1.0 : -1.0;
        if (soft < 0.01)
            return sign * std::min (ax, 1.0);
        const double s = std::max (1.0e-5, 1.0 - k);
        return sign * (k + s * std::tanh ((ax - k) / s));
    }

    static double clipAF1 (double x, double soft) noexcept
    {
        const double ax = std::abs (x);
        const double k = 1.0 - 0.5 * soft;
        if (ax <= k)
            return 0.5 * x * x;
        const double d = ax - k;
        if (soft < 0.01)
            return 0.5 * k * k + d;
        const double s = std::max (1.0e-5, 1.0 - k);
        return 0.5 * k * k + k * d + s * s * adaa_math::logCosh (d / s);
    }

    static double clipAF2 (double x, double soft) noexcept
    {
        const double ax = std::abs (x);
        const double k = 1.0 - 0.5 * soft;
        if (ax <= k)
            return (1.0 / 6.0) * x * x * x;
        const double sign = x >= 0.0 ? 1.0 : -1.0;
        const double d = ax - k;
        if (soft < 0.01)
            return sign * ((1.0 / 6.0) * k * k * k + 0.5 * k * k * d + 0.5 * d * d);
        const double s = std::max (1.0e-5, 1.0 - k);
        return sign * ((1.0 / 6.0) * k * k * k + 0.5 * k * k * d + 0.5 * k * d * d
                       + s * s * s * adaa_math::tanhF2 (d / s));
    }

    struct ClipAdaa2
    {
        double x1 = 0.0, x2 = 0.0, f2_1 = 0.0, d1Prev = 0.0;
        double lastSoft = -1.0;

        void reset() noexcept { x1 = x2 = f2_1 = d1Prev = 0.0; lastSoft = -1.0; }

        double process (double x, double soft) noexcept
        {
            if (std::abs (soft - lastSoft) > 1.0e-4)
            {
                lastSoft = soft;
                f2_1 = clipAF2 (x1, soft);
                const double dxp = x1 - x2;
                d1Prev = std::abs (dxp) > 1.0e-5 ? (f2_1 - clipAF2 (x2, soft)) / dxp
                                                 : clipAF1 (0.5 * (x1 + x2), soft);
            }
            static constexpr double kEps = 1.0e-5;
            const double f2 = clipAF2 (x, soft);
            const double dx1 = x - x1;
            const double d1 = std::abs (dx1) > kEps ? (f2 - f2_1) / dx1
                                                    : clipAF1 (0.5 * (x + x1), soft);
            const double dx2 = x - x2;
            double y = 0.0;
            if (std::abs (dx2) > kEps)
            {
                y = 2.0 * (d1 - d1Prev) / dx2;
            }
            else
            {
                const double xBar = 0.5 * (x + x2);
                const double dxb = xBar - x1;
                if (std::abs (dxb) > kEps)
                    y = 2.0 * (clipAF1 (xBar, soft) - (clipAF2 (xBar, soft) - f2_1) / dxb) / dxb;
                else
                    y = clipF (0.5 * (xBar + x1), soft);
            }
            x2 = x1;
            x1 = x;
            f2_1 = f2;
            d1Prev = d1;
            return y;
        }
    };

    void process (const float* v, const ProcessContext&, float* const* ch, int nch, int n) noexcept override
    {
        if (driveS.cur < 0.0f)
        {
            driveS.snap (dbToGain (v[drive]));
            ceilS.snap (dbToGain (v[ceiling]));
            mixS.snap (v[mix] / 100.0f);
        }
        driveS.set (dbToGain (v[drive]));
        ceilS.set (dbToGain (v[ceiling]));
        mixS.set (v[mix] / 100.0f);

        const double soft = (double) clampf (v[softness] / 100.0f, 0.0f, 1.0f);
        const int nc = std::min (nch, 2);
        float maxClipDb = 0.0f;

        for (int i = 0; i < n; ++i)
        {
            const float drv = driveS.next();
            const float ceil = ceilS.next();
            const float m = mixS.next();
            // Slight Gibbs-ringing ceiling margin for sharp hard-clip downsampling (zero post-aliasing).
            const double osCeil = std::max (1.0e-5, (double) ceil * (1.0 - 0.07 * (1.0 - soft)));
            const double normDrive = (double) drv / osCeil;

            for (int c = 0; c < nc; ++c)
            {
                const float x = ch[c][i];
                const float wet = (float) (os[(size_t) c].processSample ((double) x, [&] (double s) noexcept {
                    return adaa[(size_t) c].process (s * normDrive, soft);
                }) * osCeil);
                ch[c][i] = x + (wet - x) * m;

                const float peak = std::abs (x * drv);
                if (peak > ceil)
                    maxClipDb = std::max (maxClipDb, gainToDb (peak / std::max (ceil, 1.0e-5f)));
            }
        }
        pushMeterMax (maxClipDb);
    }

private:
    std::array<Oversampler4x, 2> os;
    std::array<ClipAdaa2, 2> adaa;
    Smooth driveS, ceilS, mixS;
};
} // namespace

ModuleInfo makeClipperInfo()
{
    return { "clipper", "Clipper", "Clipper", "C\xe1\xba\xaft \xc4\x91\xe1\xbb\x89nh m\xe1\xbb\x81m/c\xe1\xbb\xa9ng tr\xc6\xb0\xe1\xbb\x9b" "c Limiter \xc4\x91\xe1\xbb\x83 \xc4\x91\xe1\xba\xa9y \xc4\x91\xe1\xbb\x99 to s\xe1\xba\xa1" "ch h\xc6\xa1n (4x OS)",
             Category::Master, "clipper_on", true,
             {
                 P::db ("clip_drive", "Clipper Drive", "Drive", 0.0f, 18.0f, 0.0f),
                 P::db ("clip_ceiling", "Clipper Ceiling", "Ceiling", -12.0f, 0.0f, -0.5f),
                 P::pct ("clip_soft", "Clipper Softness", "Soft", 0.0f, 100.0f, 35.0f),
                 P::pct ("clip_mix", "Clipper Mix", "Mix", 0.0f, 100.0f, 100.0f),
             },
             [] { return std::make_unique<Clipper>(); }, MeterKind::GainReduction };
}
} // namespace ttmix::dsp
