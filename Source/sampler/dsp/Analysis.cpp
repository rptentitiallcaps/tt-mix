#include "Analysis.h"
#include "Slicer.h"
#include "SoundClass.h"

#include <juce_dsp/juce_dsp.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace ttmix::sampler
{
namespace
{
    constexpr double minBpm = 70.0, maxBpm = 180.0;

    // Linear interpolation into a curve (0 outside).
    float at (const std::vector<float>& v, double i)
    {
        if (i < 0.0 || i >= (double) v.size() - 1.0)
            return 0.0f;
        const auto k = (size_t) i;
        const auto t = (float) (i - (double) k);
        return v[k] + t * (v[k + 1] - v[k]);
    }

    // Attacks by level: a 10 ms block at least 6 dB over the quietest of the 50 ms before it,
    // and not lost in the noise floor. A decaying 808 or a held chord has one.
    int countAttacks (const float* x, int64_t length, double sampleRate)
    {
        const auto block = std::max<int64_t> (16, (int64_t) (0.01 * sampleRate));
        std::vector<float> rms;
        for (int64_t pos = 0; pos + block <= length; pos += block)
        {
            double s = 0.0;
            for (int64_t i = pos; i < pos + block; ++i)
                s += (double) x[i] * x[i];
            rms.push_back ((float) std::sqrt (s / (double) block));
        }
        const float top = rms.empty() ? 0.0f : *std::max_element (rms.begin(), rms.end());
        int count = 0;
        size_t last = 0;
        for (size_t i = 0; i < rms.size(); ++i)
        {
            float before = 1.0e9f;
            for (size_t j = i >= 5 ? i - 5 : 0; j < i; ++j)
                before = std::min (before, rms[j]);
            if (i == 0)
                before = 0.0f;
            if (rms[i] > 2.0f * before && rms[i] > 0.05f * top && (count == 0 || i - last >= 5))
            {
                ++count;
                last = i;
            }
        }
        return count;
    }
}

double detectBpm (const float* x, int64_t length, double sampleRate)
{
    if (x == nullptr || sampleRate <= 0.0 || (double) length < 1.5 * sampleRate)
        return 0.0;
    const auto maxLen = (int64_t) (60.0 * sampleRate);
    auto flux = spectralFlux (x, std::min (length, maxLen));
    if (flux.size() < 32)
        return 0.0;

    // Onset curve without its slow trend, positive part only.
    const double frameRate = sampleRate / fluxHop;
    const int half = std::max (2, (int) (0.25 * frameRate));
    std::vector<float> e (flux.size(), 0.0f);
    {
        double sum = 0.0;
        std::vector<double> prefix (flux.size() + 1, 0.0);
        for (size_t i = 0; i < flux.size(); ++i)
            prefix[i + 1] = (sum += flux[i]);
        for (size_t i = 0; i < flux.size(); ++i)
        {
            const size_t a = i > (size_t) half ? i - (size_t) half : 0, b = std::min (flux.size(), i + (size_t) half + 1);
            const double mean = (prefix[b] - prefix[a]) / (double) (b - a);
            e[i] = std::max (0.0f, (float) (flux[i] - mean));
        }
    }

    // Autocorrelation of the onset curve.
    const int maxLag = (int) (60.0 * frameRate / minBpm * 4.0) + 2;
    std::vector<float> acf ((size_t) maxLag + 1, 0.0f);
    for (int lag = 1; lag <= maxLag && lag < (int) e.size(); ++lag)
    {
        double s = 0.0;
        for (size_t i = 0; i + (size_t) lag < e.size(); ++i)
            s += (double) e[i] * e[i + (size_t) lag];
        acf[(size_t) lag] = (float) (s / (double) (e.size() - (size_t) lag));
    }

    // Comb over the beat and its multiples, on a 0.05 BPM grid.
    double best = 0.0, bestScore = -1.0;
    for (double bpm = minBpm; bpm <= maxBpm; bpm += 0.05)
    {
        const double lag = 60.0 * frameRate / bpm;
        const double score = at (acf, lag) + 0.5 * at (acf, 2.0 * lag) + 0.33 * at (acf, 3.0 * lag) + 0.25 * at (acf, 4.0 * lag);
        if (score > bestScore)
        {
            bestScore = score;
            best = bpm;
        }
    }
    if (bestScore <= 0.0)
        return 0.0;

    // Keep the usual range: fast results halved, slow ones doubled.
    if (best > 160.0 && best / 2.0 >= minBpm)
        best /= 2.0;

    // A loop holds a whole number of beats: snap when the length agrees within 2 %.
    const double seconds = (double) length / sampleRate;
    const double beats = seconds * best / 60.0;
    const double whole = std::round (beats);
    if (whole >= 2.0)
    {
        const double snapped = 60.0 * whole / seconds;
        if (std::abs (snapped - best) / best < 0.02)
            best = snapped;
    }
    return best;
}

bool detectKey (const float* x, int64_t length, double sampleRate, int& tonic, bool& minor)
{
    constexpr int order = 13, size = 1 << order, step = size / 2;
    if (x == nullptr || length < size || sampleRate <= 0.0)
        return false;

    juce::dsp::FFT fft (order);
    std::vector<float> window ((size_t) size), buf ((size_t) size * 2);
    for (int i = 0; i < size; ++i)
        window[(size_t) i] = 0.5f - 0.5f * std::cos (2.0f * juce::MathConstants<float>::pi * (float) i / size);

    // Bin -> pitch class, for 65..2000 Hz (also track bass-root chroma 65..260 Hz for Relative Major/Minor).
    std::vector<int> pcOf ((size_t) size / 2 + 1, -1);
    std::vector<bool> isBassBin ((size_t) size / 2 + 1, false);
    for (int k = 1; k <= size / 2; ++k)
    {
        const double hz = k * sampleRate / size;
        if (hz >= 65.0 && hz <= 2000.0)
        {
            pcOf[(size_t) k] = ((int) std::lround (12.0 * std::log2 (hz / 440.0)) + 69) % 12;
            isBassBin[(size_t) k] = (hz <= 260.0);
        }
    }

    std::array<double, 12> chroma {}, bassChroma {};
    const int64_t end = std::min<int64_t> (length, (int64_t) (60.0 * sampleRate));
    double total = 0.0, bassTotal = 0.0, energy = 0.0;
    for (int64_t pos = 0; pos + size <= end; pos += step)
    {
        std::fill (buf.begin(), buf.end(), 0.0f);
        for (int i = 0; i < size; ++i)
        {
            buf[(size_t) i] = x[pos + i] * window[(size_t) i];
            energy += (double) x[pos + i] * x[pos + i];
        }
        fft.performFrequencyOnlyForwardTransform (buf.data(), true);
        for (int k = 1; k <= size / 2; ++k)
            if (pcOf[(size_t) k] >= 0)
            {
                const int pc = pcOf[(size_t) k];
                chroma[(size_t) pc] += buf[(size_t) k];
                total += buf[(size_t) k];
                if (isBassBin[(size_t) k])
                {
                    bassChroma[(size_t) pc] += buf[(size_t) k];
                    bassTotal += buf[(size_t) k];
                }
            }
    }
    if (total <= 0.0 || energy / (double) end < 1.0e-7)
        return false;

    static constexpr double major[] = { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 };
    static constexpr double minorP[] = { 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 };
    auto pearson = [&chroma] (const double* profile, int shift) {
        double mx = 0.0, my = 0.0;
        for (int i = 0; i < 12; ++i)
        {
            mx += chroma[(size_t) i];
            my += profile[i];
        }
        mx /= 12.0;
        my /= 12.0;
        double sxy = 0.0, sxx = 0.0, syy = 0.0;
        for (int i = 0; i < 12; ++i)
        {
            const double a = chroma[(size_t) ((i + shift) % 12)] - mx, b = profile[i] - my;
            sxy += a * b;
            sxx += a * a;
            syy += b * b;
        }
        return sxx > 0.0 ? sxy / std::sqrt (sxx * syy) : 0.0;
    };

    double best = -2.0;
    for (int t = 0; t < 12; ++t)
    {
        const double bassBonus = bassTotal > 1.0e-9 ? 0.08 * (bassChroma[(size_t) t] / bassTotal) : 0.0;
        for (int m = 0; m < 2; ++m)
        {
            const double r = pearson (m == 0 ? major : minorP, t) + bassBonus;
            if (r > best)
            {
                best = r;
                tonic = t;
                minor = m == 1;
            }
        }
    }
    return best > 0.3;
}

float detectNote (const float* x, int64_t length, double sampleRate)
{
    if (x == nullptr || sampleRate <= 0.0)
        return -1.0f;

    // Start after the loudest point plus 80 ms (or less on short files): past the click and the
    // pitch drop of an 808.
    int64_t peakAt = 0;
    float peak = 0.0f;
    const int64_t searchEnd = std::min<int64_t> (length, (int64_t) (0.5 * sampleRate));
    for (int64_t i = 0; i < searchEnd; ++i)
        if (std::abs (x[i]) > peak)
        {
            peak = std::abs (x[i]);
            peakAt = i;
        }
    if (peak < 1.0e-4f)
        return -1.0f;

    const int tauMin = std::max (2, (int) (sampleRate / 1500.0));
    const int tauMax = (int) (sampleRate / 25.0);
    const int64_t from = std::max<int64_t> (peakAt + (int64_t) (0.01 * sampleRate),
                                            std::min<int64_t> (peakAt + (int64_t) (0.08 * sampleRate), length - tauMax - 2 - 4096));
    const int w = (int) std::min<int64_t> (4096, length - from - tauMax - 2);
    if (w < tauMax / 2)
        return -1.0f;

    const float* s = x + from;
    std::vector<double> d ((size_t) tauMax + 2, 0.0);
    for (int tau = 1; tau <= tauMax + 1; ++tau)
    {
        double sum = 0.0;
        for (int i = 0; i < w; ++i)
        {
            const double diff = (double) s[i] - s[i + tau];
            sum += diff * diff;
        }
        d[(size_t) tau] = sum;
    }

    // Cumulative mean normalised difference; first dip under the threshold.
    std::vector<double> cmnd ((size_t) tauMax + 2, 1.0);
    double running = 0.0;
    for (int tau = 1; tau <= tauMax + 1; ++tau)
    {
        running += d[(size_t) tau];
        cmnd[(size_t) tau] = running > 0.0 ? d[(size_t) tau] * tau / running : 1.0;
    }
    int found = -1;
    for (int tau = tauMin; tau <= tauMax; ++tau)
        if (cmnd[(size_t) tau] < 0.15)
        {
            while (tau + 1 <= tauMax && cmnd[(size_t) tau + 1] < cmnd[(size_t) tau])
                ++tau;
            found = tau;
            break;
        }
    if (found < 0)
        return -1.0f;

    // Goertzel sub-harmonic octave-error guard (e.g. French Horn / Brass with strong 2nd harmonic):
    // Pure sines have ~0 energy at f0/2 so they never drop; real instruments with fundamental at f0/2 snap cleanly.
    if (found * 2 <= tauMax && w >= found * 2)
    {
        const int lo = std::max (tauMin, (int) std::floor (found * 1.94));
        const int hi = std::min (tauMax, (int) std::ceil (found * 2.06));
        int best2 = -1;
        double best2Val = 1.0;
        for (int t = lo; t <= hi; ++t)
            if (cmnd[(size_t) t] < best2Val)
            {
                best2Val = cmnd[(size_t) t];
                best2 = t;
            }
        if (best2 > 0 && best2Val < 0.25)
        {
            auto goertzelMag = [&] (double freqHz) {
                const double omega = 2.0 * 3.14159265358979323846 * freqHz / sampleRate;
                const double coeff = 2.0 * std::cos (omega);
                double q0 = 0.0, q1 = 0.0, q2 = 0.0;
                for (int i = 0; i < w; ++i)
                {
                    q0 = coeff * q1 - q2 + (double) s[i];
                    q2 = q1;
                    q1 = q0;
                }
                return std::sqrt (std::max (0.0, q1 * q1 + q2 * q2 - q1 * q2 * coeff));
            };
            const double m1 = goertzelMag (sampleRate / (double) found);
            const double mHalf = goertzelMag (sampleRate / (double) best2);
            if (m1 > 1.0e-9 && mHalf > 0.22 * m1)
                found = best2;
        }
    }

    // Parabolic refinement.
    double tau = found;
    const double a = cmnd[(size_t) found - 1], b = cmnd[(size_t) found], c = cmnd[(size_t) found + 1];
    const double denom = a - 2.0 * b + c;
    if (std::abs (denom) > 1.0e-12)
        tau += 0.5 * (a - c) / denom;
    const double hz = sampleRate / tau;
    return (float) (69.0 + 12.0 * std::log2 (hz / 440.0));
}

SampleInfo analyseSample (const float* x, int64_t length, double sampleRate)
{
    SampleInfo info;
    const double seconds = sampleRate > 0.0 ? (double) length / sampleRate : 0.0;
    int tonic = -1;
    bool minor = false;

    // One hit (short file, or a long 808 / chord with fewer than 4 attacks): a note if it has one.
    if (seconds < 1.5 || countAttacks (x, length, sampleRate) < 4)
    {
        info.note = detectNote (x, length, sampleRate);
        if (info.note < 0.0f && seconds >= 1.5 && detectKey (x, length, sampleRate, tonic, minor))
        {
            info.keyTonic = tonic;
            info.keyMinor = minor;
        }
        const auto features = measureSound (x, length, sampleRate, info.note);
        info.soundClass = (int) classifySound (features, info.note);
        info.levelDb = features.levelDb;
        info.bands = features.bands;
        return info;
    }

    info.bpm = detectBpm (x, length, sampleRate);
    if (detectKey (x, length, sampleRate, tonic, minor))
    {
        info.keyTonic = tonic;
        info.keyMinor = minor;
    }
    return info;
}

const char* pitchClassName (int pc)
{
    static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return pc >= 0 && pc < 12 ? names[pc] : "";
}

int semitonesToKey (int tonic, bool minor, int songTonic, bool songMinor)
{
    if (tonic < 0 || songTonic < 0)
        return 0;
    int target = songTonic;
    if (minor != songMinor)
        target = songMinor ? songTonic + 3 : songTonic - 3; // relative major / minor
    int d = ((target - tonic) % 12 + 12) % 12;
    if (d > 5)
        d -= 12;
    return d;
}
} // namespace ttmix::sampler
