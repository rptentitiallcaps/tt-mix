// Gate, De-esser, Breath Control, Transient Shaper, Glue Compressor, Parallel Compression.

#include "Compressor.h"
#include "DspUtil.h"
#include "Modules.h"

namespace ttmix::dsp
{
namespace
{
float stereoPeak (float* const* ch, int nch, int i) noexcept
{
    float p = std::abs (ch[0][i]);
    if (nch > 1)
        p = std::max (p, std::abs (ch[1][i]));
    return p;
}

// ---- Gate / expander ----------------------------------------------------------------

class Gate final : public ModuleDsp
{
public:
    enum { threshold, range, attack, hold, release };

    void prepare (double sr, int, int) override
    {
        sampleRate = sr;
        detector.setTimes (sr, 0.05, 15.0);
        reset();
    }
    void reset() noexcept override
    {
        detector.env = 0.0f;
        gain = 1.0f;
        holdLeft = 0;
        open = true;
    }
    void process (const float* v, const ProcessContext&, float* const* ch, int nch, int n) noexcept override
    {
        const float openDb = v[threshold];
        const float closeDb = openDb - 4.0f; // hysteresis stops chatter around the threshold
        const float floorGain = dbToGain (-v[range]);
        const float att = onePoleCoef (sampleRate, v[attack]);
        const float rel = onePoleCoef (sampleRate, v[release]);
        const int holdSamples = (int) (v[hold] * 0.001f * (float) sampleRate);
        float maxAtt = 0.0f;

        for (int i = 0; i < n; ++i)
        {
            const float levelDb = gainToDb (detector.process (stereoPeak (ch, nch, i)));
            if (levelDb > openDb)
            {
                open = true;
                holdLeft = holdSamples;
            }
            else if (levelDb < closeDb)
            {
                if (holdLeft > 0)
                    --holdLeft;
                else
                    open = false;
            }

            const float target = open ? 1.0f : floorGain;
            gain += (target > gain ? att : rel) * (target - gain);
            for (int c = 0; c < nch; ++c)
                ch[c][i] *= gain;
            maxAtt = std::max (maxAtt, -gainToDb (gain));
        }
        pushMeterMax (maxAtt);
    }

private:
    double sampleRate = 44100.0;
    EnvFollower detector;
    float gain = 1.0f;
    int holdLeft = 0;
    bool open = true;
};

// ---- De-esser -----------------------------------------------------------------------

class DeEsser final : public ModuleDsp
{
public:
    enum { frequency, threshold, range, mode, scMode, listen, relative, spectral, delta };

