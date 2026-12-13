#pragma once

#include <algorithm>
#include <array>
#include <cmath>

namespace ttmix::dsp
{
// Pure C++20 lock-free onset-flux autocorrelation BPM detector (65..185 BPM).
// Shared between TTMixProcessor ("DO" button) and TTMixTests (automated accuracy verification).
class TempoDetector
{
public:
    static constexpr int ringSize = 800; // ~8 seconds at 10 ms hop

    void prepare (double sr) noexcept
    {
        sampleRate = std::max (8000.0, sr);
        hopSamples = std::max (64, (int) std::lround (sampleRate * 0.01));
        reset();
    }

    void reset() noexcept
    {
        onsetRing.fill (0.0f);
        writePos = 0;
        accSq = 0.0f;
        accCount = 0;
        prevRms = 0.0f;
    }

    void push (const float* const* ch, int nch, int n) noexcept
    {
        if (ch == nullptr || nch <= 0 || n <= 0)
            return;
        for (int i = 0; i < n; ++i)
        {
            float s = ch[0][i];
            if (nch > 1)
                s = 0.5f * (s + ch[1][i]);
            accSq += s * s;
            if (++accCount >= hopSamples)
            {
                const float rms = std::sqrt (accSq / (float) accCount);
                const float flux = std::max (0.0f, rms - prevRms);
                prevRms = 0.65f * prevRms + 0.35f * rms;
                onsetRing[(size_t) (writePos % ringSize)] = flux;
                ++writePos;
                accSq = 0.0f;
                accCount = 0;
            }
        }
    }

    // Returns detected BPM in [65..185], or 0.0 if insufficient / silent audio.
    double detectBpm() const noexcept
    {
        const int total = std::min (ringSize, writePos);
        if (total < 160)
            return 0.0;
        std::array<float, ringSize> seq {};
        const int start = writePos - total;
        double energy = 0.0;
        for (int i = 0; i < total; ++i)
        {
            const float v = onsetRing[(size_t) (((start + i) % ringSize + ringSize) % ringSize)];
            seq[(size_t) i] = v;
            energy += (double) v * (double) v;
        }
        if (energy < 1.0e-6)
            return 0.0;

        double bestScore = -1.0;
        double bestBpm = 120.0;
        for (int bpm = 65; bpm <= 185; ++bpm)
        {
            const int lag = (int) std::lround (6000.0 / (double) bpm);
            if (lag < 10 || lag >= total / 2)
                continue;
            double corr = 0.0;
            int cnt = 0;
            for (int i = 0; i + lag < total; ++i)
            {
                corr += (double) seq[(size_t) i] * (double) seq[(size_t) (i + lag)];
                ++cnt;
            }
            if (cnt > 0)
                corr /= (double) cnt;
            const int lag2 = lag * 2;
            if (lag2 < total)
            {
                double corr2 = 0.0;
                int cnt2 = 0;
                for (int i = 0; i + lag2 < total; ++i)
                {
                    corr2 += (double) seq[(size_t) i] * (double) seq[(size_t) (i + lag2)];
                    ++cnt2;
                }
                if (cnt2 > 0)
                    corr += 0.5 * (corr2 / (double) cnt2);
            }
            const double prior = 1.0 - 0.12 * std::abs ((double) bpm - 118.0) / 70.0;
            const double score = corr * prior;
            if (score > bestScore)
            {
                bestScore = score;
                bestBpm = (double) bpm;
            }
        }
        return bestScore > 1.0e-7 ? bestBpm : 0.0;
    }

private:
    double sampleRate = 48000.0;
    int hopSamples = 480;
    std::array<float, ringSize> onsetRing {};
    int writePos = 0;
    float accSq = 0.0f;
    int accCount = 0;
    float prevRms = 0.0f;
};
} // namespace ttmix::dsp
