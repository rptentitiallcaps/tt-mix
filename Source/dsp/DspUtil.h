#pragma once

#include "Biquad.h"
#include "FastMath.h"
#include "ModuleApi.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace ttmix::dsp
{
constexpr float kPi = 3.14159265358979f;
constexpr float kTwoPi = 6.28318530717959f;

inline float dbToGain (float db) noexcept { return fastDbToGain (db); }
inline float gainToDb (float g, float floor = -120.0f) noexcept { return g > 1.0e-6f ? fastGainToDb (g) : floor; }
inline float clampf (float v, float lo, float hi) noexcept { return std::min (hi, std::max (lo, v)); }
inline bool isOn (float v) noexcept { return v > 0.5f; }
inline int choiceIndex (float v, int count) noexcept { return std::clamp ((int) std::lround (v), 0, std::max (0, count - 1)); }

// Coefficient of a one-pole smoother reaching ~63 % in `ms`.
inline float onePoleCoef (double sampleRate, double ms) noexcept
{
    return (float) (1.0 - std::exp (-1.0 / (std::max (0.001, ms) * 0.001 * sampleRate)));
}

// One-pole parameter smoother (exponential glide).
struct Smooth
{
    float cur = 0.0f, target = 0.0f, coef = 0.001f;

    void setTime (double sampleRate, double ms) noexcept { coef = onePoleCoef (sampleRate, ms); }
    void snap (float v) noexcept { cur = target = v; }
    void set (float v) noexcept { target = v; }
    float next() noexcept { cur += coef * (target - cur); return cur; }
    // Advance n samples at once (for per-chunk updates).
    float advance (int n) noexcept
    {
        const float k = 1.0f - std::pow (1.0f - coef, (float) n);
        cur += k * (target - cur);
        return cur;
    }
};

// Peak envelope follower with separate attack / release (linear domain).
struct EnvFollower
{
    float env = 0.0f, att = 0.0f, rel = 0.0f;

    void setTimes (double sampleRate, double attackMs, double releaseMs) noexcept
    {
        att = onePoleCoef (sampleRate, attackMs);
        rel = onePoleCoef (sampleRate, releaseMs);
    }
    float process (float x) noexcept
    {
        if (! std::isfinite (x)) x = 0.0f;
        const float a = std::min (64.0f, std::abs (x));
        env += (a > env ? att : rel) * (a - env);
        if (! std::isfinite (env) || env < 1.0e-18f) env = 0.0f;
        return env;
    }
};

// Biquad in transposed direct form II, float state, double coefficients cast once.
struct Biquad
{
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    float s1 = 0, s2 = 0;

    void set (const BiquadCoeffs& c) noexcept
    {
        b0 = (float) c.b0; b1 = (float) c.b1; b2 = (float) c.b2; a1 = (float) c.a1; a2 = (float) c.a2;
    }
    void reset() noexcept { s1 = s2 = 0.0f; }
    float process (float x) noexcept
    {
        if (! std::isfinite (x)) x = 0.0f;
        const float y = b0 * x + s1;
        s1 = b1 * x - a1 * y + s2;
        s2 = b2 * x - a2 * y;
        if (! std::isfinite (s1) || ! std::isfinite (s2))
        {
            s1 = s2 = 0.0f;
            return 0.0f;
        }
        if (std::abs (s1) < 1.0e-18f) s1 = 0.0f;
        if (std::abs (s2) < 1.0e-18f) s2 = 0.0f;
        return y;
    }
};

// Topology-preserving state-variable filter (Zavalishin). Safe under fast modulation.
struct Svf
{
    float g = 0, k = 1.4142f, a1 = 0, a2 = 0, a3 = 0;
    float ic1 = 0, ic2 = 0;
    float lp = 0, bp = 0, hp = 0;

    void set (double sampleRate, double freq, double q) noexcept
    {
        const double f = std::clamp (freq, 10.0, sampleRate * 0.48);
        g = (float) std::tan (3.14159265358979 * f / sampleRate);
        k = (float) (1.0 / std::max (0.05, q));
        a1 = 1.0f / (1.0f + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
    }
    void reset() noexcept { ic1 = ic2 = 0.0f; }
    void process (float x) noexcept
    {
        if (! std::isfinite (x)) x = 0.0f;
        const float v3 = x - ic2;
        const float v1 = a1 * ic1 + a2 * v3;
        const float v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0f * v1 - ic1;
        ic2 = 2.0f * v2 - ic2;
        if (! std::isfinite (ic1) || ! std::isfinite (ic2))
        {
            ic1 = ic2 = lp = bp = hp = 0.0f;
            return;
        }
        if (std::abs (ic1) < 1.0e-18f) ic1 = 0.0f;
        if (std::abs (ic2) < 1.0e-18f) ic2 = 0.0f;
        lp = v2;
        bp = v1;
        hp = x - k * v1 - v2;
    }
};

// First-order DC blocker.
struct DcBlocker
{
    float x1 = 0, y1 = 0, r = 0.995f;
    void prepare (double sampleRate) noexcept { r = (float) std::exp (-2.0 * 3.14159265358979 * 10.0 / sampleRate); }
    void reset() noexcept { x1 = y1 = 0.0f; }
    float process (float x) noexcept
    {
        if (! std::isfinite (x)) x = 0.0f;
        const float y = x - x1 + r * y1;
        x1 = x;
        y1 = (! std::isfinite (y) || std::abs (y) < 1.0e-18f) ? 0.0f : y;
        return y1;
    }
};

// Power-of-two ring delay line with fractional (cubic Hermite) read.
class DelayLine
{
public:
    void prepare (int maxDelaySamples)
    {
        int size = 1;
        while (size < maxDelaySamples + 4)
            size <<= 1;
        buffer.assign ((size_t) size, 0.0f);
        mask = size - 1;
        write = 0;
    }
    void reset() noexcept { std::fill (buffer.begin(), buffer.end(), 0.0f); write = 0; }
    void push (float x) noexcept { buffer[(size_t) write] = std::isfinite (x) ? std::clamp (x, -64.0f, 64.0f) : 0.0f; write = (write + 1) & mask; }
    int maxDelay() const noexcept { return mask - 3; }

    // Delay of 0 returns the sample pushed last.
    float readInt (int delay) const noexcept { return buffer[(size_t) ((write - 1 - delay) & mask)]; }

    float read (float delay) const noexcept
    {
        delay = clampf (delay, 0.0f, (float) (mask - 3));
        const int d = (int) delay;
        const float t = delay - (float) d;
        const float xm1 = readInt (d - 1 < 0 ? 0 : d - 1);
        const float x0 = readInt (d);
        const float x1 = readInt (d + 1);
        const float x2 = readInt (d + 2);
        const float c1 = 0.5f * (x1 - xm1);
        const float c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
        const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
        return ((c3 * t + c2) * t + c1) * t + x0;
    }

private:
    std::vector<float> buffer { 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f };
    int mask = 7, write = 0;
};

// Note divisions for tempo sync, in beats (quarter notes).
inline constexpr const char* divisionChoices = "1/1|1/2|1/2 D|1/2 T|1/4|1/4 D|1/4 T|1/8|1/8 D|1/8 T|1/16|1/16 D|1/16 T|1/32";
inline double divisionBeats (int index) noexcept
{
    static constexpr double beats[] = { 4.0, 2.0, 3.0, 4.0 / 3.0, 1.0, 1.5, 2.0 / 3.0, 0.5, 0.75, 1.0 / 3.0,
                                        0.25, 0.375, 1.0 / 6.0, 0.125 };
    return beats[std::clamp (index, 0, 13)];
}
inline constexpr int divisionCount = 14;

// Musical scales as 12-bit masks (bit 0 = root). Indices 0..6 are permanent for backward compatibility.
inline constexpr const char* keyChoices = "C|C#|D|D#|E|F|F#|G|G#|A|A#|B";
inline constexpr const char* scaleChoices =
    "Chromatic|Major|Minor|Pentatonic Major|Pentatonic Minor|Harmonic Minor|Blues|"
    "Melodic Minor|Dorian|Phrygian|Lydian|Mixolydian|Diminished|Ngu Cung Bac";
inline constexpr int numScaleChoices = 14;

inline int scaleMask (int scale) noexcept
{
    static constexpr int masks[numScaleChoices] = {
        0xfff,                                                                       // 0 chromatic
        (1 << 0) | (1 << 2) | (1 << 4) | (1 << 5) | (1 << 7) | (1 << 9) | (1 << 11), // 1 major
        (1 << 0) | (1 << 2) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 8) | (1 << 10), // 2 natural minor
        (1 << 0) | (1 << 2) | (1 << 4) | (1 << 7) | (1 << 9),                        // 3 pentatonic major
        (1 << 0) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 10),                       // 4 pentatonic minor
        (1 << 0) | (1 << 2) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 8) | (1 << 11), // 5 harmonic minor
        (1 << 0) | (1 << 3) | (1 << 5) | (1 << 6) | (1 << 7) | (1 << 10),            // 6 blues
        (1 << 0) | (1 << 2) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 9) | (1 << 11), // 7 melodic minor
        (1 << 0) | (1 << 2) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 9) | (1 << 10), // 8 dorian
        (1 << 0) | (1 << 1) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 8) | (1 << 10), // 9 phrygian
        (1 << 0) | (1 << 2) | (1 << 4) | (1 << 6) | (1 << 7) | (1 << 9) | (1 << 11), // 10 lydian
        (1 << 0) | (1 << 2) | (1 << 4) | (1 << 5) | (1 << 7) | (1 << 9) | (1 << 10), // 11 mixolydian
        (1 << 0) | (1 << 2) | (1 << 3) | (1 << 5) | (1 << 6) | (1 << 8) | (1 << 9) | (1 << 11), // 12 diminished
        (1 << 0) | (1 << 2) | (1 << 5) | (1 << 7) | (1 << 9),                        // 13 ngu cung Bac (VN)
    };
    return masks[std::clamp (scale, 0, numScaleChoices - 1)];
}

