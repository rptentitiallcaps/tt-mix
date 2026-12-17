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

    // Vicanek matched peaking filter: avoids frequency cramping near Nyquist.
    static BiquadCoeffs peakMatched (double sr, double freq, double q, double gainDb) noexcept
    {
        if (std::abs (gainDb) < 1.0e-5)
            return {};
        const double G = std::pow (10.0, gainDb / 20.0);
        const double f0 = clampFreq (sr, freq);
        const double w0 = 2.0 * pi * f0 / sr;
        const double qEff = std::max (0.1, q);
        const double d = 1.0 / (2.0 * qEff * std::sqrt (G));
        const double expDw = std::exp (-d * w0);
        const double a1 = d <= 1.0 ? -2.0 * expDw * std::cos (std::sqrt (std::max (0.0, 1.0 - d * d)) * w0)
                                   : -2.0 * expDw * std::cosh (std::sqrt (std::max (0.0, d * d - 1.0)) * w0);
        const double a2 = std::exp (-2.0 * d * w0);

        const double A0 = (1.0 + a1 + a2) * (1.0 + a1 + a2);
        const double A1 = (1.0 - a1 + a2) * (1.0 - a1 + a2);
        const double A2 = -4.0 * a2;

        const double s = std::sin (0.5 * w0);
        const double phi1 = s * s;
        const double phi0 = 1.0 - phi1;
        const double phi2 = 4.0 * phi0 * phi1;
        if (phi2 < 1.0e-12)
            return peak (sr, freq, q, gainDb);

        const double B0 = A0;
        const double B1 = A1;
        const double B2 = (G * G * (A0 * phi0 + A1 * phi1 + A2 * phi2) - B0 * phi0 - B1 * phi1) / phi2;

        const double s0 = std::sqrt (std::max (0.0, B0));
        const double s1 = std::sqrt (std::max (0.0, B1));
        const double W = 0.5 * (s0 + s1);
        const double b1 = 0.5 * (s0 - s1);
        const double disc = std::max (0.0, W * W + B2);
        const double b0 = 0.5 * (W + std::sqrt (disc));
        const double b2 = W - b0;
        return { b0, b1, b2, a1, a2 };
    }

    // Vicanek matched high-shelf: stays smooth up to & above Nyquist (works for 2.5..40 kHz Air EQ too).
    static BiquadCoeffs highShelfMatched (double sr, double freq, double q, double gainDb) noexcept
    {
        if (std::abs (gainDb) < 1.0e-5)
            return {};
        const double G = std::pow (10.0, gainDb / 20.0);
        const double fc = std::max (20.0, freq);
        const double fPole = clampFreq (sr, fc);
        const double wPole = 2.0 * pi * fPole / sr;
        const double d = 1.0 / (2.0 * std::max (0.25, q));
        const double expDw = std::exp (-d * wPole);
        const double a1 = d <= 1.0 ? -2.0 * expDw * std::cos (std::sqrt (std::max (0.0, 1.0 - d * d)) * wPole)
                                   : -2.0 * expDw * std::cosh (std::sqrt (std::max (0.0, d * d - 1.0)) * wPole);
        const double a2 = std::exp (-2.0 * d * wPole);

        const double A0 = (1.0 + a1 + a2) * (1.0 + a1 + a2);
        const double A1 = (1.0 - a1 + a2) * (1.0 - a1 + a2);
        const double A2 = -4.0 * a2;

        const double fNyq = sr * 0.5;
        const double rNyq = fNyq / fc;
        const double rNyq4 = rNyq * rNyq * rNyq * rNyq;
        const double gNyq2 = (1.0 + G * G * rNyq4) / (1.0 + rNyq4);

        const double fMid = std::min (fc, sr * 0.35);
        const double wMid = 2.0 * pi * fMid / sr;
        const double rMid = fMid / fc;
        const double rMid4 = rMid * rMid * rMid * rMid;
        const double gMid2 = (1.0 + G * G * rMid4) / (1.0 + rMid4);

        const double s = std::sin (0.5 * wMid);
        const double phi1 = s * s;
        const double phi0 = 1.0 - phi1;
        const double phi2 = 4.0 * phi0 * phi1;
        if (phi2 < 1.0e-12)
            return highShelf (sr, freq, q, gainDb);

        const double B0 = A0;
        const double B1 = A1 * gNyq2;
        const double B2 = (gMid2 * (A0 * phi0 + A1 * phi1 + A2 * phi2) - B0 * phi0 - B1 * phi1) / phi2;

        const double s0 = std::sqrt (std::max (0.0, B0));
        const double s1 = std::sqrt (std::max (0.0, B1));
        const double W = 0.5 * (s0 + s1);
        const double b1 = 0.5 * (s0 - s1);
        const double disc = std::max (0.0, W * W + B2);
        const double b0 = 0.5 * (W + std::sqrt (disc));
        const double b2 = W - b0;
        return { b0, b1, b2, a1, a2 };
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
        if (! std::isfinite (x))
            x = 0.0f;
        const double y = c.b0 * x + z1;
        z1 = c.b1 * x - c.a1 * y + z2;
        z2 = c.b2 * x - c.a2 * y;
        if (! std::isfinite (z1) || ! std::isfinite (z2))
        {
            z1 = 0.0;
            z2 = 0.0;
            return 0.0f;
        }
        if (std::abs (z1) < 1.0e-18) z1 = 0.0;
        if (std::abs (z2) < 1.0e-18) z2 = 0.0;
        return (float) y;
    }

    void reset() noexcept { z1 = z2 = 0.0; }
};
} // namespace ttmix::dsp
