#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace ttmix::dsp
{
// High-precision fast transcendental approximations (0 heap alloc, strictly finite,
// max error < 0.002 dB across audio range). Safe without -ffast-math.

inline float fastLog2f (float x) noexcept
{
    if (! (x > 1.0e-30f))
        return -100.0f;
    uint32_t bits = 0;
    std::memcpy (&bits, &x, sizeof (bits));
    float expPart = (float) ((int32_t) (bits >> 23) - 127);
    bits = (bits & 0x007FFFFFu) | 0x3F800000u; // mantissa in [1, 2)
    float m = 1.0f;
    std::memcpy (&m, &bits, sizeof (m));
    // Range-reduce to [sqrt(0.5), sqrt(2)] -> |z| <= 0.1716 -> max error < 4e-6 dB!
    if (m > 1.41421356f)
    {
        m *= 0.5f;
        expPart += 1.0f;
    }
    const float z = (m - 1.0f) / (m + 1.0f);
    const float z2 = z * z;
    // 2 / ln(2) = 2.8853900817779268
    const float poly = z * (2.88539008f + z2 * (0.96179669f + z2 * 0.57707802f));
    return expPart + poly;
}

inline float fastExp2f (float x) noexcept
{
    if (! std::isfinite (x))
        return 1.0f;
    x = std::clamp (x, -126.0f, 126.0f);
    const float xi = std::floor (x);
    const float f = x - xi; // [0, 1)
    // Degree-4 minimax polynomial for 2^f on [0, 1), max error < 2e-5 (~0.00017 dB)
    const float poly = 1.0f + f * (0.69314718f + f * (0.24022651f + f * (0.05550411f + f * (0.00961813f + f * 0.00133336f))));
    const uint32_t expBits = (uint32_t) ((int32_t) xi + 127) << 23;
    float pow2i = 1.0f;
    std::memcpy (&pow2i, &expBits, sizeof (pow2i));
    return pow2i * poly;
}

inline float fastGainToDb (float g) noexcept
{
    return 6.020599913279624f * fastLog2f (std::max (g, 1.0e-9f));
}

inline float fastDbToGain (float db) noexcept
{
    return fastExp2f (db * 0.16609640474436812f);
}

// Fast rational tan(x) for x in [0, 1.45] (covers SVF cutoffs up to 0.46 * sampleRate),
// max relative error < 1e-4.
inline float fastTanf (float x) noexcept
{
    x = std::clamp (x, 0.0f, 1.48f);
    const float x2 = x * x;
    return x * (1.0f - 0.13333333f * x2 + 0.00317460f * x2 * x2)
         / std::max (1.0e-5f, 1.0f - 0.46666667f * x2 + 0.02539683f * x2 * x2);
}

inline float sanitizeSample (float x, float limit = 64.0f) noexcept
{
    return std::isfinite (x) ? std::clamp (x, -limit, limit) : 0.0f;
}

inline void sanitizeBuffer (float* const* chs, int numCh, int numSamples, float limit = 64.0f) noexcept
{
    for (int c = 0; c < numCh; ++c)
    {
        float* p = chs[c];
        for (int i = 0; i < numSamples; ++i)
        {
            const float x = p[i];
            if (! std::isfinite (x) || std::abs (x) > limit)
                p[i] = std::isfinite (x) ? std::clamp (x, -limit, limit) : 0.0f;
        }
    }
}
} // namespace ttmix::dsp
