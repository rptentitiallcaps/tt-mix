// Saturation, Telephone / lo-fi, Amp Sim.

#include "DspUtil.h"
#include "Modules.h"
#include "Oversampler.h"

namespace ttmix::dsp
{
namespace
{
// Precomputed 1024-entry Cubic Hermite LUT for tanh / logCosh (F1) / tanhF2 (F2) on [0, 6].
// Because F1' = tanh and F2' = F1 are known analytically, Cubic Hermite error is O(h^4) < 1e-11
// (<-220 dB) with ZERO runtime std::log / std::exp / 28-term dilog loops on the 4x OS hot path!
struct TanhAdaaLut
{
    static constexpr int kN = 1024;
    static constexpr double kMaxX = 6.0;
    static constexpr double kH = kMaxX / (double) kN;
    static constexpr double kInvH = (double) kN / kMaxX;
    static constexpr double kLn2 = 0.693147180559945309417;
    static constexpr double kPi2Over24 = 0.411233516712056609118;

    double f0[kN + 1] {}; // tanh(x)
    double f1[kN + 1] {}; // log(cosh(x))
    double f2[kN + 1] {}; // int_0^x log(cosh(t)) dt

    static double exactDilogNeg (double z) noexcept
    {
        if (z >= 0.0) return 0.0;
        const double omz = 1.0 - z;
        const double w = -z / omz;
        double sum = 0.0, p = w;
        for (int k = 1; k <= 28; ++k) { sum += p / (double) (k * k); p *= w; }
        const double lnOmz = std::log (omz);
        return -sum - 0.5 * lnOmz * lnOmz;
    }

    TanhAdaaLut() noexcept
    {
        for (int i = 0; i <= kN; ++i)
        {
            const double x = (double) i * kH;
            f0[i] = std::tanh (x);
            f1[i] = x < 0.05
                        ? x * x * (0.5 + x * x * (-1.0 / 12.0 + x * x * (1.0 / 45.0)))
                        : (x + std::log1p (std::exp (-2.0 * x)) - kLn2);
            f2[i] = x < 0.05
                        ? x * x * x * (1.0 / 6.0 + x * x * (-1.0 / 60.0 + x * x * (1.0 / 315.0)))
                        : (0.5 * x * x - x * kLn2 + 0.5 * exactDilogNeg (-std::exp (-2.0 * x)) + kPi2Over24);
        }
    }

