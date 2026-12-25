// Doubler, Delay, Throw Delay, Reverb.

#include "Convolution.h"
#include "DspUtil.h"
#include "Modules.h"

namespace ttmix::dsp
{
namespace
{
// ---- Doubler ------------------------------------------------------------------------

class Doubler final : public ModuleDsp
{
public:
    enum { amount, width, detune, delay, mode };

    void prepare (double sr, int, int) override
    {
        sampleRate = sr;
        line.prepare ((int) (sr * 0.1));
        mixS.setTime (sr, 20.0);
        widthS.setTime (sr, 20.0);
        delayS.setTime (sr, 150.0);
        depthS.setTime (sr, 150.0);
        reset();
    }
    void reset() noexcept override
    {
        line.reset();
        phaseA = 0.0;
        phaseB = 0.37;
        mixS.snap (-1.0f);
    }
    void process (const float* v, const ProcessContext&, float* const* ch, int nch, int n) noexcept override
    {
        sanitizeBuffer (ch, nch, n);
        const int dMode = choiceIndex (v[mode], 3); // 0=Stereo, 1=Haas 5/20.3ms (Cooper Time Cube), 2=Dim-D
        const double rateA = dMode == 2 ? 0.28 : 0.31;
        const double rateB = dMode == 2 ? 0.28 : 0.43;
        const double detCents = dMode == 1 ? 2.0 : (dMode == 2 ? 6.0 : (double) v[detune]);
        const double ratio = std::pow (2.0, detCents / 1200.0) - 1.0;
        const float depth = (float) (ratio * sampleRate / (kTwoPi * rateA));
        const float baseDelay = (dMode == 1 ? 5.0f : (dMode == 2 ? 9.5f : v[delay])) * 0.001f * (float) sampleRate;

        if (mixS.cur < 0.0f)
        {
            mixS.snap (v[amount] / 100.0f);
            widthS.snap (v[width] / 100.0f);
            delayS.snap (baseDelay);
            depthS.snap (depth);
        }
        mixS.set (v[amount] / 100.0f);
        widthS.set (v[width] / 100.0f);
        delayS.set (baseDelay);
        depthS.set (depth);

        const double incA = rateA / sampleRate, incB = rateB / sampleRate;
        const float haasRightSamples = 20.3f * 0.001f * (float) sampleRate;
        for (int i = 0; i < n; ++i)
        {
            const float mono = nch > 1 ? 0.5f * (ch[0][i] + ch[1][i]) : ch[0][i];
            line.push (mono);

            const float d = delayS.next();
            const float a = std::min (depthS.next(), d * 0.8f);
            const float tapA = line.read (d + a * (float) std::sin (kTwoPi * phaseA));
            const float dB = dMode == 1 ? haasRightSamples : (dMode == 2 ? (d * 1.12f) : (d * 1.37f));
            const float modB = dMode == 2 ? (float) std::cos (kTwoPi * phaseB) : (float) std::sin (kTwoPi * phaseB);
            const float tapB = line.read (dB + a * modB);
            phaseA += incA;
            phaseB += incB;
            if (phaseA >= 1.0) phaseA -= 1.0;
            if (phaseB >= 1.0) phaseB -= 1.0;

            const float m = mixS.next() * 0.7f;
            const float w = widthS.next();
            const float left = tapA * (0.5f + 0.5f * w) + tapB * (0.5f - 0.5f * w);
            const float right = tapB * (0.5f + 0.5f * w) + tapA * (0.5f - 0.5f * w);
            if (nch > 1)
            {
                ch[0][i] += left * m;
                ch[1][i] += right * m;
            }
            else
            {
                ch[0][i] += 0.5f * (left + right) * m;
            }
        }
    }

private:
    double sampleRate = 44100.0;
    DelayLine line;
    double phaseA = 0.0, phaseB = 0.37;
    Smooth mixS, widthS, delayS, depthS;
};

// ---- Shared delay core --------------------------------------------------------------

struct StereoDelayCore
{
    std::array<DelayLine, 2> lines;
    std::array<Svf, 2> hp, lp;
    Smooth timeS;
    double sampleRate = 44100.0;
    float lastLow = -1.0f, lastHigh = -1.0f;