    void prepare (double sr, int, int) override
    {
        sampleRate = sr;
        env.setTimes (sr, 0.3, 40.0);
        broadEnv.setTimes (sr, 5.0, 60.0);
        grAtt = onePoleCoef (sr, 0.4);
        grRel = onePoleCoef (sr, 20.0);
        freq.setTime (sr, 30.0);
        reset();
    }
    void reset() noexcept override
    {
        for (auto& f : split)
            f.reset();
        for (auto& f : specPeak)
            f.reset();
        detect.reset();
        env.env = 0.0f;
        broadEnv.env = 0.0f;
        gr = 0.0f;
        freq.snap (-1.0f);
    }
    void process (const float* v, const ProcessContext&, float* const* ch, int nch, int n) noexcept override
    {
        sanitizeBuffer (ch, nch, n);
        if (freq.cur < 0.0f)
            freq.snap (v[frequency]);
        freq.set (v[frequency]);
        const bool wide = choiceIndex (v[mode], 2) == 1;
        const bool bp = choiceIndex (v[scMode], 2) == 1;
        const bool listenSc = isOn (v[listen]);
        const bool relMode = isOn (v[relative]);
        const float specAmt = clampf (v[spectral] / 100.0f, 0.0f, 1.0f);
        const bool deltaMode = isOn (v[delta]);
        float maxGr = 0.0f;

        for (int start = 0; start < n; start += 32)
        {
            const int end = std::min (n, start + 32);
            const float f = freq.advance (end - start);
            const auto lp = BiquadCoeffs::lowPass (sampleRate, f, 0.707);
            for (auto& s : split)
                s.set (lp);
            detect.set (bp ? BiquadCoeffs::bandPass (sampleRate, f, 1.4) : BiquadCoeffs::highPass (sampleRate, f, 0.707));
            // Narrowband spectral resonance notch centered at sibilance peak (VoiceAssist Spectral Sensitivity).
            if (specAmt > 0.01f)
            {
                const float notchDb = -std::min (12.0f, gr * specAmt * 0.85f);
                const auto nc = BiquadCoeffs::peakMatched (sampleRate, f * 1.08, 3.8, notchDb);
                for (auto& sp : specPeak)
                    sp.set (nc);
            }

            for (int i = start; i < end; ++i)
            {
                const float mono = nch > 1 ? 0.5f * (ch[0][i] + ch[1][i]) : ch[0][i];
                const float sc = detect.process (mono);
                const float scDb = gainToDb (env.process (sc));
                const float refDb = relMode ? gainToDb (broadEnv.process (mono)) : 0.0f;
                const float effectiveDb = relMode ? (scDb - refDb) : scDb;
                const float thresh = relMode ? (v[threshold] * 0.5f) : v[threshold];
                const float target = clampf ((effectiveDb - thresh) * 0.75f, 0.0f, v[range]);
                gr += (target > gr ? grAtt : grRel) * (target - gr);
                const float g = dbToGain (-gr);

                for (int c = 0; c < nch && c < 2; ++c)
                {
                    const float dry = ch[c][i];
                    if (listenSc)
                    {
                        ch[c][i] = sc;
                    }
                    else
                    {
                        float wet = wide ? (dry * g) : ([&] {
                            const float low = split[(size_t) c].process (dry);
                            return low + (dry - low) * g;
                        }());
                        if (specAmt > 0.01f)
                            wet = specPeak[(size_t) c].process (wet);
                        ch[c][i] = deltaMode ? (dry - wet) : wet;
                    }
                }
                maxGr = std::max (maxGr, gr);
            }
        }
        pushMeterMax (maxGr);
    }

private:
    double sampleRate = 44100.0;
    std::array<Biquad, 2> split;
    std::array<Biquad, 2> specPeak;
    Biquad detect;
    EnvFollower env, broadEnv;
    Smooth freq;
    float grAtt = 0.1f, grRel = 0.01f;
    float gr = 0.0f;
};

// ---- Breath control -----------------------------------------------------------------
// A breath is quieter than singing and mostly high-frequency noise. When both hold, the
// signal is turned down by `reduction`.

class BreathControl final : public ModuleDsp
{
public:
    enum { threshold, reduction, sensitivity, delta };

    void prepare (double sr, int, int) override
    {
        sampleRate = sr;
        hf.set (BiquadCoeffs::highPass (sr, 3000.0, 0.707));
        lf.set (BiquadCoeffs::lowPass (sr, 1500.0, 0.707));
        smoothFull = onePoleCoef (sr, 15.0);
        attack = onePoleCoef (sr, 8.0);
        release = onePoleCoef (sr, 60.0);
        reset();
    }
    void reset() noexcept override
    {
        hf.reset();
        lf.reset();
        eFull = eHigh = eLow = 0.0f;
        gain = 1.0f;
    }
    void process (const float* v, const ProcessContext&, float* const* ch, int nch, int n) noexcept override
    {
        sanitizeBuffer (ch, nch, n);
        const float floorGain = dbToGain (-v[reduction]);
        const float ratioThreshold = 0.85f - 0.6f * clampf (v[sensitivity] / 100.0f, 0.0f, 1.0f);
        const bool deltaMode = isOn (v[delta]);
        float maxGr = 0.0f;

        for (int i = 0; i < n; ++i)
        {
            const float x = nch > 1 ? 0.5f * (ch[0][i] + ch[1][i]) : ch[0][i];
            const float h = hf.process (x);
            const float l = lf.process (x);
            eFull += smoothFull * (x * x - eFull);
            eHigh += smoothFull * (h * h - eHigh);
            eLow += smoothFull * (l * l - eLow);

            const float levelDb = 10.0f * std::log10 (eFull + 1.0e-12f);
            const float ratio = eHigh / (eHigh + eLow + 1.0e-12f);
            const bool breath = levelDb < v[threshold] && levelDb > -80.0f && ratio > ratioThreshold;

            const float target = breath ? floorGain : 1.0f;
            gain += (target < gain ? attack : release) * (target - gain);
            for (int c = 0; c < nch; ++c)
            {
                const float dry = ch[c][i];
                const float wet = dry * gain;
                ch[c][i] = deltaMode ? (dry - wet) : wet;
            }
            maxGr = std::max (maxGr, -gainToDb (gain));
        }
        pushMeterMax (maxGr);
    }

private:
    double sampleRate = 44100.0;
    Biquad hf, lf;
    float eFull = 0, eHigh = 0, eLow = 0;
    float smoothFull = 0, attack = 0, release = 0;
    float gain = 1.0f;
};

// ---- Transient shaper ---------------------------------------------------------------

class TransientShaper final : public ModuleDsp
{
public:
    enum { attackAmt, sustainAmt, output };