    static const TanhAdaaLut& get() noexcept
    {
        static const TanhAdaaLut lut;
        return lut;
    }
};

inline double logCosh (double x) noexcept
{
    if (! std::isfinite (x))
        return 0.0;
    const double a = std::abs (x);
    if (! (a < TanhAdaaLut::kMaxX))
        return a - TanhAdaaLut::kLn2;
    const auto& l = TanhAdaaLut::get();
    const double u = a * TanhAdaaLut::kInvH;
    const int i = std::clamp ((int) u, 0, TanhAdaaLut::kN - 1);
    const double t = u - (double) i;
    const double t2 = t * t, t3 = t2 * t;
    const double h00 = 2.0 * t3 - 3.0 * t2 + 1.0;
    const double h10 = t3 - 2.0 * t2 + t;
    const double h01 = -2.0 * t3 + 3.0 * t2;
    const double h11 = t3 - t2;
    return h00 * l.f1[i] + h10 * TanhAdaaLut::kH * l.f0[i]
         + h01 * l.f1[i + 1] + h11 * TanhAdaaLut::kH * l.f0[i + 1];
}

// Second antiderivative of tanh(x): F2(x) = int_0^x ln(cosh(t)) dt.
inline double tanhF2 (double x) noexcept
{
    if (! std::isfinite (x))
        return 0.0;
    const double a = std::abs (x);
    const double sgn = x >= 0.0 ? 1.0 : -1.0;
    if (! (a < TanhAdaaLut::kMaxX))
        return sgn * (0.5 * a * a - a * TanhAdaaLut::kLn2 + TanhAdaaLut::kPi2Over24);
    const auto& l = TanhAdaaLut::get();
    const double u = a * TanhAdaaLut::kInvH;
    const int i = std::clamp ((int) u, 0, TanhAdaaLut::kN - 1);
    const double t = u - (double) i;
    const double t2 = t * t, t3 = t2 * t;
    const double h00 = 2.0 * t3 - 3.0 * t2 + 1.0;
    const double h10 = t3 - 2.0 * t2 + t;
    const double h01 = -2.0 * t3 + 3.0 * t2;
    const double h11 = t3 - t2;
    return sgn * (h00 * l.f2[i] + h10 * TanhAdaaLut::kH * l.f1[i]
                + h01 * l.f2[i + 1] + h11 * TanhAdaaLut::kH * l.f1[i + 1]);
}

static constexpr double kTanh025 = 0.24491866240370913;

// Waveshapers with 1st and 2nd antiderivatives for second-order anti-aliasing (ADAA2).
enum class Shape { Tape, Tube, Hard, Fuzz };

double shapeF (Shape s, double x) noexcept
{
    switch (s)
    {
        case Shape::Tape: return std::tanh (x);
        case Shape::Tube: return std::tanh (x + 0.25) - kTanh025;
        case Shape::Hard: return std::clamp (x, -1.0, 1.0);
        case Shape::Fuzz:
        default:
        {
            const double y = x + 0.15;
            const double f = (y >= 0.0 ? 1.0 : -1.0) * (1.0 - std::exp (-std::abs (y)));
            return f - (1.0 - std::exp (-0.15));
        }
    }
}

double shapeAF1 (Shape s, double x) noexcept
{
    switch (s)
    {
        case Shape::Tape: return logCosh (x);
        case Shape::Tube: return logCosh (x + 0.25) - x * kTanh025;
        case Shape::Hard: return std::abs (x) <= 1.0 ? 0.5 * x * x : std::abs (x) - 0.5;
        case Shape::Fuzz:
        default:
        {
            const double y = x + 0.15;
            return std::abs (y) + std::exp (-std::abs (y)) - 1.0 - x * (1.0 - std::exp (-0.15));
        }
    }
}

double shapeAF2 (Shape s, double x) noexcept
{
    switch (s)
    {
        case Shape::Tape: return tanhF2 (x);
        case Shape::Tube: return tanhF2 (x + 0.25) - 0.5 * x * x * kTanh025;
        case Shape::Hard:
        {
            const double a = std::abs (x);
            if (a <= 1.0)
                return (1.0 / 6.0) * x * x * x;
            const double sgn = x >= 0.0 ? 1.0 : -1.0;
            return sgn * (0.5 * a * a - 0.5 * a + (1.0 / 6.0));
        }
        case Shape::Fuzz:
        default:
        {
            const double y = x + 0.15;
            const double ay = std::abs (y);
            const double sgn = y >= 0.0 ? 1.0 : -1.0;
            const double c0 = 1.0 - std::exp (-0.15);
            return sgn * (0.5 * ay * ay - std::exp (-ay) - ay + 1.0) - 0.5 * c0 * x * x;
        }
    }
}

// Second-order Antiderivative Anti-Aliasing (Parker, Zavalishin & Le Bivic, DAFx-16).
// Singularity guards at |dx| <= 1e-5 guarantee exact L'Hopital limits with zero NaN/Inf.
struct Adaa2
{
    double x1 = 0.0, x2 = 0.0;
    double f2_1 = 0.0;
    double d1Prev = 0.0;

    void reset (Shape s) noexcept
    {
        x1 = x2 = 0.0;
        f2_1 = shapeAF2 (s, 0.0);
        d1Prev = shapeAF1 (s, 0.0);
    }

    double process (Shape s, double x) noexcept
    {
        static constexpr double kEps = 1.0e-5;
        const double f2 = shapeAF2 (s, x);
        const double dx1 = x - x1;
        const double d1 = std::abs (dx1) > kEps ? (f2 - f2_1) / dx1
                                                : shapeAF1 (s, 0.5 * (x + x1));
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
                y = 2.0 * (shapeAF1 (s, xBar) - (shapeAF2 (s, xBar) - f2_1) / dxb) / dxb;
            else
                y = shapeF (s, 0.5 * (xBar + x1));
        }
        x2 = x1;
        x1 = x;
        f2_1 = f2;
        d1Prev = d1;
        return y;
    }
};

// ---- Saturation ---------------------------------------------------------------------

class Saturation final : public ModuleDsp
{
public:
    enum { drive, type, tone, mix, output, band, multiband, lowDrive, highDrive, msMode, dynamics };