    void prepare (double sr, double maxSeconds)
    {
        sampleRate = sr;
        for (auto& l : lines)
            l.prepare ((int) (sr * maxSeconds) + 8);
        timeS.setTime (sr, 80.0);
    }
    void reset() noexcept
    {
        for (auto& l : lines)
            l.reset();
        for (auto& f : hp)
            f.reset();
        for (auto& f : lp)
            f.reset();
        timeS.snap (-1.0f);
    }
    void setFilters (float lowCut, float highCut) noexcept
    {
        if (std::abs (lowCut - lastLow) < 0.5f && std::abs (highCut - lastHigh) < 0.5f)
            return;
        lastLow = lowCut;
        lastHigh = highCut;
        for (auto& f : hp)
            f.set (sampleRate, lowCut, 0.707);
        for (auto& f : lp)
            f.set (sampleRate, highCut, 0.707);
    }
    float filter (int c, float x) noexcept
    {
        hp[(size_t) c].process (x);
        lp[(size_t) c].process (hp[(size_t) c].hp);
        return lp[(size_t) c].lp;
    }
    static float timeSamples (const float* v, int syncIdx, int divIdx, int msIdx, const ProcessContext& ctx, double sr) noexcept
    {
        if (isOn (v[syncIdx]))
        {
            const double bpm = ctx.bpm > 1.0 ? ctx.bpm : 120.0;
            return (float) (divisionBeats (choiceIndex (v[divIdx], divisionCount)) * 60.0 / bpm * sr);
        }
        return v[msIdx] * 0.001f * (float) sr;
    }
};

// ---- Delay --------------------------------------------------------------------------

class Delay final : public ModuleDsp
{
public:
    enum { sync, division, time, feedback, wet, pingPong, lowCut, highCut, duck, mod, analog };

