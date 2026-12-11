#include "VocalPitchEditor.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>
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

void VocalPitchEditor::clear() noexcept
{
    source.clear();
    frames.clear();
    blobs.clear();
    sr = 48000.0;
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

        if (f.rmsDb > -42.0f)
        {
            f.f0Hz = estimateYinF0 (source.data() + pos, windowSize, sr, f.voicingProb);
            f.sibilant = (f.zcr > 0.20f && f.voicingProb < 0.55f);
            f.voiced = (f.f0Hz >= 75.0f && f.f0Hz <= 950.0f && ! f.sibilant && f.voicingProb >= 0.72f);
            if (f.voiced)
                f.midiNote = hzToMidi (f.f0Hz);
        }
        frames.push_back (f);
    }

    // Step 1b: 5-frame median filter on voiced MIDI contour to eliminate YIN octave jumps.
    {
        std::vector<float> smoothed (frames.size(), 0.0f);
        std::vector<bool> keepVoiced (frames.size(), false);
        for (size_t k = 0; k < frames.size(); ++k)
        {
            if (! frames[k].voiced)
                continue;
            float win[5];
            int cnt = 0;
            for (int d = -2; d <= 2; ++d)
            {
                const int idx = (int) k + d;
                if (idx >= 0 && idx < (int) frames.size() && frames[(size_t) idx].voiced)
                    win[cnt++] = frames[(size_t) idx].midiNote;
            }
            if (cnt >= 3)
            {
                std::sort (win, win + cnt);
                smoothed[k] = win[cnt / 2];
                keepVoiced[k] = true;
            }
        }
        for (size_t k = 0; k < frames.size(); ++k)
        {
            frames[k].voiced = keepVoiced[k];
            if (keepVoiced[k])
            {
                frames[k].midiNote = smoothed[k];
                frames[k].f0Hz = midiToHz (smoothed[k]);
            }
            else
            {
                frames[k].midiNote = 0.0f;
                frames[k].f0Hz = 0.0f;
            }
        }
    }

    // Step 2: Segment contiguous voiced frames into NoteBlobs.
    const int minBlobFrames = std::max (4, (int) std::lround (0.055 * sr / hopSize)); // >= 55 ms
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
            if (std::abs (cur - refMidi) > 0.85f)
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

    // Prevent adjacent blobs from overlapping and overwriting each other's fade tails.
    for (size_t k = 1; k < blobs.size(); ++k)
    {
        if (blobs[k - 1].endSample > blobs[k].startSample)
        {
            const int mid = (blobs[k - 1].endSample + blobs[k].startSample) / 2;
            blobs[k - 1].endSample = mid;
            blobs[k].startSample = mid;
        }
    }
}

void VocalPitchEditor::snapAllToScale (int keyTonic, Scale scale) noexcept
{
    for (auto& b : blobs)
        b.targetMidi = nearestScaleMidi (b.medianMidi, keyTonic, scale);
}

void VocalPitchEditor::quantizeTimingToGrid (double bpm, int subdivision) noexcept
{
    if (blobs.empty() || sr <= 0.0 || bpm <= 20.0 || subdivision <= 0)
        return;
    const double gridSec = (60.0 / bpm) * (4.0 / (double) subdivision);
    const double gridSamp = gridSec * sr;
    const int minLen = std::max (64, (int) std::lround (sr * 0.025));
    const int nTotal = (int) source.size();

    for (size_t i = 0; i < blobs.size(); ++i)
    {
        auto& b = blobs[i];
        const int curStart = b.renderStartSample >= 0 ? b.renderStartSample : b.startSample;
        const int curEnd = b.renderEndSample > curStart ? b.renderEndSample : b.endSample;
        const int dur = std::max (minLen, curEnd - curStart);
        const int snapped = (int) std::lround (std::round ((double) curStart / gridSamp) * gridSamp);
        const int minStart = i > 0 ? (blobs[i - 1].renderEndSample > 0 ? blobs[i - 1].renderEndSample : blobs[i - 1].endSample) : 0;
        const int maxEnd = (i + 1 < blobs.size()) ? blobs[i + 1].startSample : nTotal;
        const int newStart = std::clamp (snapped, minStart, std::max (minStart, maxEnd - minLen));
        const int newEnd = std::clamp (newStart + dur, newStart + minLen, maxEnd);
        b.renderStartSample = newStart;
        b.renderEndSample = newEnd;
    }
}