    void prepare (double sr, int, int) override
    {
        sampleRate = sr;
        driveS.setTime (sr, 30.0);
        lowDriveS.setTime (sr, 30.0);
        highDriveS.setTime (sr, 30.0);
        mixS.setTime (sr, 20.0);
        outS.setTime (sr, 20.0);
        for (auto& d : dc) d.prepare (sr);
        for (auto& d : dc2) d.prepare (sr);
        for (auto& c : hfComp) c.set (BiquadCoeffs::highShelfMatched (sr, 9500.0, 0.707, 1.8));
        for (auto& f : bandSplit) f.set (BiquadCoeffs::highPass (sr, 300.0, 0.707));
        const auto lp1 = BiquadCoeffs::lowPass (sr, 250.0, 0.7071), hp1 = BiquadCoeffs::highPass (sr, 250.0, 0.7071);
        const auto lp2 = BiquadCoeffs::lowPass (sr, 3500.0, 0.7071), hp2 = BiquadCoeffs::highPass (sr, 3500.0, 0.7071);
        for (auto& mb : mbF)
        {
            mb[0].set (lp1); mb[1].set (hp1);
            mb[2].set (lp2); mb[3].set (hp2);
        }
        for (auto& e : dynEnv) e.setTimes (sr, 6.0, 90.0);
        reset();
    }
    void reset() noexcept override
    {
        for (auto& o : os) o.reset();
        for (auto& a : adaa) a.reset (shape);
        for (auto& a : adaa2) a.reset (Shape::Tape);
        for (auto& a : adaaLow) a.reset (shape);
        for (auto& a : adaaHigh) a.reset (shape);
        for (auto& d : dc) d.reset();
        for (auto& d : dc2) d.reset();
        for (auto& f : low) f.reset();
        for (auto& f : high) f.reset();
        for (auto& c : hfComp) c.reset();
        for (auto& f : bandSplit) f.reset();
        for (auto& mb : mbF) for (auto& f : mb) f.reset();
        for (auto& e : dynEnv) e.env = 0.0f;
        driveS.snap (-1.0f);
        lastTone = -1000.0f;
        lastBand = -1;
    }
    void process (const float* v, const ProcessContext&, float* const* ch, int nch, int n) noexcept override
    {
        sanitizeBuffer (ch, nch, n);
        const int typeIdx = choiceIndex (v[type], 7); // 0 Tape, 1 Tube, 2 Hard, 3 Fuzz, 4 2-Tube, 5 Transformer, 6 Subtle Tape
        const bool dualTube = (typeIdx == 4);
        const bool isTransformer = (typeIdx == 5);
        const bool isSubtleTape = (typeIdx == 6);
        const auto newShape = (dualTube || isTransformer) ? Shape::Tube
                            : (isSubtleTape ? Shape::Tape : (Shape) std::min (typeIdx, 3));
        if (newShape != shape)
        {
            shape = newShape;
            for (auto& a : adaa) a.reset (shape);
            for (auto& a : adaaLow) a.reset (shape);
            for (auto& a : adaaHigh) a.reset (shape);
        }
        const int bandMode = choiceIndex (v[band], 3);
        const bool mb3 = isOn (v[multiband]);
        const int ms = choiceIndex (v[msMode], 3); // 0 Stereo, 1 Mid, 2 Side
        const float dynAmt = clampf (v[dynamics] / 100.0f, -1.0f, 1.0f);

        if (bandMode != lastBand)
        {
            lastBand = bandMode;
            const double cutHz = bandMode == 2 ? 2500.0 : 300.0;
            for (auto& f : bandSplit)
            {
                f.set (BiquadCoeffs::highPass (sampleRate, cutHz, 0.707));
                f.reset();
            }
        }
        if (driveS.cur < 0.0f)
        {
            driveS.snap (dbToGain (v[drive]));
            lowDriveS.snap (dbToGain (v[lowDrive]));
            highDriveS.snap (dbToGain (v[highDrive]));
            mixS.snap (v[mix] / 100.0f);
            outS.snap (dbToGain (v[output]));
        }
        driveS.set (dbToGain (v[drive]));
        lowDriveS.set (dbToGain (v[lowDrive]));
        highDriveS.set (dbToGain (v[highDrive]));
        mixS.set (v[mix] / 100.0f);
        outS.set (dbToGain (v[output]));

        if (std::abs (v[tone] - lastTone) > 0.05f)
        {
            lastTone = v[tone];
            const double tilt = lastTone / 100.0 * 6.0;
            for (auto& f : low) f.set (BiquadCoeffs::lowShelf (sampleRate, 300.0, 0.707, -tilt));
            for (auto& f : high) f.set (BiquadCoeffs::highShelfMatched (sampleRate, 3000.0, 0.707, tilt));
        }

        const bool needsDc = shape == Shape::Tube || shape == Shape::Fuzz || dualTube || isTransformer;
        const float pre = shape == Shape::Fuzz ? 2.0f : (isSubtleTape ? 0.55f : (isTransformer ? 0.85f : 1.0f));
        const int nc = std::min (nch, 2);
        const bool doMs = (ms != 0 && nc == 2);

        if (doMs)
        {
            for (int i = 0; i < n; ++i)
            {
                const float l = ch[0][i], r = ch[1][i];
                ch[0][i] = 0.5f * (l + r);
                ch[1][i] = 0.5f * (l - r);
            }
        }
        const int cStart = (doMs && ms == 2) ? 1 : 0;
        const int cEnd = (doMs && ms == 1) ? 1 : nc;

        for (int i = 0; i < n; ++i)
        {
            const float gMid = driveS.next();
            const float gLow = lowDriveS.next();
            const float gHigh = highDriveS.next();
            const float m = mixS.next();
            const float o = outS.next();

            for (int c = cStart; c < cEnd; ++c)
            {
                const float x = ch[c][i];
                float y = 0.0f;

                if (mb3)
                {
                    // Saturn 2 style 3-band independent Drive + Dynamics saturation.
                    const float bLow = mbF[(size_t) c][0].process (x);
                    const float rest = mbF[(size_t) c][1].process (x);
                    const float bMid = mbF[(size_t) c][2].process (rest);
                    const float bHigh = mbF[(size_t) c][3].process (rest);

                    const double gpL = (double) (gLow * pre), compL = 1.0 / std::pow (gpL, 0.7);
                    const double gpM = (double) (gMid * pre), compM = 1.0 / std::pow (gpM, 0.7);
                    const double gpH = (double) (gHigh * pre), compH = 1.0 / std::pow (gpH, 0.7);

                    const float yL = (float) (adaaLow[(size_t) c].process (shape, (double) bLow * gpL) * compL);
                    const float yM = (float) os[(size_t) c].processSample ((double) bMid, [&] (double s) noexcept {
                        double out = adaa[(size_t) c].process (shape, s * gpM) * compM;
                        if (dualTube) out = adaa2[(size_t) c].process (Shape::Tape, out * 1.45) / 1.35;
                        return out;
                    });
                    const float yH = (float) (adaaHigh[(size_t) c].process (shape, (double) bHigh * gpH) * compH);
                    y = yL + yM + yH;
                }
                else
                {
                    const float comp = 1.0f / std::pow (gMid * pre, 0.7f);
                    const float targetIn = bandMode > 0 ? bandSplit[(size_t) c].process (x) : x;
                    const float dryLow = x - targetIn;
                    const double gp = (double) (gMid * pre);
                    const double compD = (double) comp;
                    float satOut = (float) os[(size_t) c].processSample ((double) targetIn, [&] (double s) noexcept {
                        double out = adaa[(size_t) c].process (shape, s * gp) * compD;
                        if (dualTube) out = adaa2[(size_t) c].process (Shape::Tape, out * 1.45) / 1.35;
                        else if (isTransformer) out = out + 0.08 * std::tanh (out * 2.2);
                        return out;
                    });
                    y = dryLow + satOut;
                }

                // Saturn 2 Dynamics knob (-100% expand/gate .. +100% compress/glue).
                if (std::abs (dynAmt) > 0.01f)
                {
                    const float e = dynEnv[(size_t) c].process (y);
                    const float eDb = gainToDb (e);
                    if (dynAmt > 0.0f)
                    {
                        const float gr = clampf ((eDb + 24.0f) * 0.35f * dynAmt, 0.0f, 12.0f);
                        y *= dbToGain (-gr + gr * 0.55f);
                    }
                    else
                    {
                        const float att = clampf ((-24.0f - eDb) * 0.45f * (-dynAmt), 0.0f, 18.0f);
                        y *= dbToGain (-att);
                    }
                }

                if (needsDc) y = dc[(size_t) c].process (y);
                y = hfComp[(size_t) c].process (y);
                y = high[(size_t) c].process (low[(size_t) c].process (y));
                ch[c][i] = (x + (y - x) * m) * o;
            }
        }

        if (doMs)
        {
            for (int i = 0; i < n; ++i)
            {
                const float mVal = ch[0][i], sVal = ch[1][i];
                ch[0][i] = mVal + sVal;
                ch[1][i] = mVal - sVal;
            }
        }
    }

private:
    double sampleRate = 44100.0;
    Shape shape = Shape::Tape;
    std::array<Oversampler4x, 2> os;
    std::array<Adaa2, 2> adaa, adaa2, adaaLow, adaaHigh;
    std::array<DcBlocker, 2> dc, dc2;
    std::array<Biquad, 2> low, high, hfComp, bandSplit;
    std::array<std::array<Biquad, 4>, 2> mbF;
    std::array<EnvFollower, 2> dynEnv;
    Smooth driveS, lowDriveS, highDriveS, mixS, outS;
    float lastTone = -1000.0f;
    int lastBand = -1;
};

// ---- Telephone / lo-fi --------------------------------------------------------------

class Telephone final : public ModuleDsp
{
public:
    enum { lowCut, highCut, drive, bits, downsample, mix };