    void prepare (double sr, int, int) override
    {
        core.prepare (sr, 4.2);
        wetS.setTime (sr, 20.0);
        fbS.setTime (sr, 20.0);
        env.setTimes (sr, 5.0, 250.0);
        reset();
    }
    void reset() noexcept override
    {
        core.reset();
        env.env = 0.0f;
        wetS.snap (-1.0f);
        modPhase = 0.0;
    }
    void process (const float* v, const ProcessContext& ctx, float* const* ch, int nch, int n) noexcept override
    {
        const float t = clampf (StereoDelayCore::timeSamples (v, sync, division, time, ctx, core.sampleRate),
                                1.0f, (float) core.lines[0].maxDelay() - 4.0f);
        if (core.timeS.cur < 0.0f)
            core.timeS.snap (t);
        core.timeS.set (t);
        if (wetS.cur < 0.0f)
        {
            wetS.snap (v[wet] / 100.0f);
            fbS.snap (v[feedback] / 100.0f);
        }
        wetS.set (v[wet] / 100.0f);
        fbS.set (std::min (0.95f, v[feedback] / 100.0f));
        const float analogAmt = v[analog] / 100.0f;
        const float effHighCut = std::max (1200.0f, v[highCut] * (1.0f - 0.65f * analogAmt));
        core.setFilters (v[lowCut], std::max (effHighCut, v[lowCut] * 1.5f));
        const bool pp = isOn (v[pingPong]) && nch > 1;
        const float duckAmt = v[duck] / 100.0f;
        const float modDepthSamples = (v[mod] / 100.0f) * (float) (core.sampleRate * 0.0025);
        const double modInc = 0.55 / core.sampleRate;

        for (int i = 0; i < n; ++i)
        {
            const float dBase = core.timeS.next();
            const float lfo = (float) std::sin (kTwoPi * modPhase);
            modPhase += modInc;
            if (modPhase >= 1.0) modPhase -= 1.0;

            const float dL = clampf (dBase + modDepthSamples * lfo, 1.0f, (float) core.lines[0].maxDelay() - 2.0f);
            const float dR = clampf (dBase - modDepthSamples * lfo, 1.0f, (float) core.lines[0].maxDelay() - 2.0f);
            const float fb = fbS.next();
            const float l = core.lines[0].read (dL - 1.0f);
            const float r = nch > 1 ? core.lines[1].read (dR - 1.0f) : 0.0f;
            float fl = core.filter (0, l), fr = nch > 1 ? core.filter (1, r) : 0.0f;
            if (analogAmt > 0.01f)
            {
                const float drv = 1.0f + analogAmt * 2.2f;
                fl = std::tanh (fl * drv) / drv;
                fr = std::tanh (fr * drv) / drv;
            }

            const float inL = ch[0][i];
            const float inR = nch > 1 ? ch[1][i] : 0.0f;
            const float level = env.process (nch > 1 ? std::max (std::abs (inL), std::abs (inR)) : inL);
            const float duckGain = 1.0f - duckAmt * std::min (1.0f, level * 4.0f);

            if (pp)
            {
                const float pL = 0.5f * (inL + inR) + fr * fb;
                const float pR = fl * fb;
                core.lines[0].push (std::abs (pL) < 1.0e-18f ? 0.0f : pL);
                core.lines[1].push (std::abs (pR) < 1.0e-18f ? 0.0f : pR);
            }
            else
            {
                const float pL = inL + fl * fb;
                core.lines[0].push (std::abs (pL) < 1.0e-18f ? 0.0f : pL);
                if (nch > 1)
                {
                    const float pR = inR + fr * fb;
                    core.lines[1].push (std::abs (pR) < 1.0e-18f ? 0.0f : pR);
                }
            }

            const float w = wetS.next() * duckGain;
            ch[0][i] = inL + fl * w;
            if (nch > 1)
                ch[1][i] = inR + fr * w;
        }
    }

private:
    StereoDelayCore core;
    Smooth wetS, fbS;
    EnvFollower env;
    double modPhase = 0.0;
};

// ---- Throw delay --------------------------------------------------------------------
// Auto: the delay is fed all the time but only heard when the vocal stops, so the last
// word of each phrase echoes. Throw: the echo is always heard (automate it on single words).

class ThrowDelay final : public ModuleDsp
{
public:
    enum { throwOn, autoMode, division, feedback, tone, wet, threshold };

