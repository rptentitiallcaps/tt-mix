// De-noise: adaptive spectral noise reduction (STFT, noise floor tracked per bin).

#include "DspUtil.h"
#include "Modules.h"

#include <juce_dsp/juce_dsp.h>

namespace ttmix::dsp
{
namespace
{
class DeNoise final : public ModuleDsp
{
public:
    enum { reduction, threshold, smoothing, learn, recoverHighs, highsFreq, deClip, delta };

    void prepare (double sr, int, int numChannels) override
    {
        sampleRate = sr;
        order = sr > 100000.0 ? 12 : sr > 50000.0 ? 11 : 10;
        size = 1 << order;
        hop = size / 4;
        bins = size / 2 + 1;
        fft = std::make_unique<juce::dsp::FFT> (order);

        window.resize ((size_t) size);
        for (int i = 0; i < size; ++i)
            window[(size_t) i] = 0.5f - 0.5f * std::cos (kTwoPi * (float) i / (float) size);

        channels = std::clamp (numChannels, 1, 2);
        for (auto& c : chans)
        {
            c.in.assign ((size_t) size, 0.0f);
            c.out.assign ((size_t) size, 0.0f);
            c.dryDelay.assign ((size_t) size, 0.0f);
            c.floor.assign ((size_t) bins, 0.0f);
            c.smooth.assign ((size_t) bins, 0.0f);
            c.current.assign ((size_t) bins, 1.0e30f);
            for (auto& m : c.subMins)
                m.assign ((size_t) bins, 1.0e30f);
            c.gain.assign ((size_t) bins, 1.0f);
            c.prevGamma.assign ((size_t) bins, 1.0f);
            c.learnedFloor.assign ((size_t) bins, 0.0f);
            c.hasLearned = false;
            c.learnFrames = 0;
            c.airBp.set (BiquadCoeffs::bandPass (sr, 2800.0, 0.85));
            c.airHp.set (BiquadCoeffs::highPass (sr, 6500.0, 0.707));
            c.voiceBp.set (BiquadCoeffs::bandPass (sr, 420.0, 0.9));
            c.voiceEnv.setTimes (sr, 5.0, 50.0);
            c.clipPrev1 = c.clipPrev2 = 0.0f;
            c.clipRun = 0;
        }
        lastHighsFreq = 6500.0f;
        work.assign ((size_t) size * 2, 0.0f);
        rawGain.assign ((size_t) bins, 1.0f);
        reset();
    }
    void reset() noexcept override
    {
        for (auto& c : chans)
        {
            std::fill (c.in.begin(), c.in.end(), 0.0f);
            std::fill (c.out.begin(), c.out.end(), 0.0f);
            std::fill (c.dryDelay.begin(), c.dryDelay.end(), 0.0f);
            std::fill (c.floor.begin(), c.floor.end(), 0.0f);
            std::fill (c.smooth.begin(), c.smooth.end(), 0.0f);
            std::fill (c.current.begin(), c.current.end(), 1.0e30f);
            for (auto& m : c.subMins)
                std::fill (m.begin(), m.end(), 1.0e30f);
            c.subFrame = 0;
            c.subIndex = 0;
            std::fill (c.gain.begin(), c.gain.end(), 1.0f);
            std::fill (c.prevGamma.begin(), c.prevGamma.end(), 1.0f);
            std::fill (c.learnedFloor.begin(), c.learnedFloor.end(), 0.0f);
            c.hasLearned = false;
            c.learnFrames = 0;
            c.frames = 0;
            c.airBp.reset();
            c.airHp.reset();
            c.voiceBp.reset();
            c.voiceEnv.env = 0.0f;
            c.clipPrev1 = c.clipPrev2 = 0.0f;
            c.clipRun = 0;
        }
        pos = 0;
        counter = 0;
    }
    int getLatencySamples() const noexcept override { return size; }