    void prepare (double sr, int, int) override
    {
        sampleRate = sr;
        mixS.setTime (sr, 20.0);
        driveS.setTime (sr, 20.0);
        reset();
    }
    void reset() noexcept override
    {
        for (auto& c : chans)
        {
            for (auto& f : c.filters)
                f.reset();
            c.held = 0.0f;
            c.counter = 0.0f;
        }
        lastLow = lastHigh = -1.0f;
        mixS.snap (-1.0f);
    }
    void process (const float* v, const ProcessContext&, float* const* ch, int nch, int n) noexcept override
    {
        if (std::abs (lastLow - v[lowCut]) > 0.5f || std::abs (lastHigh - v[highCut]) > 0.5f)
        {
            lastLow = v[lowCut];
            lastHigh = std::max (v[highCut], lastLow * 1.2f);
            const auto hp = BiquadCoeffs::highPass (sampleRate, lastLow, 0.707);
            const auto lp = BiquadCoeffs::lowPass (sampleRate, lastHigh, 0.707);
            for (auto& c : chans)
            {
                c.filters[0].set (hp);
                c.filters[1].set (hp);
                c.filters[2].set (lp);
                c.filters[3].set (lp);
            }
        }
        if (mixS.cur < 0.0f)
        {
            mixS.snap (v[mix] / 100.0f);
            driveS.snap (dbToGain (v[drive]));
        }
        mixS.set (v[mix] / 100.0f);
        driveS.set (dbToGain (v[drive]));

        const float step = 2.0f / std::pow (2.0f, clampf (v[bits], 2.0f, 24.0f));
        const float hold = std::max (1.0f, v[downsample]);
        const int nc = std::min (nch, 2);

        for (int i = 0; i < n; ++i)
        {
            const float m = mixS.next();
            const float g = driveS.next();
            const float norm = 1.0f / std::tanh (g);
            for (int c = 0; c < nc; ++c)
            {
                auto& s = chans[(size_t) c];
                const float x = ch[c][i];
                float y = x;
                for (auto& f : s.filters)
                    y = f.process (y);
                y = std::tanh (y * g) * std::min (norm, 1.0f / std::sqrt (g));
                s.counter += 1.0f;
                if (s.counter >= hold)
                {
                    s.counter -= hold;
                    s.held = std::round (y / step) * step;
                }
                ch[c][i] = x + (s.held - x) * m;
            }
        }
    }

private:
    struct Chan
    {
        std::array<Biquad, 4> filters;
        float held = 0.0f, counter = 0.0f;
    };

