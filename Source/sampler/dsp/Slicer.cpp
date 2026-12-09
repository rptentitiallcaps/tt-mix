#include "Slicer.h"

#include <juce_dsp/juce_dsp.h>

#include <algorithm>
#include <cmath>

namespace ttmix::sampler
{
namespace
{
    constexpr int fftOrder = 10;
    constexpr int fftSize = 1 << fftOrder;
    constexpr int hop = fluxHop;

    // Last zero crossing at or before `position` (within maxDistance), else minimum-amplitude sample.
    int64_t zeroCrossingBefore (const float* x, int64_t length, int64_t position, int maxDistance)
    {
        position = std::clamp<int64_t> (position, 0, length - 1);
        int64_t minPos = position;
        float minAmp = std::abs (x[position]);
        for (int64_t i = position; i > 0 && position - i <= maxDistance; --i)
        {
            if ((x[i - 1] <= 0.0f && x[i] > 0.0f) || (x[i - 1] >= 0.0f && x[i] < 0.0f))
                return std::abs (x[i - 1]) < std::abs (x[i]) ? (i - 1) : i;
            const float a = std::abs (x[i]);
            if (a < minAmp)
            {
                minAmp = a;
                minPos = i;
            }
        }
        return minPos;
    }

    // Moves a rough onset (from the STFT frame) to where the level actually jumps. Measured on
    // the first difference (a gentle high-pass), so the slow wave of a kick or bass under a hat
    // does not look like an attack.
    int64_t refineOnset (const float* x, int64_t length, int64_t estimate)
    {
        constexpr int block = 64, step = 32;
        const int64_t from = std::max<int64_t> (0, estimate - fftSize);
        const int64_t to = std::min<int64_t> (length, estimate + fftSize / 2);
        const int n = (int) ((to - from - block) / step);
        if (n < 2)
            return estimate;

        std::vector<float> energy ((size_t) n);
        for (int j = 0; j < n; ++j)
        {
            float e = 0.0f;
            const int64_t start = from + (int64_t) j * step;
            for (int64_t i = std::max<int64_t> (1, start); i < start + block; ++i)
            {
                const float d = x[i] - x[i - 1];
                e += d * d;
            }
            energy[(size_t) j] = std::sqrt (e / block);
        }

        float maxRise = 0.0f;
        for (int j = 1; j < n; ++j)
            maxRise = std::max (maxRise, energy[(size_t) j] - energy[(size_t) j - 1]);
        if (maxRise <= 1.0e-6f)
            return estimate;
        for (int j = 1; j < n; ++j)
            if (energy[(size_t) j] - energy[(size_t) j - 1] >= 0.5f * maxRise)
                return from + (int64_t) j * step + block / 2;
        return estimate;
    }
}

std::vector<float> spectralFlux (const float* x, int64_t length)
{
    if (x == nullptr || length < fftSize)
        return {};
    const int numFrames = (int) ((length - fftSize) / hop) + 1;
    juce::dsp::FFT fft (fftOrder);
    std::vector<float> window ((size_t) fftSize), buf ((size_t) fftSize * 2), prev ((size_t) fftSize / 2 + 1, 0.0f);
    for (int i = 0; i < fftSize; ++i)
        window[(size_t) i] = 0.5f - 0.5f * std::cos (2.0f * juce::MathConstants<float>::pi * (float) i / fftSize);

    std::vector<float> flux ((size_t) numFrames, 0.0f);
    for (int f = 0; f < numFrames; ++f)
    {
        const float* src = x + (int64_t) f * hop;
        // Remove local DC offset so DC-biased signals never cause false spectral leakage transients.
        double dcSum = 0.0;
        for (int i = 0; i < fftSize; ++i)
            dcSum += src[i];
        const float dc = (float) (dcSum / (double) fftSize);

        std::fill (buf.begin(), buf.end(), 0.0f);
        for (int i = 0; i < fftSize; ++i)
            buf[(size_t) i] = (src[i] - dc) * window[(size_t) i];
        fft.performFrequencyOnlyForwardTransform (buf.data(), true);
        float sum = 0.0f;
        const float invHalf = 1.0f / (float) (fftSize / 2);
        for (int k = 1; k <= fftSize / 2; ++k)
        {
            const float m = std::log1p (100.0f * buf[(size_t) k]);
            if (f > 0)
            {
                // High-Frequency Content (HFC) weighting sharpens drum/pluck attacks over sub-bass.
                const float hfcW = 1.0f + 0.5f * ((float) k * invHalf);
                sum += std::max (0.0f, m - prev[(size_t) k]) * hfcW;
            }
            prev[(size_t) k] = m;
        }
        flux[(size_t) f] = sum;
    }
    return flux;
}

std::vector<int64_t> detectTransients (const float* x, int64_t length, double sampleRate, float sensitivity,
                                       double minGapMs)
{
    std::vector<int64_t> result { 0 };
    if (x == nullptr || length < fftSize * 2 || sampleRate <= 0.0)
        return result;

    sensitivity = std::clamp (sensitivity, 0.0f, 1.0f);
    const int numFrames = (int) ((length - fftSize) / hop) + 1;

    // Spectral flux: how much louder each frequency got since the previous frame.
    const auto flux = spectralFlux (x, length);
    if ((int) flux.size() != numFrames)
        return result;

    double mean = 0.0;
    for (auto v : flux)
        mean += v;
    mean /= numFrames;

    // Adaptive threshold: moving median of ~0.1 s on each side.
    const int half = std::max (3, (int) std::lround (0.1 * sampleRate / hop));
    const float factor = 1.2f + 2.3f * (1.0f - sensitivity);
    const float offset = std::max (0.15f, (float) mean * (0.05f + 0.9f * (1.0f - sensitivity)));
    std::vector<float> scratch;
    const auto minGap = (int64_t) (minGapMs * 0.001 * sampleRate);

    struct Hit { int64_t pos; float strength; };
    std::vector<Hit> hits;
    for (int f = 1; f < numFrames - 1; ++f)
    {
        const float v = flux[(size_t) f];
        bool isPeak = true;
        for (int d = -2; d <= 2 && isPeak; ++d)
        {
            const int g = f + d;
            if (d != 0 && g >= 0 && g < numFrames && (d < 0 ? flux[(size_t) g] > v : flux[(size_t) g] >= v))
                isPeak = false;
        }
        if (! isPeak)
            continue;

        scratch.assign (flux.begin() + std::max (0, f - half), flux.begin() + std::min (numFrames, f + half + 1));
        auto mid = scratch.begin() + (std::ptrdiff_t) (scratch.size() / 2);
        std::nth_element (scratch.begin(), mid, scratch.end());
        if (v <= *mid * factor + offset)
            continue;

        // Frame f differs from f - 1 by the newest hop at the window's far end, weighted by
        // the window: the change is centred around 3/4 of the window.
        const int64_t estimate = (int64_t) f * hop + fftSize * 3 / 4 - hop;
        int64_t pos = refineOnset (x, length, estimate);
        pos = zeroCrossingBefore (x, length, pos, (int) (0.006 * sampleRate));

        if (! hits.empty() && pos - hits.back().pos < minGap)
        {
            if (v > hits.back().strength)
                hits.back() = { pos, v };
            continue;
        }
        hits.push_back ({ pos, v });
    }

    for (auto& h : hits)
        result.push_back (h.pos);
    tidySlices (result, length, minGap);
    return result;
}

std::vector<int64_t> gridSlices (int64_t length, double sampleRate, double bpm, int division)
{
    std::vector<int64_t> result;
    if (length <= 0 || sampleRate <= 0.0 || bpm <= 0.0 || division <= 0)
        return { 0 };
    const double step = sampleRate * 60.0 / bpm * 4.0 / division;
    for (int k = 0; (double) k * step < (double) length; ++k)
        result.push_back ((int64_t) std::llround ((double) k * step));
    tidySlices (result, length, 1);
    return result;
}

std::vector<int64_t> equalSlices (int64_t length, int count)
{
    std::vector<int64_t> result;
    count = std::max (1, count);
    for (int k = 0; k < count; ++k)
        result.push_back (length * k / count);
    tidySlices (result, length, 1);
    return result;
}

int64_t snapToZeroCrossing (const float* x, int64_t length, int64_t position, int maxDistance)
{
    if (x == nullptr || length < 2)
        return position;
    position = std::clamp<int64_t> (position, 1, length - 1);
    auto crosses = [x] (int64_t i) {
        return (x[i - 1] <= 0.0f && x[i] > 0.0f) || (x[i - 1] >= 0.0f && x[i] < 0.0f);
    };
    for (int d = 0; d <= maxDistance; ++d)
    {
        if (position - d >= 1 && crosses (position - d))
            return position - d;
        if (position + d < length && crosses (position + d))
            return position + d;
    }
    return position;
}

double guessLoopBpm (double lengthSeconds, double hostBpm)
{
    if (lengthSeconds <= 0.0)
        return hostBpm > 0.0 ? hostBpm : 120.0;

    double best = 0.0, bestScore = 1.0e9;
    for (int beats = 1; beats <= 128; beats *= 2)
    {
        const double bpm = 60.0 * beats / lengthSeconds;
        double score;
        if (bpm < 70.0)
            score = 1000.0 + (70.0 - bpm);
        else if (bpm > 180.0)
            score = 1000.0 + (bpm - 180.0);
        else if (hostBpm > 0.0)
            score = std::min ({ std::abs (bpm - hostBpm), std::abs (bpm - hostBpm * 0.5), std::abs (bpm - hostBpm * 2.0) });
        else
            score = std::abs (bpm - 110.0);
        if (score < bestScore)
        {
            bestScore = score;
            best = bpm;
        }
    }
    return best;
}

std::vector<SliceNote> sliceNotes (const std::vector<int64_t>& starts, int64_t length, double sampleRate,
                                   double bpm, int firstNote, int maxSlices)
{
    std::vector<SliceNote> notes;
    if (sampleRate <= 0.0 || bpm <= 0.0)
        return notes;
    const double beatsPerFrame = bpm / 60.0 / sampleRate;
    const int n = std::min ((int) starts.size(), maxSlices);
    for (int i = 0; i < n; ++i)
    {
        const int64_t end = i + 1 < (int) starts.size() ? starts[(size_t) i + 1] : length;
        SliceNote s;
        s.note = (firstNote + i) % 128;
        s.startBeat = (double) starts[(size_t) i] * beatsPerFrame;
        s.lengthBeats = std::max (0.0, (double) (end - starts[(size_t) i]) * beatsPerFrame);
        notes.push_back (s);
    }
    return notes;
}

void tidySlices (std::vector<int64_t>& starts, int64_t length, int64_t minFrames)
{
    starts.erase (std::remove_if (starts.begin(), starts.end(), [length] (int64_t p) { return p < 0 || p >= length; }),
                  starts.end());
    starts.push_back (0);
    std::sort (starts.begin(), starts.end());
    starts.erase (std::unique (starts.begin(), starts.end()), starts.end());

    std::vector<int64_t> kept;
    for (auto p : starts)
        if (kept.empty() || p - kept.back() >= std::max<int64_t> (1, minFrames))
            kept.push_back (p);
    starts.swap (kept);
}
} // namespace ttmix::sampler
