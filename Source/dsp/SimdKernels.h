#pragma once

#include <cstddef>

#if defined(__AVX2__)
  #include <immintrin.h>
#elif defined(__SSE2__) || defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2)
  #include <emmintrin.h>
  #define TTMIX_HAS_SSE2 1
#elif defined(__ARM_NEON) || defined(__aarch64__)
  #include <arm_neon.h>
  #define TTMIX_HAS_NEON 1
#endif

namespace ttmix::dsp::simd
{
// 32-tap float dot product (used by Polyphase Sinc LUT and FIR filters).
// Strictly portable across Windows x64 (SSE2/AVX2), macOS Intel 10.13+ (SSE2), and Apple Silicon (NEON).
inline float dotProduct32 (const float* a, const float* b) noexcept
{
#if defined(__AVX2__)
    __m256 s0 = _mm256_mul_ps (_mm256_loadu_ps (a + 0),  _mm256_loadu_ps (b + 0));
    __m256 s1 = _mm256_mul_ps (_mm256_loadu_ps (a + 8),  _mm256_loadu_ps (b + 8));
    s0 = _mm256_fmadd_ps (_mm256_loadu_ps (a + 16), _mm256_loadu_ps (b + 16), s0);
    s1 = _mm256_fmadd_ps (_mm256_loadu_ps (a + 24), _mm256_loadu_ps (b + 24), s1);
    const __m256 sum = _mm256_add_ps (s0, s1);
    const __m128 hi = _mm256_extractf128_ps (sum, 1);
    const __m128 lo = _mm256_castps256_ps128 (sum);
    __m128 v = _mm_add_ps (lo, hi);
    v = _mm_add_ps (v, _mm_movehl_ps (v, v));
    v = _mm_add_ss (v, _mm_shuffle_ps (v, v, 1));
    return _mm_cvtss_f32 (v);
#elif defined(TTMIX_HAS_SSE2)
    __m128 s0 = _mm_mul_ps (_mm_loadu_ps (a + 0),  _mm_loadu_ps (b + 0));
    __m128 s1 = _mm_mul_ps (_mm_loadu_ps (a + 4),  _mm_loadu_ps (b + 4));
    s0 = _mm_add_ps (s0, _mm_mul_ps (_mm_loadu_ps (a + 8),  _mm_loadu_ps (b + 8)));
    s1 = _mm_add_ps (s1, _mm_mul_ps (_mm_loadu_ps (a + 12), _mm_loadu_ps (b + 12)));
    s0 = _mm_add_ps (s0, _mm_mul_ps (_mm_loadu_ps (a + 16), _mm_loadu_ps (b + 16)));
    s1 = _mm_add_ps (s1, _mm_mul_ps (_mm_loadu_ps (a + 20), _mm_loadu_ps (b + 20)));
    s0 = _mm_add_ps (s0, _mm_mul_ps (_mm_loadu_ps (a + 24), _mm_loadu_ps (b + 24)));
    s1 = _mm_add_ps (s1, _mm_mul_ps (_mm_loadu_ps (a + 28), _mm_loadu_ps (b + 28)));
    __m128 v = _mm_add_ps (s0, s1);
    v = _mm_add_ps (v, _mm_movehl_ps (v, v));
    v = _mm_add_ss (v, _mm_shuffle_ps (v, v, 1));
    return _mm_cvtss_f32 (v);
#elif defined(TTMIX_HAS_NEON)
    float32x4_t s0 = vmulq_f32 (vld1q_f32 (a + 0),  vld1q_f32 (b + 0));
    float32x4_t s1 = vmulq_f32 (vld1q_f32 (a + 4),  vld1q_f32 (b + 4));
    s0 = vmlaq_f32 (s0, vld1q_f32 (a + 8),  vld1q_f32 (b + 8));
    s1 = vmlaq_f32 (s1, vld1q_f32 (a + 12), vld1q_f32 (b + 12));
    s0 = vmlaq_f32 (s0, vld1q_f32 (a + 16), vld1q_f32 (b + 16));
    s1 = vmlaq_f32 (s1, vld1q_f32 (a + 20), vld1q_f32 (b + 20));
    s0 = vmlaq_f32 (s0, vld1q_f32 (a + 24), vld1q_f32 (b + 24));
    s1 = vmlaq_f32 (s1, vld1q_f32 (a + 28), vld1q_f32 (b + 28));
    float32x4_t v = vaddq_f32 (s0, s1);
    float32x2_t p = vadd_f32 (vget_low_f32 (v), vget_high_f32 (v));
    return vget_lane_f32 (vpadd_f32 (p, p), 0);
#else
    float sum = 0.0f;
    for (int i = 0; i < 32; ++i)
        sum += a[i] * b[i];
    return sum;
#endif
}

// Interpolated 32-tap polyphase dot product: (1-alpha)*dot(x, k0) + alpha*dot(x, k1)
// Computes both dot products in a single pass over x (keeps x in registers!).
inline float polyphaseDot32 (const float* x, const float* k0, const float* k1, float alpha) noexcept
{
#if defined(__AVX2__)
    __m256 a0 = _mm256_setzero_ps(), a1 = _mm256_setzero_ps();
    for (int i = 0; i < 32; i += 8)
    {
        const __m256 xv = _mm256_loadu_ps (x + i);
        a0 = _mm256_fmadd_ps (xv, _mm256_loadu_ps (k0 + i), a0);
        a1 = _mm256_fmadd_ps (xv, _mm256_loadu_ps (k1 + i), a1);
    }
    const __m256 va = _mm256_set1_ps (alpha);
    const __m256 blend = _mm256_fmadd_ps (va, _mm256_sub_ps (a1, a0), a0);
    const __m128 hi = _mm256_extractf128_ps (blend, 1);
    const __m128 lo = _mm256_castps256_ps128 (blend);
    __m128 v = _mm_add_ps (lo, hi);
    v = _mm_add_ps (v, _mm_movehl_ps (v, v));
    v = _mm_add_ss (v, _mm_shuffle_ps (v, v, 1));
    return _mm_cvtss_f32 (v);
#elif defined(TTMIX_HAS_SSE2)
    __m128 a0 = _mm_setzero_ps(), a1 = _mm_setzero_ps();
    for (int i = 0; i < 32; i += 4)
    {
        const __m128 xv = _mm_loadu_ps (x + i);
        a0 = _mm_add_ps (a0, _mm_mul_ps (xv, _mm_loadu_ps (k0 + i)));
        a1 = _mm_add_ps (a1, _mm_mul_ps (xv, _mm_loadu_ps (k1 + i)));
    }
    __m128 v = _mm_add_ps (a0, _mm_mul_ps (_mm_set1_ps (alpha), _mm_sub_ps (a1, a0)));
    v = _mm_add_ps (v, _mm_movehl_ps (v, v));
    v = _mm_add_ss (v, _mm_shuffle_ps (v, v, 1));
    return _mm_cvtss_f32 (v);
#elif defined(TTMIX_HAS_NEON)
    float32x4_t a0 = vdupq_n_f32 (0.0f), a1 = vdupq_n_f32 (0.0f);
    for (int i = 0; i < 32; i += 4)
    {
        const float32x4_t xv = vld1q_f32 (x + i);
        a0 = vmlaq_f32 (a0, xv, vld1q_f32 (k0 + i));
        a1 = vmlaq_f32 (a1, xv, vld1q_f32 (k1 + i));
    }
    float32x4_t v = vmlaq_n_f32 (a0, vsubq_f32 (a1, a0), alpha);
    float32x2_t p = vadd_f32 (vget_low_f32 (v), vget_high_f32 (v));
    return vget_lane_f32 (vpadd_f32 (p, p), 0);
#else
    float s0 = 0.0f, s1 = 0.0f;
    for (int i = 0; i < 32; ++i)
    {
        s0 += x[i] * k0[i];
        s1 += x[i] * k1[i];
    }
    return s0 + alpha * (s1 - s0);
#endif
}
} // namespace ttmix::dsp::simd