    void prepare (double sr, int, int) override
    {
        core.prepare (sr, 4.2);
        sendS.setTime (sr, 8.0);
        wetS.setTime (sr, 20.0);
        env.setTimes (sr, 2.0, 120.0);
        openAtt = onePoleCoef (sr, 60.0);
        openRel = onePoleCoef (sr, 15.0);
        reset();
    }
    void reset() noexcept override
    {
        core.reset();
        env.env = 0.0f;
        open = 0.0f;
        sendS.snap (0.0f);
        wetS.snap (-1.0f);
    }
    void process (const float* v, const ProcessContext& ctx, float* const* ch, int nch, int n) noexcept override
    {
        const double bpm = ctx.bpm > 1.0 ? ctx.bpm : 120.0;
        const float t = clampf ((float) (divisionBeats (choiceIndex (v[division], divisionCount)) * 60.0 / bpm * core.sampleRate),
                                1.0f, (float) core.lines[0].maxDelay() - 4.0f);
        if (core.timeS.cur < 0.0f)
            core.timeS.snap (t);
        core.timeS.set (t);
        if (wetS.cur < 0.0f)
            wetS.snap (v[wet] / 100.0f);
        wetS.set (v[wet] / 100.0f);

        static constexpr float lows[] = { 80.0f, 500.0f, 60.0f };
        static constexpr float highs[] = { 14000.0f, 3000.0f, 2500.0f };
        const int t2 = choiceIndex (v[tone], 3);
        core.setFilters (lows[t2], highs[t2]);

        const bool thrown = isOn (v[throwOn]);
        const bool automatic = isOn (v[autoMode]);
        sendS.set (thrown || automatic ? 1.0f : 0.0f);
        const float thr = dbToGain (v[threshold]);
        const float fb = std::min (0.95f, v[feedback] / 100.0f);

        for (int i = 0; i < n; ++i)
        {
            const float d = core.timeS.next();
            const float inL = ch[0][i];
            const float inR = nch > 1 ? ch[1][i] : inL;
            const float l = core.filter (0, core.lines[0].read (d - 1.0f));
            const float r = core.filter (1, core.lines[1].read (d * 1.5f - 1.0f));

            const float send = sendS.next();
            core.lines[0].push (0.5f * (inL + inR) * send + r * fb);
            core.lines[1].push (l * fb);

            // Wet is heard when thrown, or (auto) when the input has gone quiet.
            const bool active = env.process (std::max (std::abs (inL), std::abs (inR))) > thr;
            const float target = thrown ? 1.0f : (automatic && ! active ? 1.0f : 0.0f);
            open += (target > open ? openAtt : openRel) * (target - open);

            const float w = wetS.next() * open;
            ch[0][i] = inL + l * w;
            if (nch > 1)
                ch[1][i] = inR + r * w;
        }
    }

private:
    StereoDelayCore core;
    Smooth sendS, wetS;
    EnvFollower env;
    float open = 0.0f, openAtt = 0.0f, openRel = 0.0f;
};

// ---- Reverb (16-line orthogonal Hadamard feedback delay network) --------------------

class Reverb final : public ModuleDsp
{
public:
    enum { predelay, size, decay, damping, lowCut, width, wet, engine, abbey, preDeEss, tailMod };

    static constexpr int numLines = 16;
    static constexpr float baseMs[numLines] = {
        23.1f, 26.3f, 29.7f, 33.1f, 37.1f, 41.1f, 43.7f, 47.9f,
        53.3f, 59.9f, 64.1f, 67.3f, 73.1f, 79.7f, 83.9f, 89.7f
    };
    static constexpr float diffMs[4] = { 4.7f, 3.6f, 12.7f, 9.3f };

    // Orthogonal 16x16 Walsh-Hadamard transform (H^T H = I_16, exact energy conservation).
    static void fwht16 (std::array<float, numLines>& x) noexcept
    {
        for (int step = 1; step < numLines; step <<= 1)
        {
            for (int i = 0; i < numLines; i += step * 2)
            {
                for (int j = 0; j < step; ++j)
                {
                    const float a = x[(size_t) (i + j)];
                    const float b = x[(size_t) (i + j + step)];
                    x[(size_t) (i + j)] = a + b;
                    x[(size_t) (i + j + step)] = a - b;
                }
            }
        }
        for (float& v : x)
            v *= 0.25f; // 1 / sqrt(16)
    }

