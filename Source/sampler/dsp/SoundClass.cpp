#include "SoundClass.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace ttmix::sampler
{
namespace
{
    constexpr double pi = 3.14159265358979323846;

    // One-pole low-pass coefficient for a cutoff.
    double lowpassCoef (double hz, double sampleRate)
    {
        return 1.0 - std::exp (-2.0 * pi * hz / sampleRate);
    }

    // Two cascaded one-pole low-passes over a range of the signal.
    std::vector<float> lowpass (const float* x, int64_t from, int64_t to, double hz, double sampleRate)
    {
        std::vector<float> y ((size_t) std::max<int64_t> (0, to - from));
        const double a = lowpassCoef (hz, sampleRate);
        double s1 = 0.0, s2 = 0.0;
        for (int64_t i = from; i < to; ++i)
        {
            s1 += a * ((double) x[i] - s1);
            s2 += a * (s1 - s2);
            y[(size_t) (i - from)] = (float) s2;
        }
        return y;
    }

    double energy (const std::vector<float>& v)
    {
        double e = 0.0;
        for (float s : v)
            e += (double) s * s;
        return e;
    }

    // Frequency from zero crossings of a (low-passed) signal over a range of it.
    double zeroCrossHz (const std::vector<float>& v, size_t from, size_t to, double sampleRate)
    {
        to = std::min (to, v.size());
        if (to <= from + 2)
            return 0.0;
        int crossings = 0;
        for (size_t i = from + 1; i < to; ++i)
            if ((v[i - 1] < 0.0f) != (v[i] < 0.0f))
                ++crossings;
        return crossings * sampleRate / (2.0 * (double) (to - from));
    }
} // namespace

SoundFeatures measureSound (const float* x, int64_t length, double sampleRate, float note)
{
    SoundFeatures f;
    f.pitched = note >= 0.0f;
    if (x == nullptr || length < 16 || sampleRate <= 0.0)
        return f;
    f.seconds = (double) length / sampleRate;

    // 5 ms RMS envelope.
    const int hop = std::max (1, (int) (0.005 * sampleRate));
    std::vector<float> env;
    for (int64_t i = 0; i + hop <= length; i += hop)
    {
        double e = 0.0;
        for (int k = 0; k < hop; ++k)
            e += (double) x[i + k] * x[i + k];
        env.push_back ((float) std::sqrt (e / hop));
    }
    if (env.empty())
        return f;
    const auto peakIt = std::max_element (env.begin(), env.end());
    const float peak = *peakIt;
    if (peak < 1.0e-5f)
        return f;
    const size_t p = (size_t) (peakIt - env.begin());
    size_t onsetFrame = 0;
    while (onsetFrame < p && env[onsetFrame] < peak * 0.1f)
        ++onsetFrame;
    // Attack: to the first point near the top (a held sound peaks anywhere along its length).
    size_t nearTop = onsetFrame;
    while (nearTop < p && env[nearTop] < peak * 0.9f)
        ++nearTop;
    f.attackMs = (float) ((double) (nearTop - onsetFrame) * hop / sampleRate * 1000.0);

    size_t end = p;
    while (end < env.size() && env[end] > peak * 0.0316f) // -30 dB
        ++end;
    f.decaySeconds = (float) ((double) (end - p) * hop / sampleRate);

    const size_t s0 = p + (size_t) (0.25 * sampleRate / hop), s1 = p + (size_t) (0.5 * sampleRate / hop);
    if (s1 <= env.size())
    {
        double sum = 0.0;
        for (size_t i = s0; i < s1; ++i)
            sum += env[i];
        f.sustain = (float) (sum / (double) (s1 - s0) / peak);
    }

    // Measures over the start of the sound.
    const int64_t onset = (int64_t) onsetFrame * hop;
    const int64_t end150 = std::min (length, onset + (int64_t) (0.15 * sampleRate));
    const int64_t end300 = std::min (length, onset + (int64_t) (0.30 * sampleRate));

    {
        double ex = 0.0, ed = 0.0;
        for (int64_t i = onset + 1; i < end150; ++i)
        {
            ex += (double) x[i] * x[i];
            const double d = (double) x[i] - x[i - 1];
            ed += d * d;
        }
        if (ex > 0.0)
        {
            // For a sine of frequency w: E(diff) / E(x) = 4 sin^2 (w / 2).
            const double r = std::min (1.0, std::sqrt (ed / ex) * 0.5);
            f.brightHz = (float) (std::asin (r) * sampleRate / pi);
        }
    }
    {
        std::vector<float> all (x + onset, x + end300);
        const double total = energy (all);
        if (total > 0.0)
        {
            const auto low = lowpass (x, onset, end300, 120.0, sampleRate);
            f.lowRatio = (float) (energy (low) / total);
            const auto lp400 = lowpass (x, onset, end300, 400.0, sampleRate);
            const auto lp150 = lowpass (x, onset, end300, 150.0, sampleRate);
            std::vector<float> band (lp400.size());
            for (size_t i = 0; i < band.size(); ++i)
                band[i] = lp400[i] - lp150[i];
            f.bodyRatio = (float) (energy (band) / total);
        }
    }

    // Level and spectrum of the first 300 ms: what a combo of sounds is balanced and checked with.
    {
        const int64_t n = end300 - onset;
        const double total = n > 0 ? energy (std::vector<float> (x + onset, x + end300)) : 0.0;
        if (total > 0.0)
        {
            f.levelDb = (float) (10.0 * std::log10 (total / (double) n));
            const double cuts[numBands - 1] = { 120.0, 400.0, 1500.0, 5000.0, 10000.0 };
            double below[numBands] {};
            for (int k = 0; k < numBands - 1; ++k)
                below[k] = std::min (total, energy (lowpass (x, onset, end300, std::min (cuts[k], sampleRate * 0.45), sampleRate)));
            below[numBands - 1] = total;
            double sum = 0.0;
            for (int k = 0; k < numBands; ++k)
            {
                const double b = std::max (0.0, below[k] - (k > 0 ? below[k - 1] : 0.0));
                f.bands[(size_t) k] = (float) b;
                sum += b;
            }
            if (sum > 0.0)
                for (auto& b : f.bands)
                    b = (float) (b / sum);
        }
    }

    // Hits in the first 60 ms: 4 ms RMS every 1 ms (smooth enough to ignore the waves of a low
    // tone), a new hit when it rises well above the dip after the previous one.
    {
        const int h = std::max (1, (int) (0.001 * sampleRate)), w = 4 * h;
        const int64_t to = std::min (length, onset + (int64_t) (0.06 * sampleRate));
        std::vector<float> e1;
        for (int64_t i = std::max<int64_t> (0, onset - 2 * h); i + w <= to; i += h)
        {
            double e = 0.0;
            for (int k = 0; k < w; ++k)
                e += (double) x[i + k] * x[i + k];
            e1.push_back ((float) std::sqrt (e / w));
        }
        const float top = e1.empty() ? 0.0f : *std::max_element (e1.begin(), e1.end());
        int hits = 0;
        float lastPeak = 0.0f, dip = 0.0f;
        bool rising = false;
        for (float v : e1)
        {
            if (! rising)
            {
                dip = std::min (dip, v);
                if (v > top * 0.3f && (hits == 0 || (v > dip * 2.5f && dip < lastPeak * 0.5f)))
                {
                    ++hits;
                    rising = true;
                    lastPeak = v;
                }
            }
            else if (v >= lastPeak)
                lastPeak = v;
            else if (v < lastPeak * 0.6f)
            {
                rising = false;
                dip = v;
            }
        }
        f.earlyHits = hits;
    }

    // Pitch fall of the low part (kicks: ~150 Hz down to ~50 Hz in 100 ms).
    {
        const int64_t to = std::min (length, onset + (int64_t) (0.15 * sampleRate));
        const auto low = lowpass (x, onset, to, 300.0, sampleRate);
        const double a = zeroCrossHz (low, (size_t) (0.005 * sampleRate), (size_t) (0.03 * sampleRate), sampleRate);
        const double b = zeroCrossHz (low, (size_t) (0.06 * sampleRate), (size_t) (0.15 * sampleRate), sampleRate);
        if (a > 20.0 && b > 20.0)
            f.pitchDropSemis = (float) (12.0 * std::log2 (a / b));
    }
    return f;
}

Tag classifySound (const SoundFeatures& f, float note)
{
    if (f.seconds <= 0.0 || f.decaySeconds <= 0.0f)
        return Tag::Other;

    // A short low boom whose pitch falls: kick (never high-frequency hats with sub rumble).
    if (f.pitchDropSemis > 7.0f && f.decaySeconds < 0.6f && f.brightHz < 1400.0f
        && (f.lowRatio > 0.25f || (note >= 0.0f && note < 45.0f)))
        return Tag::Kick;

    // Mostly under 120 Hz and genuinely dark (< 1400 Hz): kick, 808 or bass.
    if (f.lowRatio > 0.45f && f.brightHz < 1400.0f)
    {
        if (f.decaySeconds < 0.6f || (f.pitchDropSemis > 7.0f && f.decaySeconds < 1.0f))
            return Tag::Kick;
        return f.sustain > 0.5f && f.attackMs > 15.0f ? Tag::Bass : Tag::Bass808;
    }

    // Noisy hits with a snare body (the analysis may still hear a pitch in the body).
    if (f.bodyRatio > 0.10f && f.brightHz > 1900.0f && f.decaySeconds < 0.7f)
        return f.earlyHits >= 3 ? Tag::Clap : Tag::Snare;

    if (! f.pitched)
    {
        if (f.attackMs > 250.0f)
            return Tag::Fx;     // swells in: risers, sweeps
        if (f.earlyHits >= 3 && f.decaySeconds < 1.0f && f.lowRatio < 0.35f)
            return Tag::Clap;
        if (f.brightHz > 4500.0f || (f.brightHz > 1800.0f && f.bodyRatio < 0.12f && f.decaySeconds < 0.5f))
            return f.decaySeconds < 0.15f ? Tag::Hat : (f.decaySeconds < 0.9f ? Tag::OpenHat : Tag::Cymbal);
        if (f.decaySeconds > 1.2f)
            return Tag::Fx;
        return Tag::Perc;
    }

    // Tonal.
    if (note < 48.0f && f.decaySeconds > 0.3f)
        return f.sustain > 0.5f ? Tag::Bass : Tag::Bass808;
    if (f.decaySeconds < 0.2f)
        return Tag::Perc;
    if (f.attackMs > 60.0f)
        return Tag::Atmos;      // slow swell: pads, bowed strings
    if (f.sustain > 0.6f)
        return Tag::Synth;      // held at one level: organ, synth
    if (f.decaySeconds < 1.0f)
        return Tag::Pluck;
    if (f.brightHz > 2000.0f)
        return Tag::Bell;
    if (f.attackMs < 12.0f && f.sustain < 0.45f && f.brightHz >= 900.0f)
        return Tag::Guitar;
    return Tag::Keys;
}

Tag combineTags (Tag fromName, Tag fromSound, double seconds)
{
    if (fromSound == Tag::Other)
        return fromName;
    if (fromName == Tag::Other)
        return fromSound;
    // A drum by name that rings on with a pitch for over a second is an instrument (or bass).
    if (isDrum (fromName) && isPitched (fromSound) && fromSound != Tag::Bass808 && seconds > 1.0)
        return fromSound;
    // KEYS (or a chord) says little: the sound tells which instrument.
    if (fromName == Tag::Keys && isInstrument (fromSound))
        return fromSound;
    return fromName;
}
} // namespace ttmix::sampler
