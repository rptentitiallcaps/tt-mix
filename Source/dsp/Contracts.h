#pragma once

// Design by Contract (DbC) primitives for Bep Anh Trung 1 & 2 DSP layer.
// Pure C++ standard headers only: zero UI dependencies, zero heap allocations.

#include <cassert>
#include <cmath>
#include <cstdint>

namespace ttmix::dsp
{
// Runtime finite buffer check (used in tests and postcondition audits).
inline bool bufferIsFinite (const float* const* channels, int numChannels, int numSamples) noexcept
{
    if (channels == nullptr || numChannels <= 0 || numSamples < 0)
        return false;
    for (int c = 0; c < numChannels; ++c)
    {
        if (channels[c] == nullptr)
            return false;
        for (int i = 0; i < numSamples; ++i)
            if (! std::isfinite (channels[c][i]))
                return false;
    }
    return true;
}

// Runtime peak ceiling check (postcondition for Limiter / Grain soft ceiling).
inline bool bufferWithinCeiling (const float* const* channels, int numChannels, int numSamples, float maxAbs) noexcept
{
    if (! bufferIsFinite (channels, numChannels, numSamples) || maxAbs <= 0.0f)
        return false;
    for (int c = 0; c < numChannels; ++c)
        for (int i = 0; i < numSamples; ++i)
            if (std::abs (channels[c][i]) > maxAbs)
                return false;
    return true;
}

// Contract macros: active in Debug builds and whenever TTMIX_ENABLE_CONTRACTS is defined.
#if ! defined(NDEBUG) || defined(TTMIX_ENABLE_CONTRACTS)
  #define TTMIX_PRE(cond)  assert (cond)
  #define TTMIX_POST(cond) assert (cond)
  #define TTMIX_INV(cond)  assert (cond)
#else
  #define TTMIX_PRE(cond)  ((void) 0)
  #define TTMIX_POST(cond) ((void) 0)
  #define TTMIX_INV(cond)  ((void) 0)
#endif
} // namespace ttmix::dsp
