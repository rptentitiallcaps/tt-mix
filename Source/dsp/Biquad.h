#pragma once

#include <algorithm>
#include <cmath>
#include <complex>

namespace ttmix::dsp
{
// Second-order filter coefficients (RBJ Audio EQ Cookbook), normalised so a0 == 1.
struct BiquadCoeffs
{
    double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;

    static constexpr double pi = 3.14159265358979323846;

    static BiquadCoeffs normalise (double b0, double b1, double b2, double a0, double a1, double a2) noexcept
    {
        return { b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0 };
    }

    static double clampFreq (double sampleRate, double freq) noexcept
    {
        return std::clamp (freq, 5.0, sampleRate * 0.49);
    }

    static BiquadCoeffs peak (double sr, double freq, double q, double gainDb) noexcept
    {
        const double A = std::pow (10.0, gainDb / 40.0);
        const double w = 2.0 * pi * clampFreq (sr, freq) / sr;
        const double alpha = std::sin (w) / (2.0 * q);
        const double c = std::cos (w);
        return normalise (1.0 + alpha * A, -2.0 * c, 1.0 - alpha * A,
                          1.0 + alpha / A, -2.0 * c, 1.0 - alpha / A);
    }

    static BiquadCoeffs lowShelf (double sr, double freq, double q, double gainDb) noexcept
    {
        const double A = std::pow (10.0, gainDb / 40.0);
        const double w = 2.0 * pi * clampFreq (sr, freq) / sr;
        const double c = std::cos (w);
        const double alpha = std::sin (w) / (2.0 * q);
        const double sa = 2.0 * std::sqrt (A) * alpha;
        return normalise (A * ((A + 1.0) - (A - 1.0) * c + sa),
                          2.0 * A * ((A - 1.0) - (A + 1.0) * c),
                          A * ((A + 1.0) - (A - 1.0) * c - sa),
                          (A + 1.0) + (A - 1.0) * c + sa,
                          -2.0 * ((A - 1.0) + (A + 1.0) * c),
                          (A + 1.0) + (A - 1.0) * c - sa);
    }

    static BiquadCoeffs highShelf (double sr, double freq, double q, double gainDb) noexcept
    {
        const double A = std::pow (10.0, gainDb / 40.0);
        const double w = 2.0 * pi * clampFreq (sr, freq) / sr;
        const double c = std::cos (w);
        const double alpha = std::sin (w) / (2.0 * q);
        const double sa = 2.0 * std::sqrt (A) * alpha;
        return normalise (A * ((A + 1.0) + (A - 1.0) * c + sa),
                          -2.0 * A * ((A - 1.0) + (A + 1.0) * c),
                          A * ((A + 1.0) + (A - 1.0) * c - sa),
                          (A + 1.0) - (A - 1.0) * c + sa,
                          2.0 * ((A - 1.0) - (A + 1.0) * c),
                          (A + 1.0) - (A - 1.0) * c - sa);
    }

    static BiquadCoeffs highPass (double sr, double freq, double q) noexcept
    {
        const double w = 2.0 * pi * clampFreq (sr, freq) / sr;
        const double c = std::cos (w);
        const double alpha = std::sin (w) / (2.0 * q);
        return normalise ((1.0 + c) / 2.0, -(1.0 + c), (1.0 + c) / 2.0,
                          1.0 + alpha, -2.0 * c, 1.0 - alpha);
    }

    // Band-pass with 0 dB gain at the centre.
    static BiquadCoeffs bandPass (double sr, double freq, double q) noexcept
    {
        const double w = 2.0 * pi * clampFreq (sr, freq) / sr;
        const double alpha = std::sin (w) / (2.0 * q);
        return normalise (alpha, 0.0, -alpha, 1.0 + alpha, -2.0 * std::cos (w), 1.0 - alpha);
    }

    static BiquadCoeffs lowPass (double sr, double freq, double q) noexcept
    {
        const double w = 2.0 * pi * clampFreq (sr, freq) / sr;
        const double c = std::cos (w);
        const double alpha = std::sin (w) / (2.0 * q);
        return normalise ((1.0 - c) / 2.0, 1.0 - c, (1.0 - c) / 2.0,
                          1.0 + alpha, -2.0 * c, 1.0 - alpha);
    }

    // Linear magnitude of the response at the given frequency.
    double magnitude (double sr, double freq) const noexcept
    {
        const double w = 2.0 * pi * freq / sr;
        const std::complex<double> z1 = std::polar (1.0, -w);
        const std::complex<double> z2 = z1 * z1;
        const auto num = b0 + b1 * z1 + b2 * z2;
        const auto den = 1.0 + a1 * z1 + a2 * z2;
        return std::abs (num / den);
    }
};

// Transposed direct form II state for one channel.
struct BiquadState
{
    double z1 = 0.0, z2 = 0.0;

    inline float process (float x, const BiquadCoeffs& c) noexcept
    {
        const double y = c.b0 * x + z1;
        z1 = c.b1 * x - c.a1 * y + z2;
        z2 = c.b2 * x - c.a2 * y;
        return (float) y;
    }

    void reset() noexcept { z1 = z2 = 0.0; }
};
} // namespace ttmix::dsp