    void process (const float* v, const ProcessContext&, float* const* ch, int nch, int n) noexcept override
    {
        sanitizeBuffer (ch, nch, n);
        const int nc = std::min (nch, channels);
        const float recAmt = clampf (v[recoverHighs] / 100.0f, 0.0f, 1.0f);
        const float hFreq = clampf (v[highsFreq], 4500.0f, 16000.0f);
        const bool doDeClip = isOn (v[deClip]);
        const bool deltaMode = isOn (v[delta]);

        if (std::abs (hFreq - lastHighsFreq) > 20.0f)
        {
            lastHighsFreq = hFreq;
            for (auto& c : chans)
                c.airHp.set (BiquadCoeffs::highPass (sampleRate, hFreq, 0.707));
        }

        for (int i = 0; i < n; ++i)
        {
            for (int c = 0; c < nc; ++c)
            {
                auto& s = chans[(size_t) c];
                float inSample = ch[c][i];

                // Lightweight realtime De-Clip: reconstructs flat-topped peaks (>= 0.985) via quadratic extrapolation.
                if (doDeClip)
                {
                    if (std::abs (inSample) >= 0.985f)
                    {
                        ++s.clipRun;
                        const float slope = s.clipPrev1 - s.clipPrev2;
                        const float arch = std::sin (kPi * std::min (0.95f, (float) s.clipRun / 10.0f));
                        const float sign = inSample >= 0.0f ? 1.0f : -1.0f;
                        inSample = std::clamp (inSample + sign * 0.14f * arch + 0.15f * slope, -1.35f, 1.35f);
                    }
                    else
                    {
                        s.clipRun = 0;
                    }
                    s.clipPrev2 = s.clipPrev1;
                    s.clipPrev1 = inSample;
                }

                s.in[(size_t) pos] = inSample;
                const float dryDelayed = s.dryDelay[(size_t) pos];
                s.dryDelay[(size_t) pos] = ch[c][i];
                float wet = s.out[(size_t) pos];
                s.out[(size_t) pos] = 0.0f;

                // VoiceAssist Recover Highs: Voiced-only harmonic air exciter (5-16 kHz) gated by vocal body
                // so background noise/silence is NEVER boosted.
                if (recAmt > 0.005f)
                {
                    const float body = s.voiceBp.process (wet);
                    const float vEnv = s.voiceEnv.process (body);
                    const float voiceGate = clampf ((vEnv - 0.008f) / 0.045f, 0.0f, 1.0f);
                    const float mid = s.airBp.process (wet);
                    // Clean even + odd harmonics (2nd + 3rd order) highpassed above hFreq.
                    const float excited = std::tanh (mid * 2.6f) + 0.35f * (mid * mid);
                    const float air = s.airHp.process (excited);
                    wet += air * recAmt * voiceGate * 0.55f;
                }

                ch[c][i] = deltaMode ? (dryDelayed - wet) : wet;
            }
            pos = (pos + 1) & (size - 1);

            if (++counter == hop)
            {
                counter = 0;
                float reductionSum = 0.0f;
                for (int c = 0; c < nc; ++c)
                    reductionSum += processFrame (chans[(size_t) c], v);
                pushMeterMax (reductionSum / (float) nc);
            }
        }
    }

private:
    static constexpr int numSub = 8;

    struct Chan
    {
        std::vector<float> in, out, dryDelay, floor, gain, prevGamma, smooth, current, learnedFloor;
        std::array<std::vector<float>, numSub> subMins;
        int frames = 0, subFrame = 0, subIndex = 0;
        bool hasLearned = false;
        int learnFrames = 0;
        Biquad airBp, airHp, voiceBp;
        EnvFollower voiceEnv;
        float clipPrev1 = 0.0f, clipPrev2 = 0.0f;
        int clipRun = 0;
    };

