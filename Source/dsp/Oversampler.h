#pragma once

#include <array>
#include <cmath>
#include <cstddef>

namespace ttmix::dsp
{
// Exact antiderivatives of tanh(x) for ADAA1/ADAA2 (shared by Saturation, AmpSim, Clipper).
namespace adaa_math
{
inline double logCosh (double x) noexcept
{
    const double a = std::abs (x);
    if (a < 0.05)
    {
        const double x2 = a * a;
        return x2 * (0.5 + x2 * (-1.0 / 12.0 + x2 * (1.0 / 45.0 - x2 * (17.0 / 2520.0))));
    }
    return a + std::log1p (std::exp (-2.0 * a)) - 0.693147180559945309417;
}

inline double dilogNeg (double z) noexcept
{
    if (z >= 0.0)
        return 0.0;
    const double omz = 1.0 - z;
    const double w = -z / omz;
    double sum = 0.0;
    double p = w;
    for (int k = 1; k <= 28; ++k)
    {
        sum += p / (double) (k * k);
        p *= w;
    }
    const double lnOmz = std::log (omz);
    return -sum - 0.5 * lnOmz * lnOmz;
}

inline double tanhF2 (double x) noexcept
{
    const double a = std::abs (x);
    if (a < 0.05)
    {
        const double x2 = x * x;
        return x * x2 * (1.0 / 6.0 + x2 * (-1.0 / 60.0 + x2 * (1.0 / 315.0 - x2 * (17.0 / 22680.0))));
    }
    const double sgn = x >= 0.0 ? 1.0 : -1.0;
    const double e = std::exp (-2.0 * a);
    static constexpr double kLn2 = 0.693147180559945309417;
    static constexpr double kPi2Over24 = 0.411233516712056609118;
    return sgn * (0.5 * a * a - a * kLn2 + 0.5 * dilogNeg (-e) + kPi2Over24);
}
} // namespace adaa_math
// Pure C++20 4x polyphase IIR half-band oversampler (HIIR / elliptic allpass cascade).
// - Zero heap allocation, zero JUCE dependency, 100% audio-thread safe.
// - Minimum-phase with 0 lookahead latency (safe for BAT1 fixed-latency & BAT2 zero-latency PadFx).
// - Stage 1 (1x <-> 2x): 12th-order elliptic half-band (6+6 allpass), tb=0.04, stopband < -148 dB.
// - Stage 2 (2x <-> 4x):  6th-order elliptic half-band (3+3 allpass), tb=0.22, stopband < -156 dB.
// - Passband ripple < 1e-14 up to 0.46*Fs (~22 kHz @ 48 kHz).
class Oversampler4x
{
public:
    void reset() noexcept
    {
        u1a.reset(); u1b.reset();
        u2a.reset(); u2b.reset();
        d2a.reset(); d2b.reset();
        d1a.reset(); d1b.reset();
    }

    // Upsample one input sample to 4x, invoke fn(double x4x) -> double on all 4 sub-samples
    // in chronological order, and downsample back to 1x.
    template <typename Fn>
    double processSample (double x, Fn&& fn) noexcept
    {
        if (! std::isfinite (x))
            x = 0.0;
        else if (x > 64.0)
            x = 64.0;
        else if (x < -64.0)
            x = -64.0;
        // 1x -> 2x
        const double m0 = u1a.process (x);
        const double m1 = u1b.process (x);

        // 2x -> 4x + nonlinear processing at 4x rate
        const double s0 = fn (u2a.process (m0));
        const double s1 = fn (u2b.process (m0));
        const double s2 = fn (u2a.process (m1));
        const double s3 = fn (u2b.process (m1));

        // 4x -> 2x (odd-phase polyphase decimation: A1(even) + A0(odd))
        const double r0 = 0.5 * (d2b.process (s0) + d2a.process (s1));
        const double r1 = 0.5 * (d2b.process (s2) + d2a.process (s3));

        // 2x -> 1x
        const double out = 0.5 * (d1b.process (r0) + d1a.process (r1));
        if (! std::isfinite (out))
        {
            reset();
            return 0.0;
        }
        return out;
    }

private:
    template <size_t N>
    struct AllpassChain
    {
        std::array<double, N> coefs {};
        std::array<double, N> x1 {};
        std::array<double, N> y1 {};

