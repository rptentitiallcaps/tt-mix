#include "VocalPitchEditor.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace ttmix::dsp
{
namespace
{
constexpr float kPi = 3.14159265358979323846f;

bool noteInScale (int pc, int tonic, VocalPitchEditor::Scale scale) noexcept
{
    const int rel = ((pc - tonic) % 12 + 12) % 12;
    switch (scale)
    {
        case VocalPitchEditor::Scale::Chromatic:  return true;
        case VocalPitchEditor::Scale::Major:      return rel == 0 || rel == 2 || rel == 4 || rel == 5 || rel == 7 || rel == 9 || rel == 11;
        case VocalPitchEditor::Scale::Minor:      return rel == 0 || rel == 2 || rel == 3 || rel == 5 || rel == 7 || rel == 8 || rel == 10;
        case VocalPitchEditor::Scale::Pentatonic: return rel == 0 || rel == 2 || rel == 4 || rel == 7 || rel == 9;
    }
    return true;
}

float nearestScaleMidi (float midi, int tonic, VocalPitchEditor::Scale scale) noexcept
{
    const int base = (int) std::lround (midi);
    float best = (float) base;
    float bestDist = 100.0f;
    for (int d = -6; d <= 6; ++d)
    {
        const int cand = base + d;
        if (noteInScale (cand, tonic, scale))
        {
            const float dist = std::abs ((float) cand - midi);
            if (dist < bestDist)
            {
                bestDist = dist;
                best = (float) cand;
            }
        }
    }
    return best;
}
} // namespace

float VocalPitchEditor::hzToMidi (float hz) noexcept
{
    return hz > 1.0f ? 69.0f + 12.0f * std::log2 (hz / 440.0f) : 0.0f;
}

float VocalPitchEditor::midiToHz (float midi) noexcept
{
    return 440.0f * std::pow (2.0f, (midi - 69.0f) / 12.0f);
}

float VocalPitchEditor::estimateYinF0 (const float* x, int winSize, double sampleRate, float& voicingOut) noexcept
{
    const int maxTau = std::min (winSize / 2, (int) (sampleRate / 65.0));
    const int minTau = std::max (2, (int) (sampleRate / 1100.0));
    if (maxTau <= minTau + 2)
    {
        voicingOut = 0.0f;
        return 0.0f;
    }

    std::vector<float> diff ((size_t) maxTau, 0.0f);
    for (int tau = 1; tau < maxTau; ++tau)
    {
        double sum = 0.0;
        const int len = winSize - maxTau;
        for (int i = 0; i < len; ++i)
        {
            const double d = (double) x[i] - (double) x[i + tau];
            sum += d * d;
        }
        diff[(size_t) tau] = (float) sum;
    }

    // Cumulative mean normalized difference (CMNDF).
    std::vector<float> cmndf ((size_t) maxTau, 1.0f);
    double running = 0.0;
    for (int tau = 1; tau < maxTau; ++tau)
    {
        running += diff[(size_t) tau];
        cmndf[(size_t) tau] = running > 1.0e-12 ? (float) (diff[(size_t) tau] * tau / running) : 1.0f;
    }

    // First local minimum below YIN threshold (0.18), else global minimum in range.
    int bestTau = -1;
    float bestVal = 1.0f;
    for (int tau = minTau; tau < maxTau - 1; ++tau)
    {
        const float v = cmndf[(size_t) tau];
        if (v < 0.18f && v <= cmndf[(size_t) (tau - 1)] && v <= cmndf[(size_t) (tau + 1)])
        {
            bestTau = tau;
            bestVal = v;
            break;
        }
        if (v < bestVal)
        {
            bestVal = v;
            bestTau = tau;
        }
    }

    voicingOut = std::clamp (1.0f - bestVal, 0.0f, 1.0f);
    if (bestTau < minTau || bestVal > 0.35f)
        return 0.0f;

    // Parabolic interpolation around bestTau.
    float refinedTau = (float) bestTau;
    if (bestTau > minTau && bestTau < maxTau - 1)
    {
        const float s0 = cmndf[(size_t) (bestTau - 1)];
        const float s1 = cmndf[(size_t) bestTau];
        const float s2 = cmndf[(size_t) (bestTau + 1)];
        const float denom = 2.0f * (2.0f * s1 - s2 - s0);
        if (std::abs (denom) > 1.0e-6f)
            refinedTau += std::clamp ((s2 - s0) / denom, -0.5f, 0.5f);
    }

    return (float) (sampleRate / std::max (1.0f, refinedTau));
}

void VocalPitchEditor::analyze (const float* monoAudio, int numSamples, double sampleRate)
{
    sr = sampleRate;
    hopSize = std::max (128, (int) std::lround (sr * 0.00533)); // ~5.3 ms hop
    windowSize = std::max (512, (int) std::lround (sr * 0.025)); // ~25 ms window
    source.assign (monoAudio, monoAudio + std::max (0, numSamples));
    frames.clear();
    blobs.clear();

    if (numSamples < windowSize)
        return;

    // Step 1: Frame-by-frame YIN + Voiced / Unvoiced / Sibilance analysis.
    for (int pos = 0; pos + windowSize <= numSamples; pos += hopSize)
    {
        PitchFrame f;
        f.sampleCenter = pos + windowSize / 2;

        double sq = 0.0;
        int zc = 0;
        for (int i = 0; i < windowSize; ++i)
        {
            const float x = source[(size_t) (pos + i)];
            sq += (double) x * (double) x;
            if (i > 0 && ((x >= 0.0f) != (source[(size_t) (pos + i - 1)] >= 0.0f)))
                ++zc;
        }
        const float rms = (float) std::sqrt (sq / (double) windowSize);
        f.rmsDb = 20.0f * std::log10 (std::max (rms, 1.0e-6f));
        f.zcr = (float) zc / (float) windowSize;

        if (f.rmsDb > -48.0f)
        {
            f.f0Hz = estimateYinF0 (source.data() + pos, windowSize, sr, f.voicingProb);
            f.sibilant = (f.zcr > 0.22f && f.voicingProb < 0.50f);
            f.voiced = (f.f0Hz > 0.0f && ! f.sibilant && f.voicingProb >= 0.65f);
            if (f.voiced)
                f.midiNote = hzToMidi (f.f0Hz);
        }
        frames.push_back (f);
    }

    // Step 2: Segment contiguous voiced frames into NoteBlobs.
    const int minBlobFrames = std::max (3, (int) std::lround (0.035 * sr / hopSize)); // >= 35 ms
    int nextId = 1;
    int i = 0;
    while (i < (int) frames.size())
    {
        if (! frames[(size_t) i].voiced)
        {
            ++i;
            continue;
        }
        const int startF = i;
        float refMidi = frames[(size_t) i].midiNote;
        ++i;
        while (i < (int) frames.size() && frames[(size_t) i].voiced)
        {
            const float cur = frames[(size_t) i].midiNote;
            if (std::abs (cur - refMidi) > 0.70f)
                break;
            refMidi = 0.85f * refMidi + 0.15f * cur;
            ++i;
        }
        const int endF = i - 1;
        if (endF - startF + 1 >= minBlobFrames)
        {
            std::vector<float> pitches;
            pitches.reserve ((size_t) (endF - startF + 1));
            for (int k = startF; k <= endF; ++k)
                pitches.push_back (frames[(size_t) k].midiNote);
            std::nth_element (pitches.begin(), pitches.begin() + pitches.size() / 2, pitches.end());
            const float med = pitches[pitches.size() / 2];

            NoteBlob b;
            b.id = nextId++;
            b.firstFrame = startF;
            b.lastFrame = endF;
            b.startSample = std::max (0, frames[(size_t) startF].sampleCenter - hopSize);
            b.endSample = std::min (numSamples, frames[(size_t) endF].sampleCenter + hopSize);
            b.medianMidi = med;
            b.targetMidi = std::round (med);
            blobs.push_back (b);
        }
    }
}

void VocalPitchEditor::snapAllToScale (int keyTonic, Scale scale) noexcept
{
    for (auto& b : blobs)
        b.targetMidi = nearestScaleMidi (b.medianMidi, keyTonic, scale);
}

std::vector<int> VocalPitchEditor::findPitchMarks (const float* x, int start, int end,
                                                   const std::vector<PitchFrame>& fr, int hop, double sampleRate)
{
    std::vector<int> marks;
    int pos = start;
    while (pos < end)
    {
        const int fi = std::clamp (pos / std::max (1, hop), 0, (int) fr.size() - 1);
        const float f0 = fr[(size_t) fi].f0Hz > 40.0f ? fr[(size_t) fi].f0Hz : 200.0f;
        const int period = std::max (16, (int) std::lround (sampleRate / f0));

        const int searchLo = std::max (start, pos - period / 4);
        const int searchHi = std::min (end - 1, pos + period / 4);
        int bestIdx = pos;
        float bestVal = -1.0f;
        for (int k = searchLo; k <= searchHi; ++k)
        {
            const float a = std::abs (x[k]);
            if (a > bestVal)
            {
                bestVal = a;
                bestIdx = k;
            }
        }
        marks.push_back (bestIdx);
        pos = bestIdx + period;
    }
    return marks;
}

void VocalPitchEditor::render (std::vector<float>& output) const
{
    // Start with an exact copy of the dry vocal so all Unvoiced & Sibilant regions stay 100% untouched.
    output = source;
    if (source.empty() || blobs.empty() || frames.empty())
        return;

    const int nTotal = (int) source.size();
    const int fadeSamples = std::max (32, (int) std::lround (sr * 0.008)); // 8 ms smooth crossfade

    for (const auto& b : blobs)
    {
        const float shiftSemis = (b.targetMidi - b.medianMidi) * std::clamp (b.pitchCenter, 0.0f, 1.0f);
        const bool needsPitch = std::abs (shiftSemis) > 0.01f || std::abs (b.vibratoScale - 1.0f) > 0.01f || b.pitchDrift > 0.01f;
        const float blobGain = std::pow (10.0f, b.gainDb / 20.0f);

        if (! needsPitch)
        {
            if (std::abs (b.gainDb) > 0.01f)
            {
                for (int i = b.startSample; i < b.endSample && i < nTotal; ++i)
                {
                    float w = 1.0f;
                    if (i - b.startSample < fadeSamples)
                        w = (float) (i - b.startSample) / (float) fadeSamples;
                    else if (b.endSample - 1 - i < fadeSamples)
                        w = (float) (b.endSample - 1 - i) / (float) fadeSamples;
                    output[(size_t) i] = source[(size_t) i] * (1.0f + (blobGain - 1.0f) * w);
                }
            }
            continue;
        }

        const int len = b.endSample - b.startSample;
        if (len <= 64)
            continue;

        const auto srcMarks = findPitchMarks (source.data(), b.startSample, b.endSample, frames, hopSize, sr);
        if (srcMarks.size() < 3)
            continue;

        std::vector<float> synth ((size_t) len, 0.0f);
        std::vector<float> norm ((size_t) len, 0.0f);

        // TD-PSOLA synthesis over the blob's sample range.
        double synPos = (double) b.startSample;
        while (synPos < (double) b.endSample)
        {
            const int curSample = (int) std::lround (synPos);
            const int fi = std::clamp (curSample / std::max (1, hopSize), 0, (int) frames.size() - 1);
            const float origMidi = frames[(size_t) fi].voiced ? frames[(size_t) fi].midiNote : b.medianMidi;

            // Separate vibrato/deviation from median and scale it cleanly (preserves Vietnamese luyen lay).
            const float dev = (origMidi - b.medianMidi) * std::clamp (b.vibratoScale, 0.0f, 2.0f) * (1.0f - 0.5f * b.pitchDrift);
            const float targetMidi = b.medianMidi + shiftSemis + dev;
            const float targetF0 = std::clamp (midiToHz (targetMidi), 55.0f, 1200.0f);
            const double targetPeriod = sr / (double) targetF0;

            // Find nearest source pitch mark to synPos.
            auto it = std::lower_bound (srcMarks.begin(), srcMarks.end(), curSample);
            int mIdx = (int) std::distance (srcMarks.begin(), it);
            mIdx = std::clamp (mIdx, 1, (int) srcMarks.size() - 2);
            const int m = srcMarks[(size_t) mIdx];
            const int halfWin = std::clamp ((srcMarks[(size_t) (mIdx + 1)] - srcMarks[(size_t) (mIdx - 1)]) / 2, 16, windowSize);

            for (int k = -halfWin; k <= halfWin; ++k)
            {
                const int srcIdx = m + k;
                const int dstIdx = (curSample - b.startSample) + k;
                if (srcIdx >= 0 && srcIdx < nTotal && dstIdx >= 0 && dstIdx < len)
                {
                    const float win = 0.5f * (1.0f + std::cos (kPi * (float) k / (float) halfWin));
                    synth[(size_t) dstIdx] += source[(size_t) srcIdx] * win;
                    norm[(size_t) dstIdx] += win;
                }
            }
            synPos += targetPeriod;
        }

        // Blend TD-PSOLA result back into output with smooth boundary crossfades.
        for (int j = 0; j < len && (b.startSample + j) < nTotal; ++j)
        {
            const float y = norm[(size_t) j] > 1.0e-4f ? (synth[(size_t) j] / norm[(size_t) j]) * blobGain
                                                       : source[(size_t) (b.startSample + j)] * blobGain;
            float w = 1.0f;
            if (j < fadeSamples)
                w = 0.5f * (1.0f - std::cos (kPi * (float) j / (float) fadeSamples));
            else if (len - 1 - j < fadeSamples)
                w = 0.5f * (1.0f - std::cos (kPi * (float) (len - 1 - j) / (float) fadeSamples));

            const int outIdx = b.startSample + j;
            output[(size_t) outIdx] = source[(size_t) outIdx] * (1.0f - w) + y * w;
        }
    }
}
} // namespace ttmix::dsp