    // Returns the average reduction of this frame in dB.
    float processFrame (Chan& s, const float* v) noexcept
    {
        // Oldest sample first.
        for (int i = 0; i < size; ++i)
            work[(size_t) i] = s.in[(size_t) ((pos + i) & (size - 1))] * window[(size_t) i];
        std::fill (work.begin() + size, work.end(), 0.0f);
        fft->performRealOnlyForwardTransform (work.data(), true);

        const float hopSeconds = (float) hop / (float) sampleRate;
        const int framesPerSub = std::max (2, (int) (0.19f / hopSeconds));
        const float thr = std::pow (10.0f, v[threshold] / 10.0f);
        const float thr4 = 4.0f * thr;
        const float minGain = dbToGain (-v[reduction]);
        const float release = 0.5f + 0.45f * clampf (v[smoothing] / 100.0f, 0.0f, 1.0f);
        const float oneMinusRel = 1.0f - release;

        const bool learning = isOn (v[learn]);
        if (learning)
            ++s.learnFrames;
        const float maxLearnPower = 0.0158f * (float) size; // cap learned floor at ~-18 dBFS

        for (int k = 0; k < bins; ++k)
        {
            const float re = work[(size_t) (2 * k)], im = work[(size_t) (2 * k + 1)];
            const float p = re * re + im * im + 1.0e-20f;
            if (learning && s.learnFrames <= 480)
            {
                const float clampedP = std::min (p, maxLearnPower);
                s.learnedFloor[(size_t) k] = s.hasLearned ? (0.90f * s.learnedFloor[(size_t) k] + 0.10f * clampedP) : clampedP;
            }
            float& sm = s.smooth[(size_t) k];
            sm = s.frames == 0 ? p : 0.8f * sm + 0.2f * p;
            float& cur = s.current[(size_t) k];
            cur = std::min (cur, sm);
            float fl = cur;
            for (const auto& m : s.subMins)
                fl = std::min (fl, m[(size_t) k]);
            if (s.hasLearned)
                fl = std::max (fl, s.learnedFloor[(size_t) k] * 0.45f);
            s.floor[(size_t) k] = fl * 4.0f;

            // Ephraim-Malah Decision-Directed Wiener/MMSE gain: dramatically reduces musical noise.
            const float noiseP = std::max (1.0e-20f, fl * thr4);
            const float gamma = std::min (1.0e4f, p / noiseP);
            const float prevG = s.gain[(size_t) k];
            const float xi = std::max (1.0e-4f, 0.85f * prevG * prevG * s.prevGamma[(size_t) k]
                                                + 0.15f * std::max (0.0f, gamma - 1.0f));
            s.prevGamma[(size_t) k] = gamma;
            const float mmseG = xi / (1.0f + xi);
            rawGain[(size_t) k] = learning ? 1.0f : std::max (minGain, clampf (mmseG, 0.0f, 1.0f));
        }
        if (learning)
            s.hasLearned = true;

        float sumGain = 0.0f;
        for (int k = 0; k < bins; ++k)
        {
            // Light smoothing across neighbouring bins avoids "musical noise".
            const float a = rawGain[(size_t) std::max (0, k - 1)];
            const float b = rawGain[(size_t) k];
            const float c = rawGain[(size_t) std::min (bins - 1, k + 1)];
            const float target = 0.25f * a + 0.5f * b + 0.25f * c;
            float& g = s.gain[(size_t) k];
            g = target > g ? target : g * release + target * oneMinusRel;
            work[(size_t) (2 * k)] *= g;
            work[(size_t) (2 * k + 1)] *= g;
            sumGain += g;
        }
        ++s.frames;
        if (++s.subFrame >= framesPerSub)
        {
            s.subFrame = 0;
            s.subMins[(size_t) s.subIndex].swap (s.current);
            std::fill (s.current.begin(), s.current.end(), 1.0e30f);
            s.subIndex = (s.subIndex + 1) % numSub;
        }

        fft->performRealOnlyInverseTransform (work.data());
        const float scale = 1.0f / 1.5f; // Hann analysis x Hann synthesis at 75 % overlap
        for (int i = 0; i < size; ++i)
            s.out[(size_t) ((pos + i) & (size - 1))] += work[(size_t) i] * window[(size_t) i] * scale;

        return -gainToDb (sumGain / (float) bins, -60.0f);
    }

    double sampleRate = 44100.0;
    int order = 10, size = 1024, hop = 256, bins = 513;
    int channels = 2;
    std::unique_ptr<juce::dsp::FFT> fft;
    std::vector<float> window, work, rawGain;
    std::array<Chan, 2> chans;
    int pos = 0, counter = 0;
    float lastHighsFreq = 6500.0f;
};
// ---- De-Reverb (STFT Late-Reverb Variance Estimator, Lebart/Habets model) -----------

class DeReverb final : public ModuleDsp
{
public:
    enum { amount, tailMs, smooth, delta };

    void prepare (double sr, int, int numChannels) override
    {
        sampleRate = sr;
        order = sr > 100000.0 ? 12 : sr > 50000.0 ? 11 : 10;
        size = 1 << order;
        hop = size / 4;
        bins = size / 2 + 1;
        fft = std::make_unique<juce::dsp::FFT> (order);

        window.resize ((size_t) size);
        for (int i = 0; i < size; ++i)
            window[(size_t) i] = 0.5f - 0.5f * std::cos (kTwoPi * (float) i / (float) size);

        channels = std::clamp (numChannels, 1, 2);
        for (auto& c : chans)
        {
            c.in.assign ((size_t) size, 0.0f);
            c.out.assign ((size_t) size, 0.0f);
            c.dryDelay.assign ((size_t) size, 0.0f);
            c.lateRev.assign ((size_t) bins, 0.0f);
            c.gain.assign ((size_t) bins, 1.0f);
            for (auto& d : c.powerDelay)
                d.assign ((size_t) bins, 0.0f);
        }
        work.assign ((size_t) size * 2, 0.0f);
        rawGain.assign ((size_t) bins, 1.0f);
        reset();
    }