    double sampleRate = 44100.0;
    std::array<Chan, 2> chans;
    float lastLow = -1.0f, lastHigh = -1.0f;
    Smooth mixS, driveS;
};

// ---- Amp sim ------------------------------------------------------------------------

class AmpSim final : public ModuleDsp
{
public:
    enum { gain, bass, mid, treble, presence, character, cabinet, output, mix };

    void prepare (double sr, int, int) override
    {
        sampleRate = sr;
        for (auto& c : chans)
            c.dc.prepare (sr);
        driveS.setTime (sr, 30.0);
        outS.setTime (sr, 20.0);
        mixS.setTime (sr, 20.0);
        reset();
    }
    void reset() noexcept override
    {
        for (auto& c : chans)
        {
            c.os1.reset();
            c.os2.reset();
            c.a1.reset (Shape::Tape);
            c.a2.reset (Shape::Tube);
            c.dc.reset();
            for (auto& f : c.f)
                f.reset();
        }
        lastKey = -1.0f;
        driveS.snap (-1.0f);
    }
    void process (const float* v, const ProcessContext&, float* const* ch, int nch, int n) noexcept override
    {
        const int chr = choiceIndex (v[character], 4);
        const int cab = choiceIndex (v[cabinet], 3);
        const float key = v[bass] * 1.0f + v[mid] * 13.0f + v[treble] * 171.0f + v[presence] * 2223.0f
                          + (float) chr * 30000.0f + (float) cab * 120000.0f;
        if (! (std::abs (key - lastKey) < 0.001f))
        {
            lastKey = key;
            updateFilters (v, chr, cab);
        }

        static constexpr float maxDrive[] = { 18.0f, 32.0f, 42.0f, 48.0f };
        const float driveDb = v[gain] / 100.0f * maxDrive[chr];
        if (driveS.cur < 0.0f)
        {
            driveS.snap (driveDb);
            outS.snap (dbToGain (v[output]));
            mixS.snap (v[mix] / 100.0f);
        }
        driveS.set (driveDb);
        outS.set (dbToGain (v[output]));
        mixS.set (v[mix] / 100.0f);

        const int nc = std::min (nch, 2);
        for (int i = 0; i < n; ++i)
        {
            const float d = driveS.next();
            const float g1 = dbToGain (d * 0.6f), g2 = dbToGain (d * 0.4f);
            const float level = dbToGain (-d * 0.3f) * 0.8f * outS.next();
            const float m = mixS.next();
            for (int c = 0; c < nc; ++c)
            {
                auto& s = chans[(size_t) c];
                const float x = ch[c][i];
                float y = s.f[0].process (x);                 // tight pre high-pass
                y = (float) s.os1.processSample ((double) y, [&] (double v4) noexcept {
                    return s.a1.process (Shape::Tape, v4 * (double) g1);
                });
                y = s.f[1].process (y);                       // inter-stage low-pass
                y = s.f[2].process (y);                       // mid push
                y = (float) s.os2.processSample ((double) y, [&] (double v4) noexcept {
                    return s.a2.process (Shape::Tube, v4 * (double) g2);
                });
                y = s.dc.process (y);
                for (int k = 3; k < numFilters; ++k)          // tone stack + cabinet
                    y = s.f[(size_t) k].process (y);
                ch[c][i] = x + (y * level - x) * m;
            }
        }
    }

private:
    static constexpr int numFilters = 12;

