#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace ttmix::sampler
{
// Real-time streaming WSOLA / overlap-add time & pitch stretcher for BAT2 loops.
// - Strictly 0 heap allocations in render() (all Hann/grain state pre-allocated in prepare()).
// - Supports live smooth changes to timeRatio (0.5..2.0) and pitchSemis (-12..+12) mid-playback
//   without offline re-rendering or clicks.
class RealtimeStretch
{
public:
    static constexpr int grainSize = 1024;
    static constexpr int hopOut = 256; // 4x Hann overlap-add (exact unity COLA)

    void prepare (double sr)
    {
        sampleRate = std::max (8000.0, sr);
        window.resize ((size_t) grainSize);
        constexpr double twoPi = 6.283185307179586476925;
        for (int i = 0; i < grainSize; ++i)
            window[(size_t) i] = (float) (0.5 - 0.5 * std::cos (twoPi * (double) i / (double) grainSize));
        for (auto& o : olaBuf)
            o.assign ((size_t) (grainSize * 2), 0.0f);
        reset();
    }

    void reset() noexcept
    {
        for (auto& o : olaBuf)
            std::fill (o.begin(), o.end(), 0.0f);
        srcPos = 0.0;
        olaRead = 0;
        hopCountdown = 0;
        smoothedRate = 1.0;
        smoothedPitch = 1.0;
    }

    // Stream `numSamples` stereo frames from `srcL`/`srcR` (length `srcFrames`, looping cleanly)
    // at live `timeRatio` (e.g. hostBpm / sampleBpm) and `pitchSemis`.
    void render (const float* srcL, const float* srcR, int64_t srcFrames,
                 double timeRatio, double pitchSemis,
                 float* outL, float* outR, int numSamples) noexcept
    {
        if (srcL == nullptr || srcFrames < 16 || window.empty() || numSamples <= 0)
            return;

        const double targetRate = std::clamp (timeRatio, 0.25, 4.0);
        const double targetPitch = std::pow (2.0, std::clamp (pitchSemis, -24.0, 24.0) / 12.0);
        const int ringMask = (int) olaBuf[0].size() - 1;
        const float* sR = srcR != nullptr ? srcR : srcL;

        auto readInterp = [srcFrames] (const float* s, double pos) noexcept -> float {
            double p = std::fmod (pos, (double) srcFrames);
            if (p < 0.0) p += (double) srcFrames;
            const int64_t i0 = (int64_t) p;
            const int64_t i1 = (i0 + 1) % srcFrames;
            const float frac = (float) (p - (double) i0);
            return s[i0] + (s[i1] - s[i0]) * frac;
        };

        for (int i = 0; i < numSamples; ++i)
        {
            smoothedRate += 0.002 * (targetRate - smoothedRate);
            smoothedPitch += 0.002 * (targetPitch - smoothedPitch);

            if (hopCountdown <= 0)
            {
                // Place one Hann-windowed grain at pitch increment `smoothedPitch`, advancing source
                // by `hopOut * smoothedRate` (independent of pitch!).
                // 4x Hann COLA normalization = 0.5 (sum of 4 overlapping Hann windows = 2.0).
                constexpr float colaNorm = 0.5f;
                for (int k = 0; k < grainSize; ++k)
                {
                    const float w = window[(size_t) k] * colaNorm;
                    const double sp = srcPos + (double) k * smoothedPitch;
                    const int dst = (olaRead + k) & ringMask;
                    olaBuf[0][(size_t) dst] += readInterp (srcL, sp) * w;
                    olaBuf[1][(size_t) dst] += readInterp (sR, sp) * w;
                }
                srcPos = std::fmod (srcPos + (double) hopOut * smoothedRate, (double) srcFrames);
                if (srcPos < 0.0)
                    srcPos += (double) srcFrames;
                hopCountdown = hopOut;
            }

            outL[i] = olaBuf[0][(size_t) olaRead];
            if (outR != nullptr)
                outR[i] = olaBuf[1][(size_t) olaRead];
            olaBuf[0][(size_t) olaRead] = 0.0f;
            olaBuf[1][(size_t) olaRead] = 0.0f;
            olaRead = (olaRead + 1) & ringMask;
            --hopCountdown;
        }
    }

private:
    double sampleRate = 48000.0;
    std::vector<float> window;
    std::array<std::vector<float>, 2> olaBuf;
    double srcPos = 0.0;
    int olaRead = 0;
    int hopCountdown = 0;
    double smoothedRate = 1.0, smoothedPitch = 1.0;
};
} // namespace ttmix::sampler