    void prepare (double sr, int, int) override
    {
        fast.setTimes (sr, 0.5, 60.0);
        slow.setTimes (sr, 25.0, 60.0);
        susFast.setTimes (sr, 0.5, 25.0);
        susSlow.setTimes (sr, 0.5, 300.0);
        outGain.setTime (sr, 20.0);
        gainSmooth.setTime (sr, 1.0);
        reset();
    }
    void reset() noexcept override
    {
        fast.env = slow.env = susFast.env = susSlow.env = 0.0f;
        outGain.snap (1.0f);
        gainSmooth.snap (0.0f);
    }
    void process (const float* v, const ProcessContext&, float* const* ch, int nch, int n) noexcept override
    {
        outGain.set (dbToGain (v[output]));
        const float a = v[attackAmt] / 100.0f, s = v[sustainAmt] / 100.0f;

        for (int i = 0; i < n; ++i)
        {
            const float x = stereoPeak (ch, nch, i);
            const float f = gainToDb (fast.process (x)), sl = gainToDb (slow.process (x));
            const float sf = gainToDb (susFast.process (x)), ss = gainToDb (susSlow.process (x));
            const float transient = clampf (f - sl, 0.0f, 24.0f);
            const float tail = clampf (ss - sf, 0.0f, 24.0f);
            gainSmooth.set (clampf (a * transient * 0.75f + s * tail * 0.75f, -24.0f, 18.0f));
            const float g = dbToGain (gainSmooth.next()) * outGain.next();
            for (int c = 0; c < nch; ++c)
                ch[c][i] *= g;
        }
    }

private:
    EnvFollower fast, slow, susFast, susSlow;
    Smooth outGain, gainSmooth;
};

// ---- Glue compressor (bus) ----------------------------------------------------------

class GlueCompressor final : public ModuleDsp
{
public:
    enum { threshold, ratio, attack, release, makeup, mix, scHpf, external };

    static constexpr float ratios[] = { 2.0f, 4.0f, 10.0f };
    static constexpr float attacks[] = { 0.1f, 0.3f, 1.0f, 3.0f, 10.0f, 30.0f };
    static constexpr float releases[] = { 100.0f, 200.0f, 400.0f, 600.0f, 800.0f, 1200.0f };

    void prepare (double sr, int, int) override
    {
        sampleRate = sr;
        makeupS.setTime (sr, 20.0);
        mixS.setTime (sr, 20.0);
        reset();
    }
    void reset() noexcept override
    {
        envDb = 0.0f;
        slowDb = 0.0f;
        for (auto& f : hpf)
            f.reset();
        makeupS.snap (-1.0f);
        mixS.snap (-1.0f);
        lastHpf = -1.0f;
    }
    void process (const float* v, const ProcessContext& ctx, float* const* ch, int nch, int n) noexcept override
    {
        if (makeupS.cur < 0.0f)
        {
            makeupS.snap (dbToGain (v[makeup]));
            mixS.snap (v[mix] / 100.0f);
        }
        makeupS.set (dbToGain (v[makeup]));
        mixS.set (v[mix] / 100.0f);

        if (! exactlyEqualF (lastHpf, v[scHpf]))
        {
            lastHpf = v[scHpf];
            for (auto& f : hpf)
                f.set (BiquadCoeffs::highPass (sampleRate, lastHpf, 0.707));
        }

        const float r = ratios[choiceIndex (v[ratio], 3)];
        const float slope = 1.0f - 1.0f / r;
        const float att = 1.0f - onePoleCoef (sampleRate, attacks[choiceIndex (v[attack], 6)]);
        const int relIndex = choiceIndex (v[release], 7);
        const bool autoRelease = relIndex == 6;
        const float rel = 1.0f - onePoleCoef (sampleRate, autoRelease ? 100.0f : releases[relIndex]);
        const float relSlow = 1.0f - onePoleCoef (sampleRate, 1500.0f);
        const bool ext = isOn (v[external]) && ctx.sidechain != nullptr;
        float maxGr = 0.0f;

        for (int i = 0; i < n; ++i)
        {
            float det = 0.0f;
            if (ext)
            {
                for (int c = 0; c < ctx.sidechainChannels; ++c)
                    det = std::max (det, std::abs (hpf[(size_t) c].process (ctx.sidechain[c][i])));
            }
            else
            {
                for (int c = 0; c < nch && c < 2; ++c)
                    det = std::max (det, std::abs (hpf[(size_t) c].process (ch[c][i])));
            }

            // Soft knee of 6 dB.
            const float over = gainToDb (det) - v[threshold];
            float target = 0.0f;
            if (over > 3.0f)
                target = slope * over;
            else if (over > -3.0f)
                target = slope * (over + 3.0f) * (over + 3.0f) / 12.0f;

            if (target > envDb)
                envDb = target + (envDb - target) * att;
            else if (autoRelease)
            {
                // Program dependent: fast recovery for peaks, slow for sustained reduction.
                slowDb = target + (slowDb - target) * relSlow;
                envDb = std::max (slowDb * 0.6f, target + (envDb - target) * rel);
            }
            else
                envDb = target + (envDb - target) * rel;

            const float wet = dbToGain (-envDb) * makeupS.next();
            const float m = mixS.next();
            const float g = 1.0f + (wet - 1.0f) * m;
            for (int c = 0; c < nch; ++c)
                ch[c][i] *= g;
            maxGr = std::max (maxGr, envDb);
        }
        pushMeterMax (maxGr);
    }

private:
    static bool exactlyEqualF (float a, float b) noexcept { return ! (a < b) && ! (b < a); }