    void updateFilters (const float* v, int chr, int cab) noexcept
    {
        const double sr = sampleRate;
        static constexpr double tight[] = { 70.0, 90.0, 110.0, 140.0 };
        std::array<BiquadCoeffs, numFilters> c {};
        c[0] = BiquadCoeffs::highPass (sr, tight[chr], 0.707);
        c[1] = BiquadCoeffs::lowPass (sr, chr == 0 ? 9000.0 : 7000.0, 0.707);
        c[2] = BiquadCoeffs::peak (sr, 800.0, 0.8, chr == 2 ? 4.0 : chr == 3 ? -2.0 : 1.0);
        c[3] = BiquadCoeffs::lowShelf (sr, 120.0, 0.707, (v[bass] - 5.0f) * 2.4);
        c[4] = BiquadCoeffs::peak (sr, 650.0, 0.7, (v[mid] - 5.0f) * 2.4 + (chr == 3 ? -4.0 : 0.0));
        c[5] = BiquadCoeffs::highShelf (sr, 2800.0, 0.707, (v[treble] - 5.0f) * 2.4);
        c[6] = BiquadCoeffs::highShelf (sr, 5500.0, 0.707, (v[presence] - 5.0f) * 2.0);
        if (cab == 0)
        {
            for (int k = 7; k < numFilters; ++k)
                c[(size_t) k] = {};
        }
        else if (cab == 1) // open-back combo 1x12
        {
            c[7] = BiquadCoeffs::highPass (sr, 90.0, 0.707);
            c[8] = BiquadCoeffs::peak (sr, 2000.0, 1.0, 2.5);
            c[9] = BiquadCoeffs::peak (sr, 400.0, 1.2, -2.0);
            c[10] = BiquadCoeffs::lowPass (sr, 5000.0, 0.8);
            c[11] = BiquadCoeffs::lowPass (sr, 6500.0, 0.707);
        }
        else // closed-back 4x12
        {
            c[7] = BiquadCoeffs::highPass (sr, 70.0, 0.707);
            c[8] = BiquadCoeffs::peak (sr, 120.0, 1.0, 3.0);
            c[9] = BiquadCoeffs::peak (sr, 2500.0, 1.5, 2.0);
            c[10] = BiquadCoeffs::lowPass (sr, 4200.0, 0.8);
            c[11] = BiquadCoeffs::lowPass (sr, 5200.0, 0.707);
        }
        for (auto& ch : chans)
            for (int k = 0; k < numFilters; ++k)
                ch.f[(size_t) k].set (c[(size_t) k]);
    }

