// Saturation, Telephone / lo-fi, Amp Sim.

#include "DspUtil.h"
#include "Modules.h"

namespace ttmix::dsp
{
namespace
{
double logCosh (double x) noexcept
{
    const double a = std::abs (x);
    return a + std::log1p (std::exp (-2.0 * a)) - 0.6931471805599453;
}

// Waveshapers with their antiderivatives, for first-order anti-aliasing (ADAA).
enum class Shape { Tape, Tube, Hard, Fuzz };

double shapeF (Shape s, double x) noexcept
{
    switch (s)
    {
        case Shape::Tape: return std::tanh (x);
        case Shape::Tube: return std::tanh (x + 0.25) - std::tanh (0.25);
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

double shapeAF (Shape s, double x) noexcept
{
    switch (s)
    {
        case Shape::Tape: return logCosh (x);
        case Shape::Tube: return logCosh (x + 0.25) - x * std::tanh (0.25);
        case Shape::Hard: return std::abs (x) <= 1.0 ? 0.5 * x * x : std::abs (x) - 0.5;
        case Shape::Fuzz:
        default:
        {
            const double y = x + 0.15;
            return std::abs (y) + std::exp (-std::abs (y)) - 1.0 - x * (1.0 - std::exp (-0.15));
        }
    }
}

struct Adaa
{
    double x1 = 0.0, f1 = 0.0;
    void reset (Shape s) noexcept { x1 = 0.0; f1 = shapeAF (s, 0.0); }
    float process (Shape s, float in) noexcept
    {
        const double x = in;
        const double fx = shapeAF (s, x);
        const double d = x - x1;
        const double y = std::abs (d) > 1.0e-5 ? (fx - f1) / d : shapeF (s, 0.5 * (x + x1));
        x1 = x;
        f1 = fx;
        return (float) y;
    }
};

// ---- Saturation ---------------------------------------------------------------------

class Saturation final : public ModuleDsp
{
public:
    enum { drive, type, tone, mix, output };

    void prepare (double sr, int, int) override
    {
        sampleRate = sr;
        driveS.setTime (sr, 30.0);
        mixS.setTime (sr, 20.0);
        outS.setTime (sr, 20.0);
        for (auto& d : dc)
            d.prepare (sr);
        for (auto& c : hfComp)
            c.set (BiquadCoeffs::highShelfMatched (sr, 9500.0, 0.707, 1.8));
        reset();
    }
    void reset() noexcept override
    {
        for (auto& a : adaa)
            a.reset (shape);
        for (auto& d : dc)
            d.reset();
        for (auto& f : low)
            f.reset();
        for (auto& f : high)
            f.reset();
        for (auto& c : hfComp)
            c.reset();
        driveS.snap (-1.0f);
        lastTone = -1000.0f;
    }
    void process (const float* v, const ProcessContext&, float* const* ch, int nch, int n) noexcept override
    {
        const auto newShape = (Shape) choiceIndex (v[type], 4);
        if (newShape != shape)
        {
            shape = newShape;
            for (auto& a : adaa)
                a.reset (shape);
        }
        if (driveS.cur < 0.0f)
        {
            driveS.snap (dbToGain (v[drive]));
            mixS.snap (v[mix] / 100.0f);
            outS.snap (dbToGain (v[output]));
        }
        driveS.set (dbToGain (v[drive]));
        mixS.set (v[mix] / 100.0f);
        outS.set (dbToGain (v[output]));

        if (std::abs (v[tone] - lastTone) > 0.05f)
        {
            lastTone = v[tone];
            const double tilt = lastTone / 100.0 * 6.0;
            for (auto& f : low)
                f.set (BiquadCoeffs::lowShelf (sampleRate, 300.0, 0.707, -tilt));
            for (auto& f : high)
                f.set (BiquadCoeffs::highShelf (sampleRate, 3000.0, 0.707, tilt));
        }

        const bool needsDc = shape == Shape::Tube || shape == Shape::Fuzz;
        const float pre = shape == Shape::Fuzz ? 2.0f : 1.0f;
        const int nc = std::min (nch, 2);
        for (int i = 0; i < n; ++i)
        {
            const float g = driveS.next();
            const float comp = 1.0f / std::pow (g * pre, 0.7f);
            const float m = mixS.next();
            const float o = outS.next();
            for (int c = 0; c < nc; ++c)
            {
                const float x = ch[c][i];
                float y = adaa[(size_t) c].process (shape, x * g * pre) * comp;
                if (needsDc)
                    y = dc[(size_t) c].process (y);
                // Compensate ADAA high-frequency sinc roll-off so treble stays open.
                y = hfComp[(size_t) c].process (y);
                y = high[(size_t) c].process (low[(size_t) c].process (y));
                ch[c][i] = (x + (y - x) * m) * o;
            }
        }
    }

private:
    double sampleRate = 44100.0;
    Shape shape = Shape::Tape;
    std::array<Adaa, 2> adaa;
    std::array<DcBlocker, 2> dc;
    std::array<Biquad, 2> low, high, hfComp;
    Smooth driveS, mixS, outS;
    float lastTone = -1000.0f;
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
                y = s.a1.process (Shape::Tape, y * g1);
                y = s.f[1].process (y);                       // inter-stage low-pass
                y = s.f[2].process (y);                       // mid push
                y = s.a2.process (Shape::Tube, y * g2);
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
        Adaa a1, a2;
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
    return { "sat", "Saturation", "Saturation", "B\xc3\xa3o h\xc3\xb2" "a: Tape \xe1\xba\xa5m, Tube \xe1\xba\xa5m c\xc3\xb3 h\xc3\xa0i ch\xe1\xba\xb5n, Hard g\xe1\xba\xaft, Fuzz r\xc3\xa8 (808, vocal rap)", Category::Tone, "sat_on", true,
             {
                 P::db ("sat_drive", "Sat Drive", "Drive", 0.0f, 36.0f, 6.0f),
                 P::choice ("sat_type", "Sat Type", "Type", "Tape|Tube|Hard|Fuzz", 0),
                 P::pct ("sat_tone", "Sat Tone", "Tone", -100.0f, 100.0f, 0.0f),
                 P::pct ("sat_mix", "Sat Mix", "Mix", 0.0f, 100.0f, 100.0f),
                 P::db ("sat_output", "Sat Output", "Output", -24.0f, 12.0f, 0.0f),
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
} // namespace ttmix::dsp
