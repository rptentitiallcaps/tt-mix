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
    enum { reduction, threshold, smoothing };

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
            c.frames = 0;
        }
        pos = 0;
        counter = 0;
    }
    int getLatencySamples() const noexcept override { return size; }

    void process (const float* v, const ProcessContext&, float* const* ch, int nch, int n) noexcept override
    {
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
        std::vector<float> in, out, floor, gain, prevGamma, smooth, current;
        std::array<std::vector<float>, numSub> subMins;
        int frames = 0, subFrame = 0, subIndex = 0;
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

        for (int k = 0; k < bins; ++k)
        {
            const float re = work[(size_t) (2 * k)], im = work[(size_t) (2 * k + 1)];
            const float p = re * re + im * im + 1.0e-20f;
            float& sm = s.smooth[(size_t) k];
            sm = s.frames == 0 ? p : 0.8f * sm + 0.2f * p;
            float& cur = s.current[(size_t) k];
            cur = std::min (cur, sm);
            float fl = cur;
            for (const auto& m : s.subMins)
                fl = std::min (fl, m[(size_t) k]);
            s.floor[(size_t) k] = fl * 4.0f;

            // Ephraim-Malah Decision-Directed Wiener/MMSE gain: dramatically reduces musical noise.
            const float noiseP = std::max (1.0e-20f, fl * thr4);
            const float gamma = std::min (1.0e4f, p / noiseP);
            const float prevG = s.gain[(size_t) k];
            const float xi = std::max (1.0e-4f, 0.85f * prevG * prevG * s.prevGamma[(size_t) k]
                                                + 0.15f * std::max (0.0f, gamma - 1.0f));
            s.prevGamma[(size_t) k] = gamma;
            const float mmseG = xi / (1.0f + xi);
            rawGain[(size_t) k] = std::max (minGain, clampf (mmseG, 0.0f, 1.0f));
        }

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
} // namespace

ModuleInfo makeDeNoiseInfo()
{
    return { "denoise", "De-noise", "DeNoise", "Kh\xe1\xbb\xad n\xe1\xbb\x81n (\xc3\xb9 m\xc3\xa1y, qu\xe1\xba\xa1t, ph\xc3\xb2ng) t\xe1\xbb\xb1 h\xe1\xbb\x8d" "c theo t\xe1\xbb\xabng t\xe1\xba\xa7n s\xe1\xbb\x91. Tr\xe1\xbb\x85 c\xe1\xbb\x91 \xc4\x91\xe1\xbb\x8bnh kho\xe1\xba\xa3ng 21 ms", Category::Vocal, "denoise_on", true,
             {
                 P::db ("denoise_reduction", "DeNoise Reduction", "Reduction", 0.0f, 40.0f, 12.0f),
                 P::db ("denoise_threshold", "DeNoise Threshold", "Threshold", -12.0f, 24.0f, 6.0f),
                 P::pct ("denoise_smoothing", "DeNoise Smoothing", "Smoothing", 0.0f, 100.0f, 50.0f),
             },
             [] { return std::make_unique<DeNoise>(); }, MeterKind::GainReduction };
}
} // namespace ttmix::dsp