    void reset() noexcept override
    {
        for (auto& c : chans)
        {
            std::fill (c.in.begin(), c.in.end(), 0.0f);
            std::fill (c.out.begin(), c.out.end(), 0.0f);
            std::fill (c.dryDelay.begin(), c.dryDelay.end(), 0.0f);
            std::fill (c.lateRev.begin(), c.lateRev.end(), 0.0f);
            std::fill (c.gain.begin(), c.gain.end(), 1.0f);
            for (auto& d : c.powerDelay)
                std::fill (d.begin(), d.end(), 0.0f);
            c.delayIdx = 0;
        }
        pos = 0;
        counter = 0;
    }

    int getLatencySamples() const noexcept override { return size; }

    void process (const float* v, const ProcessContext&, float* const* ch, int nch, int n) noexcept override
    {
        sanitizeBuffer (ch, nch, n);
        const int nc = std::min (nch, channels);
        const bool deltaMode = isOn (v[delta]);
        for (int i = 0; i < n; ++i)
        {
            for (int c = 0; c < nc; ++c)
            {
                auto& s = chans[(size_t) c];
                s.in[(size_t) pos] = ch[c][i];
                const float dryDelayed = s.dryDelay[(size_t) pos];
                s.dryDelay[(size_t) pos] = ch[c][i];
                const float wet = s.out[(size_t) pos];
                s.out[(size_t) pos] = 0.0f;
                ch[c][i] = deltaMode ? (dryDelayed - wet) : wet;
            }
            pos = (pos + 1) & (size - 1);
            if (++counter == hop)
            {
                counter = 0;
                float grSum = 0.0f;
                for (int c = 0; c < nc; ++c)
                    grSum += processFrame (chans[(size_t) c], v);
                pushMeterMax (grSum / (float) nc);
            }
        }
    }

private:
    static constexpr int earlyDelayFrames = 3; // ~16 ms @ 48 kHz preserves direct vocal transients

    struct Chan
    {
        std::vector<float> in, out, dryDelay, lateRev, gain;
        std::array<std::vector<float>, earlyDelayFrames> powerDelay;
        int delayIdx = 0;
    };

    float processFrame (Chan& s, const float* v) noexcept
    {
        for (int i = 0; i < size; ++i)
            work[(size_t) i] = s.in[(size_t) ((pos + i) & (size - 1))] * window[(size_t) i];
        std::fill (work.begin() + size, work.end(), 0.0f);
        fft->performRealOnlyForwardTransform (work.data(), true);

        const float amt = clampf (v[amount] / 100.0f, 0.0f, 1.0f);
        const float rt60Sec = std::max (0.15f, v[tailMs] * 0.001f);
        const float hopSec = (float) hop / (float) sampleRate;
        // Exponential reverb tail decay factor per STFT hop: exp(-13.8155 * hop / RT60)
        const float decayCoef = std::exp (-13.8155f * hopSec / rt60Sec);
        const float minGain = 1.0f - 0.90f * amt;
        const float overSub = 0.45f + 1.85f * amt;
        const float rel = 0.35f + 0.55f * clampf (v[smooth] / 100.0f, 0.0f, 1.0f);

        auto& delayedSlot = s.powerDelay[(size_t) s.delayIdx];
        for (int k = 0; k < bins; ++k)
        {
            const float re = work[(size_t) (2 * k)], im = work[(size_t) (2 * k + 1)];
            const float p = re * re + im * im + 1.0e-20f;
            const float pDelayed = delayedSlot[(size_t) k];
            delayedSlot[(size_t) k] = p;

            // Track exponentially decaying late-reverb energy from frames >= 16 ms ago.
            float& lr = s.lateRev[(size_t) k];
            lr = std::max (lr * decayCoef, pDelayed * (1.0f - decayCoef) * 3.2f);
            if (lr < 1.0e-20f)
                lr = 0.0f;

            // Spectral Wiener gain: direct transients have p >> lr (gain ~ 1.0), tails have p <= lr (attenuated).
            const float directEst = std::max (0.0f, p - overSub * lr);
            const float g = clampf (directEst / (p + 1.0e-20f), minGain, 1.0f);
            rawGain[(size_t) k] = g;
        }
        s.delayIdx = (s.delayIdx + 1) % earlyDelayFrames;

        float sumG = 0.0f;
        for (int k = 0; k < bins; ++k)
        {
            const float a = rawGain[(size_t) std::max (0, k - 1)];
            const float b = rawGain[(size_t) k];
            const float c = rawGain[(size_t) std::min (bins - 1, k + 1)];
            const float tgt = 0.25f * a + 0.5f * b + 0.25f * c;
            float& g = s.gain[(size_t) k];
            g = tgt > g ? (0.7f * tgt + 0.3f * g) : (rel * g + (1.0f - rel) * tgt);
            work[(size_t) (2 * k)] *= g;
            work[(size_t) (2 * k + 1)] *= g;
            sumG += g;
        }

        fft->performRealOnlyInverseTransform (work.data());
        const float scale = 1.0f / 1.5f;
        for (int i = 0; i < size; ++i)
            s.out[(size_t) ((pos + i) & (size - 1))] += work[(size_t) i] * window[(size_t) i] * scale;

        return -gainToDb (sumG / (float) bins, -60.0f);
    }