// Returns true if scale has a standard Relative Major/Minor pair (e.g. C Major <-> A Minor).
inline bool relativeKeyScale (int key, int scale, int& outKey, int& outScale) noexcept
{
    if (scale == 1 || scale == 3) // Major / Pentatonic Major -> Minor (-3 st)
    {
        outKey = (key + 9) % 12;
        outScale = (scale == 1) ? 2 : 4;
        return true;
    }
    if (scale == 2 || scale == 4 || scale == 5 || scale == 6 || scale == 7) // Minor family -> Major (+3 st)
    {
        outKey = (key + 3) % 12;
        outScale = (scale == 4) ? 3 : 1;
        return true;
    }
    return false;
}

inline bool noteInScale (int midiNote, int key, int mask) noexcept
{
    const int pc = ((midiNote - key) % 12 + 12) % 12;
    return (mask >> pc) & 1;
}

// Nearest note of the scale to a fractional MIDI pitch.
inline int nearestScaleNote (float midi, int key, int mask) noexcept
{
    const int centre = (int) std::lround (midi);
    int best = centre;
    float bestDist = 1.0e9f;
    for (int d = -6; d <= 6; ++d)
    {
        const int n = centre + d;
        if (! noteInScale (n, key, mask))
            continue;
        const float dist = std::abs ((float) n - midi);
        if (dist < bestDist)
        {
            bestDist = dist;
            best = n;
        }
    }
    return best;
}