    double sampleRate = 44100.0;
    float envDb = 0.0f, slowDb = 0.0f;
    std::array<Biquad, 2> hpf;
    Smooth makeupS, mixS;
    float lastHpf = -1.0f;
};

// ---- Parallel (New York) compression ------------------------------------------------

class ParallelCompression final : public ModuleDsp
{
public:
    enum { amount, crush, attack, release, punch, air };

    void prepare (double sr, int maxBlock, int) override
    {
        sampleRate = sr;
        comp.prepare (sr);
        for (auto& w : wet)
            w.assign ((size_t) maxBlock, 0.0f);
        amountS.setTime (sr, 20.0);
        reset();
    }
    void reset() noexcept override
    {
        comp.reset();
        for (auto& f : lowShelf)
            f.reset();
        for (auto& f : highShelf)
            f.reset();
        amountS.snap (-1.0f);
        lastPunch = lastAir = -100.0f;
    }
    void process (const float* v, const ProcessContext&, float* const* ch, int nch, int n) noexcept override
    {
        if (amountS.cur < 0.0f)
            amountS.snap (v[amount] / 100.0f);
        amountS.set (v[amount] / 100.0f);

        if (std::abs (lastPunch - v[punch]) > 0.01f || std::abs (lastAir - v[air]) > 0.01f)
        {
            lastPunch = v[punch];
            lastAir = v[air];
            for (auto& f : lowShelf)
                f.set (BiquadCoeffs::lowShelf (sampleRate, 100.0, 0.707, lastPunch));
            for (auto& f : highShelf)
                f.set (BiquadCoeffs::highShelf (sampleRate, 8000.0, 0.707, lastAir));
        }

        // Heavy, fast compression with automatic make-up, blended under the dry signal.
        comp.setParams ({ v[crush], 10.0f, v[attack], v[release], 3.0f, -v[crush] * 0.6f, 1.0f });
        const int nc = std::min (nch, 2);
        float* w[2] = { wet[0].data(), wet[1].data() };
        for (int c = 0; c < nc; ++c)
            std::copy (ch[c], ch[c] + n, w[c]);
        comp.process (w, nc, n);
        pushMeterMax (comp.popGainReductionDb());

        for (int i = 0; i < n; ++i)
        {
            const float a = amountS.next();
            for (int c = 0; c < nc; ++c)
            {
                const float shaped = highShelf[(size_t) c].process (lowShelf[(size_t) c].process (w[c][i]));
                ch[c][i] += shaped * a;
            }
        }
    }

private:
    double sampleRate = 44100.0;
    Compressor comp;
    std::array<std::vector<float>, 2> wet;
    std::array<Biquad, 2> lowShelf, highShelf;
    Smooth amountS;
    float lastPunch = -100.0f, lastAir = -100.0f;
};
} // namespace

ModuleInfo makeGateInfo()
{
    return { "gate", "Gate", "Gate", "C\xe1\xbb\x95ng t\xe1\xba\xa1p \xc3\xa2m: h\xe1\xba\xa1 nh\xe1\xbb\x8f ti\xe1\xba\xbfng \xe1\xbb\x93n gi\xe1\xbb\xaf" "a c\xc3\xa1" "c c\xc3\xa2u", Category::Dynamics, "gate_on", true,
             {
                 P::db ("gate_threshold", "Gate Threshold", "Threshold", -80.0f, 0.0f, -50.0f),
                 P::db ("gate_range", "Gate Range", "Range", 0.0f, 80.0f, 30.0f),
                 P::ms ("gate_attack", "Gate Attack", "Attack", 0.1f, 50.0f, 1.0f, 3.0f),
                 P::ms ("gate_hold", "Gate Hold", "Hold", 0.0f, 500.0f, 50.0f, 60.0f),
                 P::ms ("gate_release", "Gate Release", "Release", 5.0f, 1000.0f, 120.0f, 120.0f),
             },
             [] { return std::make_unique<Gate>(); }, MeterKind::GainReduction };
}

ModuleInfo makeDeEsserInfo()
{
    return { "deess", "De-esser", "DeEsser", "Gi\xe1\xba\xa3m \xc3\xa2m x\xc3\xac (s, x, ch) + Nh\xe1\xba\xa1y ph\xe1\xbb\x95 & Delta", Category::Vocal, "deess_on", true,
             {
                 P::hz ("deess_freq", "DeEsser Freq", "Freq", 2000.0f, 12000.0f, 6500.0f),
                 P::db ("deess_threshold", "DeEsser Threshold", "Threshold", -60.0f, 0.0f, -30.0f),
                 P::db ("deess_range", "DeEsser Range", "Range", 0.0f, 24.0f, 10.0f),
                 P::choice ("deess_mode", "DeEsser Mode", "Mode", "Split|Wide", 0),
                 P::choice ("deess_sc", "DeEsser Sidechain", "Detect", "HP|BP", 0),
                 P::toggle ("deess_listen", "DeEsser Listen", "Nghe x\xc3\xac", false),
                 P::toggle ("deess_rel", "DeEsser Relative", "T\xc6\xb0\xc6\xa1ng \xc4\x91\xe1\xbb\x91i", false),
                 P::pct ("deess_spectral", "DeEsser Spectral", "Nh\xe1\xba\xa1y ph\xe1\xbb\x95", 0.0f, 100.0f, 35.0f),
                 P::toggle ("deess_delta", "DeEsser Delta", "Delta", false),
             },
             [] { return std::make_unique<DeEsser>(); }, MeterKind::GainReduction };
}

ModuleInfo makeBreathInfo()
{
    return { "breath", "Breath Control", "Breath", "T\xe1\xbb\xb1 h\xe1\xba\xa1 ti\xe1\xba\xbfng th\xe1\xbb\x9f gi\xe1\xbb\xaf" "a c\xc3\xa1" "c c\xc3\xa2u h\xc3\xa1t + Delta", Category::Vocal, "breath_on", true,
             {
                 P::db ("breath_threshold", "Breath Threshold", "Threshold", -70.0f, -10.0f, -35.0f),
                 P::db ("breath_reduction", "Breath Reduction", "Reduction", 0.0f, 30.0f, 12.0f),
                 P::pct ("breath_sensitivity", "Breath Sensitivity", "Sensitivity", 0.0f, 100.0f, 50.0f),
                 P::toggle ("breath_delta", "Breath Delta", "Delta", false),
             },
             [] { return std::make_unique<BreathControl>(); }, MeterKind::GainReduction };
}

ModuleInfo makeTransientInfo()
{
    return { "trans", "Transient Shaper", "Transient", "T\xc4\x83ng/gi\xe1\xba\xa3m \xc4\x91\xe1\xbb\x99 b\xe1\xba\xaft (attack) v\xc3\xa0 \xc4\x91u\xc3\xb4i (sustain) c\xe1\xbb\xa7" "a tr\xe1\xbb\x91ng, 808, guitar", Category::Dynamics, "trans_on", true,
             {
                 P::pct ("trans_attack", "Transient Attack", "Attack", -100.0f, 100.0f, 0.0f),
                 P::pct ("trans_sustain", "Transient Sustain", "Sustain", -100.0f, 100.0f, 0.0f),
                 P::db ("trans_output", "Transient Output", "Output", -12.0f, 12.0f, 0.0f),
             },
             [] { return std::make_unique<TransientShaper>(); }, MeterKind::None };
}

ModuleInfo makeGlueInfo()
{
    return { "glue", "Glue Comp", "Glue", "Compressor bus l\xc3\xa0m d\xc3\xadnh nh\xc3\xb3m nh\xe1\xba\xa1" "c c\xe1\xbb\xa5 (Auto = release t\xe1\xbb\xb1 \xc4\x91\xe1\xbb\x99ng). Ext d\xc3\xb9ng sidechain", Category::Master, "glue_on", true,
             {
                 P::db ("glue_threshold", "Glue Threshold", "Threshold", -40.0f, 0.0f, -12.0f),
                 P::choice ("glue_ratio", "Glue Ratio", "Ratio", "2:1|4:1|10:1", 0),
                 P::choice ("glue_attack", "Glue Attack", "Attack", "0.1 ms|0.3 ms|1 ms|3 ms|10 ms|30 ms", 4),
                 P::choice ("glue_release", "Glue Release", "Release", "0.1 s|0.2 s|0.4 s|0.6 s|0.8 s|1.2 s|Auto", 6),
                 P::db ("glue_makeup", "Glue Makeup", "Makeup", 0.0f, 20.0f, 0.0f),
                 P::pct ("glue_mix", "Glue Mix", "Mix", 0.0f, 100.0f, 100.0f),
                 P::hz ("glue_sc_hpf", "Glue SC HPF", "SC HPF", 20.0f, 300.0f, 60.0f),
                 P::toggle ("glue_external", "Glue External SC", "Ext SC", false),
             },
             [] { return std::make_unique<GlueCompressor>(); }, MeterKind::GainReduction };
}

ModuleInfo makeParallelInfo()
{
    return { "parallel", "Parallel Comp", "Parallel", "N\xc3\xa9n song song ki\xe1\xbb\x83u New York: tr\xe1\xbb\x99n b\xe1\xba\xa3n n\xc3\xa9n m\xe1\xba\xa1nh d\xc6\xb0\xe1\xbb\x9bi t\xc3\xadn hi\xe1\xbb\x87u g\xe1\xbb\x91" "c", Category::Dynamics, "parallel_on", true,
             {
                 P::pct ("parallel_amount", "Parallel Amount", "Amount", 0.0f, 100.0f, 40.0f),
                 P::db ("parallel_crush", "Parallel Crush", "Crush", -50.0f, 0.0f, -30.0f),
                 P::ms ("parallel_attack", "Parallel Attack", "Attack", 0.1f, 30.0f, 1.0f, 3.0f),
                 P::ms ("parallel_release", "Parallel Release", "Release", 20.0f, 500.0f, 80.0f, 100.0f),
                 P::db ("parallel_punch", "Parallel Punch", "Punch", 0.0f, 12.0f, 3.0f),
                 P::db ("parallel_air", "Parallel Air", "Air", 0.0f, 12.0f, 3.0f),
             },
             [] { return std::make_unique<ParallelCompression>(); }, MeterKind::GainReduction };
}

// ---- Vocal Rider (auto fader ±12 dB before compressor) ------------------------------

namespace
{
class VocalRider final : public ModuleDsp
{
public:
    enum { target, range, speed, floorDb, extSc, catchPeaks };