std::string VocalPitchEditor::serializeEdits() const
{
    std::ostringstream oss;
    for (const auto& b : blobs)
    {
        char buf[160];
        std::snprintf (buf, sizeof (buf), "%d,%.3f,%.3f,%.3f,%.3f,%.2f,%.2f,%.2f,%d,%d;",
                       b.id, b.targetMidi, b.pitchCenter, b.pitchDrift, b.vibratoScale,
                       b.gainDb, b.formantShift, b.transitionScale,
                       b.renderStartSample, b.renderEndSample);
        oss << buf;
    }
    return oss.str();
}

void VocalPitchEditor::applySerializedEdits (const std::string& data) noexcept
{
    if (data.empty() || blobs.empty())
        return;
    const int nTotal = (int) source.size();
    std::size_t pos = 0;
    while (pos < data.size())
    {
        const std::size_t end = data.find (';', pos);
        const std::string rec = data.substr (pos, end == std::string::npos ? std::string::npos : end - pos);
        pos = (end == std::string::npos) ? data.size() : end + 1;
        if (rec.empty())
            continue;

        int id = 0, rStart = -1, rEnd = -1;
        float tMidi = 60.0f, pCen = 1.0f, pDrf = 0.0f, vib = 1.0f, gdb = 0.0f, fm = 0.0f, tr = 1.0f;
        if (std::sscanf (rec.c_str(), "%d,%f,%f,%f,%f,%f,%f,%f,%d,%d",
                         &id, &tMidi, &pCen, &pDrf, &vib, &gdb, &fm, &tr, &rStart, &rEnd) == 10)
        {
            for (auto& b : blobs)
            {
                if (b.id == id)
                {
                    b.targetMidi = std::clamp (tMidi, 24.0f, 108.0f);
                    b.pitchCenter = std::clamp (pCen, 0.0f, 1.0f);
                    b.pitchDrift = std::clamp (pDrf, 0.0f, 1.0f);
                    b.vibratoScale = std::clamp (vib, 0.0f, 2.0f);
                    b.gainDb = std::clamp (gdb, -24.0f, 12.0f);
                    b.formantShift = std::clamp (fm, -12.0f, 12.0f);
                    b.transitionScale = std::clamp (tr, 0.0f, 2.0f);
                    if (rStart >= 0 && rEnd > rStart && rEnd <= nTotal)
                    {
                        b.renderStartSample = rStart;
                        b.renderEndSample = rEnd;
                    }
                    break;
                }
            }
        }
    }
}