    struct Chan
    {
        Oversampler4x os1, os2;
        Adaa2 a1, a2;
        DcBlocker dc;
        std::array<Biquad, numFilters> f;
    };

    double sampleRate = 44100.0;
    std::array<Chan, 2> chans;
    Smooth driveS, outS, mixS;
    float lastKey = -1.0f;
};
} // namespace

ModuleInfo makeSaturationInfo()
{
    return { "sat", "Saturation", "Saturation", "B\xc3\xa3o h\xc3\xb2" "a 7 m\xe1\xba\xa1" "ch ADAA2 + 3-Band + M/S + Dynamics", Category::Tone, "sat_on", true,
             {
                 P::db ("sat_drive", "Sat Drive", "Drive", 0.0f, 36.0f, 6.0f),
                 P::choice ("sat_type", "Sat Type", "Type", "Tape|Tube|Hard|Fuzz|2-Tube|Transformer|Subtle Tape", 0),
                 P::pct ("sat_tone", "Sat Tone", "Tone", -100.0f, 100.0f, 0.0f),
                 P::pct ("sat_mix", "Sat Mix", "Mix", 0.0f, 100.0f, 100.0f),
                 P::db ("sat_output", "Sat Output", "Output", -24.0f, 12.0f, 0.0f),
                 P::choice ("sat_band", "Sat Band", "D\xe1\xba\xa3i", "Full|Mid+|High", 0),
                 P::toggle ("sat_multiband", "Sat 3-Band Mode", "3 B\xc4\x83ng", false),
                 P::db ("sat_low_drive", "Sat Low Drive", "Drive Tr\xe1\xba\xa7m", 0.0f, 36.0f, 4.0f),
                 P::db ("sat_high_drive", "Sat High Drive", "Drive Cao", 0.0f, 36.0f, 4.0f),
                 P::choice ("sat_ms_mode", "Sat M/S Mode", "K\xc3\xaanh", "Stereo|Mid|Side", 0),
                 P::pct ("sat_dynamics", "Sat Dynamics", "Dynamics", -100.0f, 100.0f, 0.0f),
             },
             [] { return std::make_unique<Saturation>(); }, MeterKind::None };
}

ModuleInfo makeTelephoneInfo()
{
    return { "tele", "Telephone", "Telephone", "Ti\xe1\xba\xbfng \xc4\x91i\xe1\xbb\x87n tho\xe1\xba\xa1i / radio / lo-fi: c\xe1\xba\xaft d\xe1\xba\xa3i, l\xc3\xa0m m\xc3\xa9o, gi\xe1\xba\xa3m bit", Category::Creative, "tele_on", true,
             {
                 P::hz ("tele_lowcut", "Tele Low Cut", "Low Cut", 100.0f, 2000.0f, 400.0f),
                 P::hz ("tele_highcut", "Tele High Cut", "High Cut", 1000.0f, 12000.0f, 3200.0f),
                 P::db ("tele_drive", "Tele Drive", "Drive", 0.0f, 30.0f, 8.0f),
                 P::make ("tele_bits", "Tele Bits", "Bits", 4.0f, 16.0f, 12.0f, Unit::None).steps (0.1f),
                 P::make ("tele_downsample", "Tele Downsample", "Downsample", 1.0f, 20.0f, 1.0f, Unit::None).steps (0.1f).skew (4.0f),
                 P::pct ("tele_mix", "Tele Mix", "Mix", 0.0f, 100.0f, 100.0f),
             },
             [] { return std::make_unique<Telephone>(); }, MeterKind::None };
}