    void prepare (double sr, int, int) override
    {
        sampleRate = sr;
        hp.set (BiquadCoeffs::highPass (sr, 200.0, 0.707));
        lp.set (BiquadCoeffs::lowPass (sr, 4000.0, 0.707));
        rmsFast = onePoleCoef (sr, 45.0);
        rmsSlow = onePoleCoef (sr, 120.0);
        scCoef = onePoleCoef (sr, 150.0);
        peakAtt = onePoleCoef (sr, 1.5);
        peakRel = onePoleCoef (sr, 38.0);
        reset();
    }
    void reset() noexcept override
    {
        hp.reset();
        lp.reset();
        voxSq = scSq = 0.0f;
        gainDb = 0.0f;
        peakGrDb = 0.0f;
    }
    void process (const float* v, const ProcessContext& ctx, float* const* ch, int nch, int n) noexcept override
    {
        sanitizeBuffer (ch, nch, n);
        const bool fast = choiceIndex (v[speed], 2) == 1;
        const float detCoef = fast ? rmsFast : rmsSlow;
        const float rideCoef = onePoleCoef (sampleRate, fast ? 35.0 : 120.0);
        const float returnCoef = onePoleCoef (sampleRate, 280.0);
        const float maxRide = v[range];
        const float catchAmt = clampf (v[catchPeaks] / 100.0f, 0.0f, 1.0f);
        const bool useSc = isOn (v[extSc]) && ctx.sidechain != nullptr && ctx.sidechainChannels > 0;
        float maxMove = 0.0f;

        for (int i = 0; i < n; ++i)
        {
            const float mono = nch > 1 ? 0.5f * (ch[0][i] + ch[1][i]) : ch[0][i];
            const float bp = lp.process (hp.process (mono));
            voxSq += detCoef * (bp * bp - voxSq);
            const float voxDb = 10.0f * std::log10 (voxSq + 1.0e-12f);

            float targetDb = v[target];
            if (useSc)
            {
                const float sc = ctx.sidechainChannels > 1
                                     ? 0.5f * (ctx.sidechain[0][i] + ctx.sidechain[1][i])
                                     : ctx.sidechain[0][i];
                scSq += scCoef * (sc * sc - scSq);
                const float musicDb = 10.0f * std::log10 (scSq + 1.0e-12f);
                if (musicDb > -60.0f)
                    targetDb = clampf (musicDb + (v[target] + 18.0f), -42.0f, -2.0f);
            }

            float desired = 0.0f;
            float coef = returnCoef;
            if (voxDb > v[floorDb])
            {
                desired = clampf (targetDb - voxDb, -maxRide, maxRide);
                coef = rideCoef;
            }
            gainDb += coef * (desired - gainDb);

            // VoiceAssist Catch Peaks: fast transient grab above target+5 dB without dragging the slow fader.
            float peakCut = 0.0f;
            if (catchAmt > 0.01f)
            {
                const float pkDb = gainToDb (std::abs (mono)) + gainDb;
                const float over = pkDb - (targetDb + 5.0f);
                const float tgtCut = over > 0.0f ? std::min (10.0f, over * 0.75f * catchAmt) : 0.0f;
                peakGrDb += (tgtCut > peakGrDb ? peakAtt : peakRel) * (tgtCut - peakGrDb);
                peakCut = peakGrDb;
            }
            else
            {
                peakGrDb = 0.0f;
            }

            const float g = dbToGain (gainDb - peakCut);
            for (int c = 0; c < nch; ++c)
                ch[c][i] *= g;
            maxMove = std::max (maxMove, std::abs (gainDb) + peakCut);
        }
        pushMeterMax (maxMove);
    }

private:
    double sampleRate = 44100.0;
    Biquad hp, lp;
    float rmsFast = 0.001f, rmsSlow = 0.0005f, scCoef = 0.0005f;
    float peakAtt = 0.01f, peakRel = 0.001f;
    float voxSq = 0.0f, scSq = 0.0f, gainDb = 0.0f, peakGrDb = 0.0f;
};

// ---- Opto Compressor (LA-2A style two-stage release + HF emphasis) ------------------

class OptoComp final : public ModuleDsp
{
public:
    enum { peakReduction, gain, mode, emphasis, mix };