    double sampleRate = 48000.0;
    int order = 10, size = 1024, hop = 256, bins = 513;
    int channels = 2;
    std::unique_ptr<juce::dsp::FFT> fft;
    std::vector<float> window, work, rawGain;
    std::array<Chan, 2> chans;
    int pos = 0, counter = 0;
};
// ---- Transient De-Plosive & Phase Rotation (VoiceAssist + SpectraLayers 12) --------
// Zero-latency vocal cleanup:
//   1. Phase Rotation: 2-stage all-pass cascade balances asymmetric waveforms (+1.5..3 dB headroom).
//   2. Transient De-Plosive: detects P/B burst (<250 Hz spike with low HF ratio) and attenuates
//      only the low-end band (with extra <100 Hz sub attenuation), leaving vocal body intact.

class DePlosivePhase final : public ModuleDsp
{
public:
    enum { amount, freq, subMult, phaseAuto, phaseAngle, delta };

    void prepare (double sr, int, int) override
    {
        sampleRate = std::max (8000.0, sr);
        subSplitC = BiquadCoeffs::lowPass (sampleRate, 100.0, 0.707);
        hfDet.set (BiquadCoeffs::highPass (sampleRate, 2200.0, 0.707));
        lfFast.setTimes (sampleRate, 1.5, 45.0);
        lfSlow.setTimes (sampleRate, 40.0, 120.0);
        hfEnv.setTimes (sampleRate, 2.0, 45.0);
        grAtt = onePoleCoef (sampleRate, 1.2);
        grRel = onePoleCoef (sampleRate, 55.0);
        lastFreq = -1.0f;
        reset();
    }

    void reset() noexcept override
    {
        for (auto& f : plosSplit) f.reset();
        for (auto& f : subSplit) f.reset();
        hfDet.reset();
        lfFast.env = lfSlow.env = hfEnv.env = 0.0f;
        grDb = 0.0f;
        for (auto& s : apState1) s = 0.0f;
        for (auto& s : apState2) s = 0.0f;
        for (auto& s : apIn1) s = 0.0f;
        for (auto& s : apIn2) s = 0.0f;
        posPeakEnv = negPeakEnv = 0.0f;
        autoAngleDeg = 0.0f;
    }