    void prepare (double sr, int, int) override
    {
        sampleRate = sr;
        pre.prepare ((int) (sr * 0.25) + 8);
        for (auto& l : lines)
            l.prepare ((int) (sr * 0.20) + 16);
        for (int k = 0; k < 4; ++k)
            diff[(size_t) k].prepare ((int) (sr * diffMs[k] * 0.001) + 8);
        sizeS.setTime (sr, 250.0);
        preS.setTime (sr, 100.0);
        wetS.setTime (sr, 20.0);
        widthS.setTime (sr, 20.0);
        abbeyHp.set (BiquadCoeffs::highPass (sr, 600.0, 0.707));
        abbeyLp.set (BiquadCoeffs::lowPass (sr, 6000.0, 0.707));
        preSibDetect.set (BiquadCoeffs::highPass (sr, 6200.0, 0.707));
        preSibSplit.set (BiquadCoeffs::lowPass (sr, 6200.0, 0.707));
        preSibEnv.setTimes (sr, 0.5, 35.0);
        conv.prepare (sr, 2);
        convLoadedKind = -1;
        reset();
    }
    void reset() noexcept override
    {
        pre.reset();
        for (auto& l : lines)
            l.reset();
        for (auto& d : diff)
            d.reset();
        damp.fill (0.0f);
        lowCutF.reset();
        abbeyHp.reset();
        abbeyLp.reset();
        preSibDetect.reset();
        preSibSplit.reset();
        preSibEnv.env = 0.0f;
        sizeS.snap (-1.0f);
        lastLow = -1.0f;
        lfo = 0.0;
        lfo2 = 0.23;
        duckEnv = 0.0f;
        conv.reset();
    }
    void process (const float* v, const ProcessContext&, float* const* ch, int nch, int n) noexcept override
    {
        sanitizeBuffer (ch, nch, n);
        const bool useAbbey = isOn (v[abbey]);
        const bool usePreDeEss = isOn (v[preDeEss]);
        const float modScale = clampf (v[tailMod] / 35.0f, 0.0f, 2.5f);
        auto prepSend = [&] (float monoIn) noexcept -> float
        {
            float s = lowCutF.process (monoIn);
            if (usePreDeEss)
            {
                const float sib = preSibDetect.process (s);
                const float e = preSibEnv.process (sib);
                const float gr = e > 0.035f ? std::clamp (0.035f / e, 0.22f, 1.0f) : 1.0f;
                const float lo = preSibSplit.process (s);
                s = lo + (s - lo) * gr;
            }
            if (useAbbey)
                s = abbeyLp.process (abbeyHp.process (s));
            return s;
        };

        const int engMode = choiceIndex (v[engine], 4); // 0=FDN 16, 1=IR Plate, 2=IR Hall, 3=IR WoodRoom
        if (engMode > 0)
        {
            const int irKind = engMode - 1;
            if (irKind != convLoadedKind)
            {
                conv.loadBuiltin ((ZeroLatencyConvolution::BuiltinIr) irKind);
                convLoadedKind = irKind;
            }
            if (wetS.cur < 0.0f)
            {
                wetS.snap (v[wet] / 100.0f);
                widthS.snap (v[width] / 100.0f);
                preS.snap (v[predelay] * 0.001f * (float) sampleRate);
            }
            wetS.set (v[wet] / 100.0f);
            widthS.set (v[width] / 100.0f);
            preS.set (v[predelay] * 0.001f * (float) sampleRate);
            if (std::abs (lastLow - v[lowCut]) > 0.5f)
            {
                lastLow = v[lowCut];
                lowCutF.set (BiquadCoeffs::highPass (sampleRate, lastLow, 0.707));
            }
            for (int off = 0; off < n; off += 256)
            {
                const int blk = std::min (256, n - off);
                std::array<float, 256> irL {}, irR {};
                for (int i = 0; i < blk; ++i)
                {
                    const float inL = ch[0][off + i];
                    const float inR = nch > 1 ? ch[1][off + i] : inL;
                    pre.push (prepSend (0.5f * (inL + inR)));
                    const float px = pre.read (preS.next());
                    irL[(size_t) i] = px;
                    irR[(size_t) i] = px;
                }
                float* irPtrs[2] = { irL.data(), irR.data() };
                conv.process (irPtrs, 2, blk);
                for (int i = 0; i < blk; ++i)
                {
                    const float inL = ch[0][off + i];
                    const float inR = nch > 1 ? ch[1][off + i] : inL;
                    const float w = widthS.next();
                    const float mid = 0.5f * (irL[(size_t) i] + irR[(size_t) i]);
                    const float side = 0.5f * (irL[(size_t) i] - irR[(size_t) i]) * w;
                    const float m = wetS.next();
                    ch[0][off + i] = inL + (mid + side) * m;
                    if (nch > 1)
                        ch[1][off + i] = inR + (mid - side) * m;
                }
            }
            return;
        }
        const float sizeFactor = 0.5f + v[size] / 100.0f * 1.5f;
        if (sizeS.cur < 0.0f)
        {
            sizeS.snap (sizeFactor);
            preS.snap (v[predelay] * 0.001f * (float) sampleRate);
            wetS.snap (v[wet] / 100.0f);
            widthS.snap (v[width] / 100.0f);
        }
        sizeS.set (sizeFactor);
        preS.set (v[predelay] * 0.001f * (float) sampleRate);
        wetS.set (v[wet] / 100.0f);
        widthS.set (v[width] / 100.0f);

        if (std::abs (lastLow - v[lowCut]) > 0.5f)
        {
            lastLow = v[lowCut];
            lowCutF.set (BiquadCoeffs::highPass (sampleRate, lastLow, 0.707));
        }

        const float dampCoef = 1.0f - std::exp (-kTwoPi * v[damping] / (float) sampleRate);
        const float t60 = std::max (0.1f, v[decay]);
        const float msToSamples = 0.001f * (float) sampleRate;

        std::array<float, numLines> gains {};
        for (int k = 0; k < numLines; ++k)
            gains[(size_t) k] = std::pow (10.0f, -3.0f * baseMs[k] * sizeS.cur * msToSamples / (t60 * (float) sampleRate));

        for (int i = 0; i < n; ++i)
        {
            const float sf = sizeS.next();
            const float inL = ch[0][i];
            const float inR = nch > 1 ? ch[1][i] : inL;

            pre.push (prepSend (0.5f * (inL + inR)));
            float x = pre.read (preS.next());

            // Input diffusion: four short all-passes.
            for (int k = 0; k < 4; ++k)
            {
                auto& d = diff[(size_t) k];
                const float delayed = d.readInt ((int) (diffMs[k] * msToSamples) - 1);
                const float y = -0.6f * x + delayed;
                d.push (x + 0.6f * y);
                x = y;
            }

            // Dual-rate quadrature LFO modulation across 8 of 16 FDN lines for smooth lush decay.
            std::array<float, numLines> out {};
            lfo += 0.63 / sampleRate;
            lfo2 += 0.89 / sampleRate;
            if (lfo >= 1.0) lfo -= 1.0;
            if (lfo2 >= 1.0) lfo2 -= 1.0;
            const float s1 = 7.0f * modScale * (float) std::sin (kTwoPi * lfo);
            const float c1 = 6.2f * modScale * (float) std::cos (kTwoPi * lfo);
            const float s2 = 5.5f * modScale * (float) std::sin (kTwoPi * lfo2);
            const float c2 = 5.0f * modScale * (float) std::cos (kTwoPi * lfo2);

            for (int k = 0; k < numLines; ++k)
            {
                float mOff = 0.0f;
                switch (k)
                {
                    case 1:  mOff =  s1; break;
                    case 3:  mOff =  c1; break;
                    case 5:  mOff = -s1; break;
                    case 7:  mOff = -c1; break;
                    case 9:  mOff =  s2; break;
                    case 11: mOff =  c2; break;
                    case 13: mOff = -s2; break;
                    case 15: mOff = -c2; break;
                    default: break;
                }
                const float len = std::max (4.0f, baseMs[k] * sf * msToSamples + mOff);
                const float g = gains[(size_t) k];
                float y = lines[(size_t) k].read (len - 1.0f);
                damp[(size_t) k] += dampCoef * (y - damp[(size_t) k]);
                if (std::abs (damp[(size_t) k]) < 1.0e-18f)
                    damp[(size_t) k] = 0.0f;
                out[(size_t) k] = damp[(size_t) k] * g;
            }

            // Orthogonal 16x16 Hadamard feedback mixing (energy-preserving).
            std::array<float, numLines> mixed = out;
            fwht16 (mixed);
            for (int k = 0; k < numLines; ++k)
            {
                const float vIn = mixed[(size_t) k] + x * ((k & 1) ? -0.35355339f : 0.35355339f);
                lines[(size_t) k].push (std::abs (vIn) < 1.0e-18f ? 0.0f : vIn);
            }

            // Subtle auto-ducking on reverb tail while dry vocal is active (keeps lyrics clear).
            const float inAbs = std::max (std::abs (inL), std::abs (inR));
            const float duckCoef = inAbs > duckEnv ? onePoleCoef (sampleRate, 15.0) : onePoleCoef (sampleRate, 180.0);
            duckEnv += duckCoef * (inAbs - duckEnv);
            if (duckEnv < 1.0e-18f)
                duckEnv = 0.0f;
            const float duckGain = 1.0f / (1.0f + duckEnv * 1.35f);

            const float l = (out[0] - out[2] + out[4] - out[6] + out[8] - out[10] + out[12] - out[14]) * 0.35355339f;
            const float r = (out[1] - out[3] + out[5] - out[7] + out[9] - out[11] + out[13] - out[15]) * 0.35355339f;
            const float w = widthS.next();
            const float mid = 0.5f * (l + r), side = 0.5f * (l - r) * w;
            const float effWet = wetS.cur * duckGain;
            const float wl = (mid + side) * effWet, wr = (mid - side) * effWet;
            wetS.next();

            ch[0][i] = inL + wl;
            if (nch > 1)
                ch[1][i] = inR + wr;
        }
    }

private:
    double sampleRate = 44100.0;
    DelayLine pre;
    std::array<DelayLine, numLines> lines;
    std::array<DelayLine, 4> diff;
    std::array<float, numLines> damp {};
    Biquad lowCutF, abbeyHp, abbeyLp, preSibDetect, preSibSplit;
    EnvFollower preSibEnv;
    Smooth sizeS, preS, wetS, widthS;
    float lastLow = -1.0f;
    double lfo = 0.0, lfo2 = 0.23;
    float duckEnv = 0.0f;
    ZeroLatencyConvolution conv;
    int convLoadedKind = -1;
};
} // namespace

ModuleInfo makeDoublerInfo()
{
    return { "doubler", "Doubler", "Doubler", "Nh\xc3\xa2n \xc4\x91\xc3\xb4i gi\xe1\xbb\x8dng h\xc3\xa1t + Haas 5/20.3ms & Dim-D", Category::Vocal, "doubler_on", true,
             {
                 P::pct ("doubler_amount", "Doubler Amount", "Amount", 0.0f, 100.0f, 50.0f),
                 P::pct ("doubler_width", "Doubler Width", "Width", 0.0f, 100.0f, 80.0f),
                 P::make ("doubler_detune", "Doubler Detune", "Detune", 0.0f, 30.0f, 8.0f, Unit::Cents).steps (0.1f),
                 P::ms ("doubler_delay", "Doubler Delay", "Delay", 5.0f, 40.0f, 18.0f, 18.0f),
                 P::choice ("doubler_mode", "Doubler Mode", "Mode", "Stereo|Haas 5/20.3ms|Dim-D", 0),
             },
             [] { return std::make_unique<Doubler>(); }, MeterKind::None };
}

ModuleInfo makeDelayInfo()
{
    return { "delay", "Delay", "Delay", "Delay theo nh\xe1\xbb\x8bp b\xc3\xa0i, ping-pong, l\xe1\xbb\x8d" "c trong v\xc3\xb2ng l\xe1\xba\xb7p, t\xe1\xbb\xb1 n\xc3\xa9p khi \xc4\x91" "ang h\xc3\xa1t (Duck)", Category::Space, "delay_on", true,
             {
                 P::toggle ("delay_sync", "Delay Sync", "Sync", true),
                 P::choice ("delay_division", "Delay Division", "Note", divisionChoices, 4),
                 P::ms ("delay_time", "Delay Time", "Time", 1.0f, 2000.0f, 350.0f, 300.0f),
                 P::pct ("delay_feedback", "Delay Feedback", "Feedback", 0.0f, 95.0f, 30.0f),
                 P::pct ("delay_wet", "Delay Wet", "Wet", 0.0f, 100.0f, 20.0f),
                 P::toggle ("delay_pingpong", "Delay Ping-Pong", "Ping-Pong", false),
                 P::hz ("delay_lowcut", "Delay Low Cut", "Low Cut", 20.0f, 2000.0f, 200.0f),
                 P::hz ("delay_highcut", "Delay High Cut", "High Cut", 1000.0f, 20000.0f, 8000.0f),
                 P::pct ("delay_duck", "Delay Duck", "Duck", 0.0f, 100.0f, 0.0f),
                 P::pct ("delay_mod", "Delay Modulation", "Mod", 0.0f, 100.0f, 0.0f),
                 P::pct ("delay_analog", "Delay Analog", "Analog", 0.0f, 100.0f, 0.0f),
             },
             [] { return std::make_unique<Delay>(); }, MeterKind::None };
}

ModuleInfo makeThrowInfo()
{
    return { "throw", "Throw Delay", "Throw", "N\xc3\xa9m delay v\xc3\xa0o cu\xe1\xbb\x91i c\xc3\xa2u. Auto: t\xe1\xbb\xb1 vang khi ng\xe1\xbb\xabng h\xc3\xa1t. Throw: b\xe1\xba\xadt \xc4\x91\xe1\xbb\x83 n\xc3\xa9m (automation)", Category::Creative, "throw_on", true,
             {
                 P::toggle ("throw_throw", "Throw", "Throw", false),
                 P::toggle ("throw_auto", "Throw Auto", "Auto", true),
                 P::choice ("throw_division", "Throw Division", "Note", divisionChoices, 4),
                 P::pct ("throw_feedback", "Throw Feedback", "Feedback", 0.0f, 95.0f, 45.0f),
                 P::choice ("throw_tone", "Throw Tone", "Tone", "Clean|Telephone|Dark", 1),
                 P::pct ("throw_wet", "Throw Wet", "Wet", 0.0f, 100.0f, 60.0f),
                 P::db ("throw_threshold", "Throw Threshold", "Threshold", -60.0f, 0.0f, -30.0f),
             },
             [] { return std::make_unique<ThrowDelay>(); }, MeterKind::None };
}

ModuleInfo makeReverbInfo()
{
    return { "reverb", "Reverb", "Reverb", "Reverb FDN 16 \xc4\x91\xc6\xb0\xe1\xbb\x9dng Hadamard: ph\xc3\xb2ng nh\xe1\xbb\x8f \xc4\x91\xe1\xba\xbfn hall l\xe1\xbb\x9bn, pre-delay, c\xe1\xba\xaft tr\xe1\xba\xa7m", Category::Space, "reverb_on", true,
             {
                 P::ms ("reverb_predelay", "Reverb Pre-delay", "Pre-delay", 0.0f, 200.0f, 20.0f, 40.0f),
                 P::pct ("reverb_size", "Reverb Size", "Size", 0.0f, 100.0f, 50.0f),
                 P::make ("reverb_decay", "Reverb Decay", "Decay", 0.2f, 12.0f, 1.8f, Unit::Seconds).skew (2.0f),
                 P::hz ("reverb_damping", "Reverb Damping", "Damping", 1000.0f, 20000.0f, 7000.0f),
                 P::hz ("reverb_lowcut", "Reverb Low Cut", "Low Cut", 20.0f, 1000.0f, 150.0f),
                 P::pct ("reverb_width", "Reverb Width", "Width", 0.0f, 100.0f, 100.0f),
                 P::pct ("reverb_wet", "Reverb Wet", "Wet", 0.0f, 100.0f, 20.0f),
                 P::choice ("reverb_engine", "Reverb Engine", "Ngu\xe1\xbb\x93n", "FDN 16|IR Plate|IR Hall|IR Ph\xc3\xb2ng", 0),
                 P::toggle ("reverb_abbey", "Reverb Abbey Road EQ", "Abbey Rd", false),
                 P::toggle ("reverb_deess", "Reverb Pre De-Esser", "Kh\xe1\xbb\xad x\xc3\xac", false),
                 P::pct ("reverb_mod", "Reverb Tail Mod", "Tail Mod", 0.0f, 100.0f, 35.0f),
             },
             [] { return std::make_unique<Reverb>(); }, MeterKind::None };
}
} // namespace ttmix::dsp