        constexpr explicit AllpassChain (std::array<double, N> c) noexcept : coefs (c) {}

        void reset() noexcept
        {
            x1.fill (0.0);
            y1.fill (0.0);
        }

        double process (double x) noexcept
        {
            for (size_t i = 0; i < N; ++i)
            {
                const double a = coefs[i];
                const double y = a * (x - y1[i]) + x1[i];
                x1[i] = x;
                y1[i] = y;
                x = y;
            }
            return x;
        }
    };

    static constexpr std::array<double, 6> kS1A {
        0.019059005558478, 0.155958248350043, 0.365053690196916,
        0.575501079791533, 0.752644747128687, 0.898063646433908
    };
    static constexpr std::array<double, 6> kS1B {
        0.073502434535902, 0.256499199755821, 0.473278984794537,
        0.668809501435719, 0.828226592995574, 0.965670159034935
    };
    static constexpr std::array<double, 3> kS2A {
        0.022274330215150, 0.197593338175805, 0.553640235519078
    };
    static constexpr std::array<double, 3> kS2B {
        0.088485560217360, 0.350442626800008, 0.825939898652648
    };

    AllpassChain<6> u1a { kS1A }, u1b { kS1B };
    AllpassChain<3> u2a { kS2A }, u2b { kS2B };
    AllpassChain<3> d2a { kS2A }, d2b { kS2B };
    AllpassChain<6> d1a { kS1A }, d1b { kS1B };
};

// Stage K1: Windowed Kaiser-Bessel Sinc Resampler (beta = 8.6, 32-tap kernel, >90 dB stopband).
// Replaces 2-point linear interpolation in Standalone / offline resampling for pristine HF preservation.
namespace kaiser_resampler
{
inline double besselI0 (double x) noexcept
{
    double sum = 1.0, term = 1.0;
    const double halfX = 0.5 * x;
    for (int k = 1; k <= 20; ++k)
    {
        term *= (halfX / (double) k);
        const double t2 = term * term;
        sum += t2;
        if (t2 < 1.0e-15 * sum)
            break;
    }
    return sum;
}

inline void resampleKaiserSinc (const float* src, int srcLen, double srcSr,
                                float* dst, int dstLen, double dstSr) noexcept
{
    if (src == nullptr || dst == nullptr || srcLen <= 0 || dstLen <= 0 || srcSr <= 0.0 || dstSr <= 0.0)
        return;

    constexpr int halfWidth = 16;
    constexpr double beta = 8.6;
    constexpr double pi = 3.14159265358979323846;
    const double invI0Beta = 1.0 / besselI0 (beta);
    const double ratio = dstSr / srcSr;
    const double cutoff = ratio < 1.0 ? ratio * 0.96 : 0.96;

    for (int i = 0; i < dstLen; ++i)
    {
        const double center = (double) i / ratio;
        const int cIdx = (int) std::floor (center);
        double acc = 0.0;
        double wSum = 0.0;
        for (int k = cIdx - halfWidth + 1; k <= cIdx + halfWidth; ++k)
        {
            if (k < 0 || k >= srcLen)
                continue;
            const double dx = center - (double) k;
            const double u = dx / (double) halfWidth;
            if (std::abs (u) >= 1.0)
                continue;
            const double win = besselI0 (beta * std::sqrt (1.0 - u * u)) * invI0Beta;
            const double arg = pi * cutoff * dx;
            const double sinc = std::abs (arg) < 1.0e-9 ? cutoff : (std::sin (arg) / (pi * dx));
            const double w = sinc * win;
            acc += (double) src[k] * w;
            wSum += w;
        }
        dst[i] = wSum > 1.0e-9 ? (float) (acc / wSum) : 0.0f;
    }
}
} // namespace kaiser_resampler
} // namespace ttmix::dsp