    void process (const float* v, const ProcessContext&, float* const* ch, int nch, int n) noexcept override
    {
        sanitizeBuffer (ch, nch, n);
        const int nc = std::min (nch, 2);
        const float amt = clampf (v[amount] / 100.0f, 0.0f, 1.0f);
        const float cutHz = clampf (v[freq], 80.0f, 320.0f);
        const float subX = clampf (v[subMult], 1.0f, 3.0f);
        const bool autoPh = isOn (v[phaseAuto]);
        const bool deltaMode = isOn (v[delta]);

        if (std::abs (cutHz - lastFreq) > 0.5f)
        {
            lastFreq = cutHz;
            const auto lp = BiquadCoeffs::lowPass (sampleRate, cutHz, 0.707);
            for (auto& f : plosSplit) f.set (lp);
            for (auto& f : subSplit) f.set (subSplitC);
        }

        // Phase rotation all-pass pole coefficient from target angle [-180..+180] deg.
        const float effAngleDeg = autoPh ? autoAngleDeg : v[phaseAngle];
        const float normAng = clampf (effAngleDeg / 180.0f, -1.0f, 1.0f);
        const float apCoef = clampf (normAng * 0.72f, -0.78f, 0.78f);
        const bool doPhase = std::abs (apCoef) > 0.01f;
        const float pkRel = onePoleCoef (sampleRate, 180.0);
        float maxGr = 0.0f;

        for (int i = 0; i < n; ++i)
        {
            const float mono = nc > 1 ? 0.5f * (ch[0][i] + ch[1][i]) : ch[0][i];

            // Track waveform polarity asymmetry to nudge auto phase angle toward symmetric peaks.
            if (autoPh)
            {
                const float pPos = std::max (0.0f, mono);
                const float pNeg = std::max (0.0f, -mono);
                posPeakEnv = pPos > posPeakEnv ? pPos : posPeakEnv + pkRel * (pPos - posPeakEnv);
                negPeakEnv = pNeg > negPeakEnv ? pNeg : negPeakEnv + pkRel * (pNeg - negPeakEnv);
                const float asym = (posPeakEnv - negPeakEnv) / (posPeakEnv + negPeakEnv + 1.0e-5f);
                if (std::abs (asym) > 0.06f)
                    autoAngleDeg = clampf (autoAngleDeg + asym * 0.08f, -135.0f, 135.0f);
            }

            // Detect P/B transient plosive burst: fast LF spike >> slow LF AND LF >> HF.
            const float hf = hfDet.process (mono);
            const float hE = hfEnv.process (hf);
            const float lf0 = plosSplit[0].process (mono);
            const float lFast = lfFast.process (lf0);
            const float lSlow = lfSlow.process (lf0);
            const bool isBurst = (lFast > 0.035f) && (lFast > lSlow * 1.45f) && (lFast > hE * 2.2f);
            const float excessDb = isBurst ? clampf (gainToDb (lFast / std::max (lSlow * 1.25f, 0.02f)), 0.0f, 18.0f) : 0.0f;
            const float tgtGr = excessDb * amt;
            grDb += (tgtGr > grDb ? grAtt : grRel) * (tgtGr - grDb);

            const float lowGain = dbToGain (-grDb);
            const float subGain = dbToGain (-std::min (24.0f, grDb * subX));
            maxGr = std::max (maxGr, grDb);

            for (int c = 0; c < nc; ++c)
            {
                const float dry = ch[c][i];
                float x = dry;

                // 2-stage 1st-order all-pass phase rotator (unit magnitude at all frequencies!).
                if (doPhase)
                {
                    const float y1 = apCoef * x + apIn1[(size_t) c] - apCoef * apState1[(size_t) c];
                    apIn1[(size_t) c] = x;
                    apState1[(size_t) c] = std::abs (y1) < 1.0e-18f ? 0.0f : y1;

                    const float y2 = apCoef * y1 + apIn2[(size_t) c] - apCoef * apState2[(size_t) c];
                    apIn2[(size_t) c] = y1;
                    apState2[(size_t) c] = std::abs (y2) < 1.0e-18f ? 0.0f : y2;
                    x = y2;
                }

                // Complementary split: attenuate only plosive low band (<cutHz) & extra sub (<100Hz).
                const float low = (c == 0) ? lf0 : plosSplit[1].process (x);
                const float sub = subSplit[(size_t) c].process (low);
                const float midLow = low - sub;
                const float wet = (x - low) + midLow * lowGain + sub * subGain;
                ch[c][i] = deltaMode ? (dry - wet) : wet;
            }
        }
        pushMeterMax (maxGr);
    }