// Move a scale note by `steps` degrees within the scale.
inline int shiftByScaleDegrees (int note, int steps, int key, int mask) noexcept
{
    int n = note;
    const int dir = steps > 0 ? 1 : -1;
    for (int s = 0; s != steps; s += dir)
    {
        do { n += dir; } while (! noteInScale (n, key, mask));
    }
    return n;
}

inline float hzToMidi (float hz) noexcept { return 69.0f + 12.0f * std::log2 (std::max (hz, 1.0f) / 440.0f); }
inline float midiToHz (float m) noexcept { return 440.0f * std::pow (2.0f, (m - 69.0f) / 12.0f); }

// Phase in [0, 1) of a tempo-synced cycle. Free-runs from `freePhase` when the host is stopped.
struct SyncedPhase
{
    double freePhase = 0.0;

    // Returns the phase at the block start and the per-sample increment.
    void begin (const ProcessContext& ctx, double cycleBeats, double sampleRate, double& phase, double& inc) noexcept
    {
        const double bpm = ctx.bpm > 1.0 ? ctx.bpm : 120.0;
        inc = bpm / 60.0 / cycleBeats / sampleRate;
        if (ctx.playing && ctx.hasPosition)
        {
            const double p = ctx.ppqAtStart / cycleBeats;
            phase = p - std::floor (p);
        }
        else
        {
            phase = freePhase - std::floor (freePhase);
        }
    }
    void end (double phase) noexcept { freePhase = phase - std::floor (phase); }
};

// Cheap deterministic noise in [-1, 1].
struct Noise
{
    uint32_t state = 0x12345678u;
    float next() noexcept
    {
        state = state * 1664525u + 1013904223u;
        return (float) (state >> 8) * (2.0f / 16777216.0f) - 1.0f;
    }
};
} // namespace ttmix::dsp