ModuleInfo makeAmpInfo()
{
    return { "amp", "Amp Sim", "Amp", "Gi\xe1\xba\xa3 l\xe1\xba\xadp ampli guitar/bass: 4 ki\xe1\xbb\x83u ti\xe1\xba\xbfng, tone stack, loa (rock, metal)", Category::Tone, "amp_on", true,
             {
                 P::pct ("amp_gain", "Amp Gain", "Gain", 0.0f, 100.0f, 50.0f),
                 P::make ("amp_bass", "Amp Bass", "Bass", 0.0f, 10.0f, 5.0f, Unit::None).steps (0.1f),
                 P::make ("amp_mid", "Amp Mid", "Mid", 0.0f, 10.0f, 5.0f, Unit::None).steps (0.1f),
                 P::make ("amp_treble", "Amp Treble", "Treble", 0.0f, 10.0f, 5.0f, Unit::None).steps (0.1f),
                 P::make ("amp_presence", "Amp Presence", "Presence", 0.0f, 10.0f, 5.0f, Unit::None).steps (0.1f),
                 P::choice ("amp_character", "Amp Character", "Character", "Clean|Crunch|Lead|Metal", 1),
                 P::choice ("amp_cabinet", "Amp Cabinet", "Cabinet", "Off|Combo 1x12|Stack 4x12", 2),
                 P::db ("amp_output", "Amp Output", "Output", -24.0f, 12.0f, 0.0f),
                 P::pct ("amp_mix", "Amp Mix", "Mix", 0.0f, 100.0f, 100.0f),
             },
             [] { return std::make_unique<AmpSim>(); }, MeterKind::None };
}

// ---- Air EQ (Maag EQ4 style ultra-wide matched air shelf 2.5..40 kHz) ---------------

namespace
{
class AirEq final : public ModuleDsp
{
public:
    enum { airBand, airGain, subGain, trim };

    void prepare (double sr, int, int) override
    {
        sampleRate = sr;
        trimS.setTime (sr, 20.0);
        reset();
    }
    void reset() noexcept override
    {
        for (auto& f : airF)
            f.reset();
        for (auto& f : subF)
            f.reset();
        trimS.snap (-1.0f);
        lastBand = -1;
        lastAir = lastSub = -100.0f;
    }
    void process (const float* v, const ProcessContext&, float* const* ch, int nch, int n) noexcept override
    {
        static constexpr double airFreqs[5] = { 2500.0, 5000.0, 10000.0, 20000.0, 40000.0 };
        const int bIdx = choiceIndex (v[airBand], 5);
        if (bIdx != lastBand || std::abs (v[airGain] - lastAir) > 0.02f)
        {
            lastBand = bIdx;
            lastAir = v[airGain];
            const auto c = BiquadCoeffs::highShelfMatched (sampleRate, airFreqs[bIdx], 0.45, (double) lastAir);
            for (auto& f : airF)
                f.set (c);
        }
        if (std::abs (v[subGain] - lastSub) > 0.02f)
        {
            lastSub = v[subGain];
            const auto c = BiquadCoeffs::lowShelf (sampleRate, 65.0, 0.6, (double) lastSub);
            for (auto& f : subF)
                f.set (c);
        }
        if (trimS.cur < 0.0f)
            trimS.snap (dbToGain (v[trim]));
        trimS.set (dbToGain (v[trim]));

        const int nc = std::min (nch, 2);
        for (int i = 0; i < n; ++i)
        {
            const float g = trimS.next();
            for (int c = 0; c < nc; ++c)
                ch[c][i] = airF[(size_t) c].process (subF[(size_t) c].process (ch[c][i])) * g;
        }
    }

private:
    double sampleRate = 44100.0;
    std::array<Biquad, 2> airF, subF;
    Smooth trimS;
    int lastBand = -1;
    float lastAir = -100.0f, lastSub = -100.0f;
};
} // namespace

ModuleInfo makeAirInfo()
{
    return { "air", "Air EQ", "Air", "Shelf d\xe1\xba\xa3i cao r\xe1\xba\xa5t r\xe1\xbb\x99ng (2.5 \xc4\x91\xe1\xba\xbfn 40 kHz) m\xe1\xbb\x9f \xc4\x91\xe1\xbb\x99 tho\xc3\xa1ng kh\xc3\xb4ng ch\xc3\xb3i",
             Category::Tone, "air_on", true,
             {
                 P::choice ("air_band", "Air Band", "T\xe1\xba\xa7n s\xe1\xbb\x91", "2.5 kHz|5 kHz|10 kHz|20 kHz|40 kHz", 3),
                 P::db ("air_gain", "Air Gain", "Air", 0.0f, 12.0f, 0.0f),
                 P::db ("air_sub", "Air Sub", "Sub", 0.0f, 6.0f, 0.0f),
                 P::db ("air_trim", "Air Trim", "Trim", -12.0f, 12.0f, 0.0f),
             },
             [] { return std::make_unique<AirEq>(); }, MeterKind::None };
}
} // namespace ttmix::dsp
