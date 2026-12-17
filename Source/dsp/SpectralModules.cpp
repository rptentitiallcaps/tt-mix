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
    enum { reduction, threshold, smoothing, learn };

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
        }
        pos = 0;
        counter = 0;
    }
    int getLatencySamples() const noexcept override { return size; }

    void process (const float* v, const ProcessContext&, float* const* ch, int nch, int n) noexcept override
    {
        sanitizeBuffer (ch, nch, n);
        const int nc = std::min (nch, channels);
        for (int i = 0; i < n; ++i)
        {
            for (int c = 0; c < nc; ++c)
            {
                auto& s = chans[(size_t) c];
                s.in[(size_t) pos] = ch[c][i];
                ch[c][i] = s.out[(size_t) pos];
                s.out[(size_t) pos] = 0.0f;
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
    // Minimum statistics: the noise floor of a bin is the lowest smoothed power seen over the
    // last ~1.5 s (8 sub-windows), so it follows changing noise without eating held notes.
    static constexpr int numSub = 8;

    struct Chan
    {
        std::vector<float> in, out, floor, gain, prevGamma, smooth, current, learnedFloor;
        std::array<std::vector<float>, numSub> subMins;
        int frames = 0, subFrame = 0, subIndex = 0;
        bool hasLearned = false;
        int learnFrames = 0;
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
};
// ---- De-Reverb (STFT Late-Reverb Variance Estimator, Lebart/Habets model) -----------

class DeReverb final : public ModuleDsp
{
public:
    enum { amount, tailMs, smooth };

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
        for (int i = 0; i < n; ++i)
        {
            for (int c = 0; c < nc; ++c)
            {
                auto& s = chans[(size_t) c];
                s.in[(size_t) pos] = ch[c][i];
                ch[c][i] = s.out[(size_t) pos];
                s.out[(size_t) pos] = 0.0f;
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
        std::vector<float> in, out, lateRev, gain;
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
} // namespace

ModuleInfo makeDeNoiseInfo()
{
    return { "denoise", "De-noise", "DeNoise", "Kh\xe1\xbb\xad n\xe1\xbb\x81n (\xc3\xb9 m\xc3\xa1y, qu\xe1\xba\xa1t, ph\xc3\xb2ng) t\xe1\xbb\xb1 h\xe1\xbb\x8d" "c theo t\xe1\xbb\xabng t\xe1\xba\xa7n s\xe1\xbb\x91. Tr\xe1\xbb\x85 c\xe1\xbb\x91 \xc4\x91\xe1\xbb\x8bnh kho\xe1\xba\xa3ng 21 ms", Category::Vocal, "denoise_on", true,
             {
                 P::db ("denoise_reduction", "DeNoise Reduction", "Reduction", 0.0f, 40.0f, 12.0f),
                 P::db ("denoise_threshold", "DeNoise Threshold", "Threshold", -12.0f, 24.0f, 6.0f),
                 P::pct ("denoise_smoothing", "DeNoise Smoothing", "Smoothing", 0.0f, 100.0f, 50.0f),
                 P::toggle ("denoise_learn", "DeNoise Learn Profile", "H\xe1\xbb\x8d" "c nhi\xe1\xbb\x85u", false),
             },
             [] { return std::make_unique<DeNoise>(); }, MeterKind::GainReduction };
}

ModuleInfo makeDeReverbInfo()
{
    return { "dereverb", "De-Reverb", "DeReverb", "Tri\xe1\xbb\x87t \xc4\x91u\xc3\xb4i vang ph\xc3\xb2ng thu t\xe1\xba\xa1i nh\xc3\xa0, gi\xe1\xbb\xaf nguy\xc3\xaan \xc4\x91\xe1\xba\xa7u ch\xe1\xbb\xaf v\xc3\xa0 ph\xe1\xbb\xa5 \xc3\xa2m vocal", Category::Vocal, "dereverb_on", true,
             {
                 P::pct ("dereverb_amount", "DeReverb Amount", "M\xe1\xbb\xa9" "c kh\xe1\xbb\xad", 0.0f, 100.0f, 45.0f),
                 P::ms ("dereverb_tail", "DeReverb Tail", "\xc4\x90u\xc3\xb4i vang", 200.0f, 2000.0f, 800.0f, 800.0f),
                 P::pct ("dereverb_smooth", "DeReverb Smooth", "M\xe1\xbb\x81m", 0.0f, 100.0f, 50.0f),
             },
             [] { return std::make_unique<DeReverb>(); }, MeterKind::GainReduction };
}
} // namespace ttmix::dsp