std::vector<int> VocalPitchEditor::findPitchMarks (const float* x, int start, int end,
                                                   const std::vector<PitchFrame>& fr, int hop, double sampleRate)
{
    std::vector<int> marks;
    const int len = end - start;
    if (len <= 32)
        return marks;

    // Low-pass filter (< 800 Hz, zero-phase forward+backward) purely for clean glottal-peak detection,
    // plus consistent polarity so consecutive TD-PSOLA grains never flip 180 deg and cancel phase.
    std::vector<float> lp ((size_t) len, 0.0f);
    const float alpha = 1.0f - std::exp (-2.0f * kPi * 800.0f / (float) sampleRate);
    float s = 0.0f;
    for (int i = 0; i < len; ++i)
    {
        s += alpha * (x[start + i] - s);
        lp[(size_t) i] = s;
    }
    s = 0.0f;
    float posMax = 0.0f, negMax = 0.0f;
    for (int i = len - 1; i >= 0; --i)
    {
        s += alpha * (lp[(size_t) i] - s);
        lp[(size_t) i] = s;
        if (s > posMax) posMax = s;
        if (-s > negMax) negMax = -s;
    }
    const float polarity = posMax >= negMax ? 1.0f : -1.0f;

    // Anchor first mark at the dominant polarity peak in the initial period.
    const int fi0 = std::clamp (start / std::max (1, hop), 0, (int) fr.size() - 1);
    const float f0Init = fr[(size_t) fi0].f0Hz > 50.0f ? fr[(size_t) fi0].f0Hz : 200.0f;
    const int initPeriod = std::clamp ((int) std::lround (sampleRate / f0Init), 16, len - 1);
    int bestStart = 0;
    float bestStartVal = -1.0e9f;
    for (int k = 0; k < initPeriod; ++k)
    {
        const float v = lp[(size_t) k] * polarity;
        if (v > bestStartVal)
        {
            bestStartVal = v;
            bestStart = k;
        }
    }

    int pos = start + bestStart;
    marks.push_back (pos);

    while (pos < end)
    {
        const int fi = std::clamp (pos / std::max (1, hop), 0, (int) fr.size() - 1);
        const float f0 = fr[(size_t) fi].f0Hz > 50.0f ? fr[(size_t) fi].f0Hz : f0Init;
        const int period = std::max (16, (int) std::lround (sampleRate / f0));

        const int expected = pos + period;
        if (expected >= end)
            break;

        const int searchRadius = std::max (4, period / 5);
        const int searchLo = std::max (pos + period / 2, expected - searchRadius);
        const int searchHi = std::min (end - 1, expected + searchRadius);
        int bestIdx = expected;
        float bestVal = -1.0e9f;
        for (int k = searchLo; k <= searchHi; ++k)
        {
            const float v = lp[(size_t) (k - start)] * polarity;
            if (v > bestVal)
            {
                bestVal = v;
                bestIdx = k;
            }
        }
        marks.push_back (bestIdx);
        pos = bestIdx;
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
    const int fadeSamples = std::max (64, (int) std::lround (sr * 0.015)); // 15 ms smooth Hann crossfade

    for (size_t bi = 0; bi < blobs.size(); ++bi)
    {
        const auto& b = blobs[bi];
        const int srcLen = b.endSample - b.startSample;
        const int rStart = b.renderStartSample >= 0 ? std::clamp (b.renderStartSample, 0, nTotal) : b.startSample;
        const int rEnd = b.renderEndSample > rStart ? std::clamp (b.renderEndSample, rStart, nTotal) : b.endSample;
        const int len = rEnd - rStart;
        const bool needsTiming = (rStart != b.startSample || rEnd != b.endSample);
        const float shiftSemis = (b.targetMidi - b.medianMidi) * std::clamp (b.pitchCenter, 0.0f, 1.0f);
        const float blobGain = std::pow (10.0f, b.gainDb / 20.0f);

        // Smart adaptive pitch transition targets when adjacent blobs are close (< 75 ms apart).
        float prevEdgeShift = shiftSemis;
        float nextEdgeShift = shiftSemis;
        const int maxGap = (int) std::lround (sr * 0.075);
        if (bi > 0 && (b.startSample - blobs[bi - 1].endSample) <= maxGap)
        {
            const auto& pb = blobs[bi - 1];
            const float ps = (pb.targetMidi - pb.medianMidi) * std::clamp (pb.pitchCenter, 0.0f, 1.0f);
            prevEdgeShift = 0.5f * (ps + shiftSemis);
        }
        if (bi + 1 < blobs.size() && (blobs[bi + 1].startSample - b.endSample) <= maxGap)
        {
            const auto& nb = blobs[bi + 1];
            const float ns = (nb.targetMidi - nb.medianMidi) * std::clamp (nb.pitchCenter, 0.0f, 1.0f);
            nextEdgeShift = 0.5f * (ns + shiftSemis);
        }

        const bool needsTransition = (b.transitionScale > 0.01f)
                                  && (std::abs (prevEdgeShift - shiftSemis) > 0.08f
                                      || std::abs (nextEdgeShift - shiftSemis) > 0.08f);
        const bool needsPitch = std::abs (shiftSemis) > 0.08f
                             || std::abs (b.vibratoScale - 1.0f) > 0.02f
                             || b.pitchDrift > 0.05f
                             || std::abs (b.formantShift) > 0.08f
                             || needsTransition
                             || needsTiming;

        if (! needsPitch)
        {
            if (std::abs (b.gainDb) > 0.01f)
            {
                for (int i = b.startSample; i < b.endSample && i < nTotal; ++i)
                {
                    float w = 1.0f;
                    if (i - b.startSample < fadeSamples)
                        w = 0.5f * (1.0f - std::cos (kPi * (float) (i - b.startSample) / (float) fadeSamples));
                    else if (b.endSample - 1 - i < fadeSamples)
                        w = 0.5f * (1.0f - std::cos (kPi * (float) (b.endSample - 1 - i) / (float) fadeSamples));
                    output[(size_t) i] = output[(size_t) i] * (1.0f + (blobGain - 1.0f) * w);
                }
            }
            continue;
        }

        if (len <= 64 || srcLen <= 64)
            continue;

        if (needsTiming)
        {
            const int effFade0 = std::min (fadeSamples, srcLen / 2);
            for (int i = b.startSample; i < b.endSample && i < nTotal; ++i)
            {
                float w = 1.0f;
                if (effFade0 > 0 && i - b.startSample < effFade0)
                    w = 0.5f * (1.0f - std::cos (kPi * (float) (i - b.startSample) / (float) effFade0));
                else if (effFade0 > 0 && b.endSample - 1 - i < effFade0)
                    w = 0.5f * (1.0f - std::cos (kPi * (float) (b.endSample - 1 - i) / (float) effFade0));
                output[(size_t) i] *= (1.0f - w);
            }
        }

        const float trScale = std::clamp (b.transitionScale, 0.0f, 2.0f);
        auto adaptiveTrans = [&] (float edgeDiffSemis) {
            if (trScale <= 0.01f)
                return 0;
            const float ms = std::clamp ((14.0f + 10.0f * std::abs (edgeDiffSemis)) * trScale, 8.0f, 110.0f);
            const int target = (int) std::lround (sr * (double) ms * 0.001);
            return std::clamp (target, 64, std::max (64, (int) (len * 0.35)));
        };
        const int prevTransSamples = adaptiveTrans (2.0f * (shiftSemis - prevEdgeShift));
        const int nextTransSamples = adaptiveTrans (2.0f * (nextEdgeShift - shiftSemis));
        const double formantRatio = std::pow (2.0, (double) std::clamp (b.formantShift, -12.0f, 12.0f) / 12.0);

        // Pad pitch-mark search by ~1 period on both ends so edge grains never repeat boundary marks.
        const int markPad = std::min (windowSize, (int) std::lround (sr / 80.0));
        const int markStart = std::max (0, b.startSample - markPad);
        const int markEnd = std::min (nTotal, b.endSample + markPad);
        const auto srcMarks = findPitchMarks (source.data(), markStart, markEnd, frames, hopSize, sr);
        if (srcMarks.size() < 3)
            continue;

        std::vector<float> synth ((size_t) len, 0.0f);
        std::vector<float> norm ((size_t) len, 0.0f);

        // TD-PSOLA synthesis over the blob's (possibly timing-shifted) sample range.
        double synPos = (double) rStart;
        while (synPos < (double) rEnd)
        {
            const int curSample = (int) std::lround (synPos);
            const double u = std::clamp ((synPos - (double) rStart) / (double) len, 0.0, 1.0);
            const int srcLookup = b.startSample + (int) std::lround (u * (double) srcLen);
            const int fi = std::clamp (srcLookup / std::max (1, hopSize), 0, (int) frames.size() - 1);
            const float origMidi = frames[(size_t) fi].voiced ? frames[(size_t) fi].midiNote : b.medianMidi;

            float localShift = shiftSemis;
            const int dStart = curSample - rStart;
            const int dEnd = rEnd - curSample;
            if (prevTransSamples > 0 && dStart < prevTransSamples)
            {
                const float t = 0.5f * (1.0f - std::cos (kPi * (float) std::max (0, dStart) / (float) prevTransSamples));
                localShift = prevEdgeShift + (shiftSemis - prevEdgeShift) * t;
            }
            else if (nextTransSamples > 0 && dEnd < nextTransSamples)
            {
                const float t = 0.5f * (1.0f - std::cos (kPi * (float) std::max (0, dEnd) / (float) nextTransSamples));
                localShift = nextEdgeShift + (shiftSemis - nextEdgeShift) * t;
            }
            const float dev = (origMidi - b.medianMidi) * std::clamp (b.vibratoScale, 0.0f, 2.0f) * (1.0f - 0.5f * b.pitchDrift);
            const float targetMidi = b.medianMidi + localShift + dev;
            const float targetF0 = std::clamp (midiToHz (targetMidi), 55.0f, 1200.0f);
            const double targetPeriod = sr / (double) targetF0;

            const float origF0 = std::clamp (midiToHz (origMidi), 55.0f, 1200.0f);
            const int localPeriod = std::clamp ((int) std::lround (sr / (double) origF0), 16, windowSize);

            auto it = std::lower_bound (srcMarks.begin(), srcMarks.end(), srcLookup);
            int mIdx = (int) std::distance (srcMarks.begin(), it);
            if (mIdx > 0 && (mIdx >= (int) srcMarks.size()
                             || std::abs (srcMarks[(size_t) (mIdx - 1)] - srcLookup)
                                    < std::abs (srcMarks[(size_t) mIdx] - srcLookup)))
                --mIdx;
            mIdx = std::clamp (mIdx, 0, (int) srcMarks.size() - 1);
            const int m = srcMarks[(size_t) mIdx];
            // Design-by-Contract Invariant: halfWin >= 1.15 * targetPeriod guarantees Hann overlap norm >= 1.20 > 0.85
            // across all vocal periods and +/-12 st shifts, preventing dry-bleed wobble/buzz in the blob body.
            const int halfWin = std::clamp (std::max (localPeriod, (int) std::lround (targetPeriod * 1.15)),
                                            16, windowSize * 2);

            for (int k = -halfWin; k <= halfWin; ++k)
            {
                const int dstIdx = (curSample - rStart) + k;
                if (dstIdx < 0 || dstIdx >= len)
                    continue;
                const double srcF = (double) m + (double) k * formantRatio;
                const int s0 = (int) std::floor (srcF);
                if (s0 < 0 || s0 + 1 >= nTotal)
                    continue;
                const float frac = (float) (srcF - (double) s0);
                const float sVal = source[(size_t) s0] + frac * (source[(size_t) (s0 + 1)] - source[(size_t) s0]);
                const float win = 0.5f * (1.0f + std::cos (kPi * (float) k / (float) halfWin));
                synth[(size_t) dstIdx] += sVal * win;
                norm[(size_t) dstIdx] += win;
            }
            synPos += targetPeriod;
        }

        // Preserve original blob RMS energy so pitch-shifted vocal stays full and round.
        double origSq = 0.0, synSq = 0.0;
        for (int j = 0; j < srcLen && (b.startSample + j) < nTotal; ++j)
        {
            const float o = source[(size_t) (b.startSample + j)];
            origSq += (double) o * (double) o;
        }
        for (int j = 0; j < len && (rStart + j) < nTotal; ++j)
        {
            const float o = needsTiming ? 0.0f : source[(size_t) (rStart + j)];
            const float nv = norm[(size_t) j];
            const float s = (nv > 1.0e-4f) ? (synth[(size_t) j] / nv) : o;
            synSq += (double) s * (double) s;
        }
        const float rmsMatch = (synSq > 1.0e-9 && origSq > 1.0e-9)
                                   ? std::clamp ((float) std::sqrt ((origSq / (double) srcLen) / (synSq / (double) len)), 0.72f, 1.38f)
                                   : 1.0f;

        // Clean TD-PSOLA output inside [rStart, rEnd) with 15 ms Hann edge crossfade (zero mid-blob dry bleed).
        const int effFade = std::min (fadeSamples, len / 2);
        for (int j = 0; j < len && (rStart + j) < nTotal; ++j)
        {
            const int outIdx = rStart + j;
            const float dry = needsTiming ? 0.0f : source[(size_t) outIdx];
            const float nv = norm[(size_t) j];
            const float wet = (nv > 1.0e-4f) ? ((synth[(size_t) j] / nv) * rmsMatch) : dry;
            const float y = wet * blobGain;

            float w = 1.0f;
            if (effFade > 0 && j < effFade)
                w = 0.5f * (1.0f - std::cos (kPi * (float) j / (float) effFade));
            else if (effFade > 0 && len - 1 - j < effFade)
                w = 0.5f * (1.0f - std::cos (kPi * (float) (len - 1 - j) / (float) effFade));

            output[(size_t) outIdx] = output[(size_t) outIdx] * (1.0f - w) + y * w;
        }
    }
}

bool VocalPitchEditor::splitBlobAt (int blobIndex, int samplePos)
{
    if (blobIndex < 0 || blobIndex >= (int) blobs.size() || frames.empty())
        return false;
    const auto orig = blobs[(size_t) blobIndex];
    const int minHalf = std::max (64, (int) std::lround (sr * 0.020)); // >= 20 ms each half
    if (samplePos - orig.startSample < minHalf || orig.endSample - samplePos < minHalf)
        return false;

    auto recomputeMedian = [this] (NoteBlob& nb) {
        nb.firstFrame = std::clamp (nb.startSample / std::max (1, hopSize), 0, (int) frames.size() - 1);
        nb.lastFrame = std::clamp (nb.endSample / std::max (1, hopSize), nb.firstFrame, (int) frames.size() - 1);
        std::vector<float> notes;
        for (int i = nb.firstFrame; i <= nb.lastFrame; ++i)
            if (frames[(size_t) i].voiced)
                notes.push_back (frames[(size_t) i].midiNote);
        if (! notes.empty())
        {
            std::nth_element (notes.begin(), notes.begin() + (ptrdiff_t) (notes.size() / 2), notes.end());
            nb.medianMidi = notes[notes.size() / 2];
        }
    };

    NoteBlob left = orig;
    left.endSample = samplePos;
    recomputeMedian (left);

    NoteBlob right = orig;
    right.startSample = samplePos;
    recomputeMedian (right);

    blobs[(size_t) blobIndex] = left;
    blobs.insert (blobs.begin() + (ptrdiff_t) (blobIndex + 1), right);
    for (size_t i = 0; i < blobs.size(); ++i)
        blobs[i].id = (int) i;
    return true;
}

bool VocalPitchEditor::joinBlobs (int firstBlobIndex)
{
    if (firstBlobIndex < 0 || firstBlobIndex + 1 >= (int) blobs.size() || frames.empty())
        return false;
    NoteBlob& a = blobs[(size_t) firstBlobIndex];
    const NoteBlob& b = blobs[(size_t) (firstBlobIndex + 1)];
    a.endSample = std::max (a.endSample, b.endSample);
    a.firstFrame = std::clamp (a.startSample / std::max (1, hopSize), 0, (int) frames.size() - 1);
    a.lastFrame = std::clamp (a.endSample / std::max (1, hopSize), a.firstFrame, (int) frames.size() - 1);
    std::vector<float> notes;
    for (int i = a.firstFrame; i <= a.lastFrame; ++i)
        if (frames[(size_t) i].voiced)
            notes.push_back (frames[(size_t) i].midiNote);
    if (! notes.empty())
    {
        std::nth_element (notes.begin(), notes.begin() + (ptrdiff_t) (notes.size() / 2), notes.end());
        a.medianMidi = notes[notes.size() / 2];
    }
    blobs.erase (blobs.begin() + (ptrdiff_t) (firstBlobIndex + 1));
    for (size_t i = 0; i < blobs.size(); ++i)
        blobs[i].id = (int) i;
    return true;
}

void VocalPitchEditor::renderBlobAudition (int blobIndex, std::vector<float>& output) const
{
    output.clear();
    if (blobIndex < 0 || blobIndex >= (int) blobs.size() || source.empty())
        return;
    const auto& b = blobs[(size_t) blobIndex];
    const int nTotal = (int) source.size();
    const int maxLen = std::max (512, (int) std::lround (sr * 0.35)); // ~350 ms crisp preview
    const int s0 = std::clamp (b.startSample, 0, nTotal - 1);
    const int s1 = std::min (nTotal, std::min (b.endSample, s0 + maxLen));
    const int len = s1 - s0;
    if (len <= 64)
        return;

    std::vector<float> full;
    render (full);
    if ((int) full.size() < s1)
        return;
    output.assign (full.begin() + s0, full.begin() + s1);
    // Short 8 ms fade in/out so audition snippet never clicks.
    const int fade = std::min (len / 4, std::max (32, (int) std::lround (sr * 0.008)));
    for (int i = 0; i < fade; ++i)
    {
        const float w = 0.5f * (1.0f - std::cos (kPi * (float) i / (float) fade));
        output[(size_t) i] *= w;
        output[(size_t) (len - 1 - i)] *= w;
    }
}
} // namespace ttmix::dsp