    void prepare (double sr, int, int) override
    {
        sampleRate = sr;
        attCoef = onePoleCoef (sr, 10.0);
        fastRelCoef = onePoleCoef (sr, 60.0);
        slowRelCoef = onePoleCoef (sr, 1200.0);
        memCoef = onePoleCoef (sr, 600.0);
        outS.setTime (sr, 20.0);
        mixS.setTime (sr, 20.0);
        reset();
    }
    void reset() noexcept override
    {
        scFilter.reset();
        fastEnv = slowEnv = 0.0f;
        outS.snap (-1.0f);
        lastEmph = -1.0f;
    }
    void process (const float* v, const ProcessContext&, float* const* ch, int nch, int n) noexcept override
    {
        if (outS.cur < 0.0f)
        {
            outS.snap (dbToGain (v[gain]));
            mixS.snap (v[mix] / 100.0f);
        }
        outS.set (dbToGain (v[gain]));
        mixS.set (v[mix] / 100.0f);

        if (std::abs (v[emphasis] - lastEmph) > 0.2f)
        {
            lastEmph = v[emphasis];
            scFilter.set (BiquadCoeffs::highShelfMatched (sampleRate, 2000.0, 0.707, (double) lastEmph * 0.12));
        }

        const bool limitMode = choiceIndex (v[mode], 2) == 1;
        const float threshDb = -4.0f - v[peakReduction] * 0.42f;
        const float slope = limitMode ? 0.92f : 0.72f;
        float maxGr = 0.0f;

        for (int i = 0; i < n; ++i)
        {
            const float mono = nch > 1 ? 0.5f * (ch[0][i] + ch[1][i]) : ch[0][i];
            const float sc = scFilter.process (mono);
            const float inDb = gainToDb (std::abs (sc));
            const float over = inDb - threshDb;
            float targetGr = 0.0f;
            if (over > -6.0f)
            {
                const float knee = over < 6.0f ? (over + 6.0f) * (over + 6.0f) / 24.0f : over;
                targetGr = knee * slope;
            }

            // Two-stage optical cell: 50% fast recovery (~60ms), 50% slow memory tail (~1.2s).
            fastEnv += (targetGr > fastEnv ? attCoef : fastRelCoef) * (targetGr - fastEnv);
            slowEnv += (targetGr > slowEnv ? memCoef : slowRelCoef) * (targetGr - slowEnv);
            const float gr = 0.55f * fastEnv + 0.45f * std::min (fastEnv, slowEnv);

            const float wet = dbToGain (-gr) * outS.next();
            const float m = mixS.next();
            const float g = 1.0f + (wet - 1.0f) * m;
            for (int c = 0; c < nch; ++c)
                ch[c][i] *= g;
            maxGr = std::max (maxGr, gr);
        }
        pushMeterMax (maxGr);
    }

private:
    double sampleRate = 44100.0;
    Biquad scFilter;
    Smooth outS, mixS;
    float attCoef = 0.002f, fastRelCoef = 0.0004f, slowRelCoef = 0.00002f, memCoef = 0.00004f;
    float fastEnv = 0.0f, slowEnv = 0.0f;
    float lastEmph = -1.0f;
};
} // namespace

ModuleInfo makeRiderInfo()
{
    return { "rider", "Vocal Rider", "Rider", "T\xe1\xbb\xb1 k\xc3\xa9o m\xe1\xbb\xa9" "c \xc2\xb1" "12 dB tr\xc6\xb0\xe1\xbb\x9b" "c n\xc3\xa9n + B\xe1\xba\xaft \xc4\x91\xe1\xbb\x89nh",
             Category::Vocal, "rider_on", true,
             {
                 P::db ("rider_target", "Rider Target", "Target", -36.0f, -2.0f, -18.0f),
                 P::db ("rider_range", "Rider Range", "Range", 0.0f, 12.0f, 6.0f),
                 P::choice ("rider_speed", "Rider Speed", "Speed", "Ch\xe1\xba\xadm|Nhanh", 0),
                 P::db ("rider_floor", "Rider Floor", "Ng\xc6\xb0\xe1\xbb\xa1ng im", -70.0f, -25.0f, -52.0f),
                 P::toggle ("rider_ext", "Rider Ext SC", "Ext SC", false),
                 P::pct ("rider_catch_peaks", "Rider Catch Peaks", "B\xe1\xba\xaft \xc4\x91\xe1\xbb\x89nh", 0.0f, 100.0f, 35.0f),
             },
             [] { return std::make_unique<VocalRider>(); }, MeterKind::GainReduction };
}

ModuleInfo makeOptoInfo()
{
    return { "opto", "Opto Comp", "Opto", "N\xc3\xa9n quang h\xe1\xbb\x8d" "c (ki\xe1\xbb\x83u LA-2A): san m\xe1\xbb\xa9" "c m\xc6\xb0\xe1\xbb\xa3t, release 2 t\xe1\xba\xa7ng",
             Category::Dynamics, "opto_on", true,
             {
                 P::pct ("opto_peak", "Opto Peak Red", "Peak Red", 0.0f, 100.0f, 40.0f),
                 P::db ("opto_gain", "Opto Gain", "Gain", -12.0f, 24.0f, 0.0f),
                 P::choice ("opto_mode", "Opto Mode", "Mode", "Comp|Limit", 0),
                 P::pct ("opto_emph", "Opto HF Emphasis", "HF Emph", 0.0f, 100.0f, 20.0f),
                 P::pct ("opto_mix", "Opto Mix", "Mix", 0.0f, 100.0f, 100.0f),
             },
             [] { return std::make_unique<OptoComp>(); }, MeterKind::GainReduction };
}
} // namespace ttmix::dsp