    int getExtraData (float* out, int maxCount) const noexcept override
    {
        if (out == nullptr || maxCount < 1)
            return 0;
        out[0] = autoAngleDeg;
        return 1;
    }

private:
    double sampleRate = 48000.0;
    BiquadCoeffs subSplitC {};
    std::array<Biquad, 2> plosSplit, subSplit;
    Biquad hfDet;
    EnvFollower lfFast, lfSlow, hfEnv;
    float grAtt = 0.01f, grRel = 0.001f, grDb = 0.0f, lastFreq = -1.0f;
    std::array<float, 2> apState1 {}, apState2 {}, apIn1 {}, apIn2 {};
    float posPeakEnv = 0.0f, negPeakEnv = 0.0f, autoAngleDeg = 0.0f;
};
} // namespace

ModuleInfo makeDeNoiseInfo()
{
    return { "denoise", "De-Noise + Highs", "De-Noise + Highs", "Kh\xe1\xbb\xad \xe1\xbb\x93n STFT + Ph\xe1\xbb\xa5" "c h\xe1\xbb\x93i cao (Recover Highs) + De-Clip + Delta", Category::Vocal, "denoise_on", true,
             {
                 P::db ("denoise_reduction", "DeNoise Reduction", "Reduction", 0.0f, 40.0f, 12.0f),
                 P::db ("denoise_threshold", "DeNoise Threshold", "Threshold", -12.0f, 24.0f, 6.0f),
                 P::pct ("denoise_smoothing", "DeNoise Smoothing", "Smoothing", 0.0f, 100.0f, 50.0f),
                 P::toggle ("denoise_learn", "DeNoise Learn Profile", "H\xe1\xbb\x8d" "c nhi\xe1\xbb\x85u", false),
                 P::pct ("denoise_recover_highs", "DeNoise Recover Highs", "Ph\xe1\xbb\xa5" "c h\xe1\xbb\x93i cao", 0.0f, 100.0f, 0.0f),
                 P::hz ("denoise_highs_freq", "DeNoise Highs Freq", "T\xe1\xba\xa7n s\xe1\xbb\x91 cao", 4500.0f, 16000.0f, 6500.0f),
                 P::toggle ("denoise_declip", "DeNoise De-Clip", "De-Clip", false),
                 P::toggle ("denoise_delta", "DeNoise Delta", "Delta", false),
             },
             [] { return std::make_unique<DeNoise>(); }, MeterKind::GainReduction };
}

ModuleInfo makeDeReverbInfo()
{
    return { "dereverb", "De-Reverb", "DeReverb", "Tri\xe1\xbb\x87t \xc4\x91u\xc3\xb4i vang ph\xc3\xb2ng + Delta", Category::Vocal, "dereverb_on", true,
             {
                 P::pct ("dereverb_amount", "DeReverb Amount", "M\xe1\xbb\xa9" "c kh\xe1\xbb\xad", 0.0f, 100.0f, 45.0f),
                 P::ms ("dereverb_tail", "DeReverb Tail", "\xc4\x90u\xc3\xb4i vang", 200.0f, 2000.0f, 800.0f, 800.0f),
                 P::pct ("dereverb_smooth", "DeReverb Smooth", "M\xe1\xbb\x81m", 0.0f, 100.0f, 50.0f),
                 P::toggle ("dereverb_delta", "DeReverb Delta", "Delta", false),
             },
             [] { return std::make_unique<DeReverb>(); }, MeterKind::GainReduction };
}

ModuleInfo makeDePlosiveInfo()
{
    return { "deplosive", "De-Plosive / Pha", "De-Plosive / Pha", "Kh\xe1\xbb\xad b\xe1\xbb\xa5p P/B (<250 Hz) + Xoay pha t\xc4\x83ng headroom", Category::Vocal, "deplosive_on", true,
             {
                 P::pct ("deplosive_amount", "DePlosive Amount", "Kh\xe1\xbb\xad b\xe1\xbb\xa5p", 0.0f, 100.0f, 55.0f),
                 P::hz ("deplosive_freq", "DePlosive Freq", "C\xe1\xba\xaft d\xc6\xb0\xe1\xbb\x9bi", 80.0f, 320.0f, 220.0f),
                 P::make ("deplosive_sub", "DePlosive Sub Mult", "Sub <100Hz", 1.0f, 3.0f, 1.5f, Unit::Ratio).steps (0.1f),
                 P::toggle ("deplosive_phase_auto", "Phase Auto Symmetry", "T\xe1\xbb\xb1 c\xc3\xa2n pha", true),
                 P::make ("deplosive_phase_deg", "Phase Rotation Deg", "G\xc3\xb3" "c pha", -180.0f, 180.0f, 0.0f, Unit::Integer).steps (1.0f),
                 P::toggle ("deplosive_delta", "DePlosive Delta", "Delta", false),
             },
             [] { return std::make_unique<DePlosivePhase>(); }, MeterKind::GainReduction };
}
} // namespace ttmix::dsp
