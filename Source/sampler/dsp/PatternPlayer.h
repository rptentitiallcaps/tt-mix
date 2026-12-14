#pragma once

// PatternPlayer: sample-accurate 16/32-step sequencer for Tab VE in Bep Anh Trung 2.
// Pure DSP layer: zero UI headers, zero heap allocations inside process().
// Supports DAW transport sync (PPQ, loop wraps, position jumps) and free-running clock,
// MPC-style odd-step swing (0..75%), pad hits + scale-locked key notes, genre starter
// patterns, density/variation with per-row lock, and MIDI event collection.

#include "GenrePresets.h"
#include "Kit.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace ttmix::sampler
{
constexpr int maxPatternSteps = 32;
constexpr int maxPatternRows = 16;
constexpr int maxPatternKeyEvents = 64;
constexpr int numPatternSlots = 8; // MAU A..H

struct PatternRow
{
    int pad = 0;                                         // 0..numPads-1
    bool locked = false;                                 // KHOA: protected from BIEN TAU / MAT DO
    bool muted = false;                                  // M: silent during playback & export
    bool solo = false;                                   // S: solo row during playback
    std::array<uint8_t, maxPatternSteps> vel {};         // 0 = off, 1..127 = velocity
    std::array<uint8_t, maxPatternSteps> ratchet {};     // 0/1 = normal, 2..4 = sub-step roll count
    std::array<uint8_t, maxPatternSteps> prob {};        // 0 or >=100 = always, 1..99 = % probability
};

struct PatternKeyEvent
{
    int step = 0;         // 0..numSteps-1
    int lengthSteps = 2;  // 1..numSteps
    int note = 60;        // MIDI note 0..127
    uint8_t velocity = 0; // 0 = unused, 1..127 = on
    bool slide = false;   // LUOT: portamento / glide flag for 808/Synth/Folk
};

struct PatternData
{
    int numSteps = 16; // 16 or 32
    int numRows = 6;   // 1..maxPatternRows
    std::array<PatternRow, maxPatternRows> rows {};
    int numKeyEvents = 0;
    std::array<PatternKeyEvent, maxPatternKeyEvents> keyEvents {};

    PatternData()
    {
        for (int r = 0; r < maxPatternRows; ++r)
            rows[(size_t) r].pad = r;
    }
};

struct PatternBank
{
    std::array<PatternData, numPatternSlots> slots {};
};

struct PatternEvent
{
    int sampleOffset = 0; // 0..numSamples-1
    int pad = -1;         // 0..numPads-1 when !isKey
    int note = -1;        // 0..127 when isKey
    uint8_t velocity = 0; // 1..127 for noteOn, 0 for noteOff
    bool isKey = false;
    bool isNoteOn = true;
};

class PatternPlayer
{
public:
    static constexpr double stepBeats = 0.25; // 16th note in quarter notes

    void reset() noexcept
    {
        wasPlaying = false;
        hadPpq = false;
        freeBeat = 0.0;
        expectedNextPpq = 0.0;
        currentStep = -1;
        pendingSlot = -1;
        activeKeys.fill (false);
    }

    int getCurrentStep() const noexcept { return currentStep; }
    int getActiveSlot() const noexcept { return activeSlot; }
    int getPendingSlot() const noexcept { return pendingSlot; }

    // Bar-quantized MAU A..H playback: when playing, switching slots queues pendingSlot and
    // commits strictly on the next bar wrap (step 0) with zero stuck notes.
    template <typename EmitFn>
    void processBank (const PatternBank& bank, int requestedSlot, bool playing, int numSamples,
                      double sampleRate, double tempo, double ppqNow, float swing, EmitFn&& emit) noexcept
    {
        const int req = std::clamp (requestedSlot, 0, numPatternSlots - 1);
        if (! playing)
        {
            activeSlot = req;
            pendingSlot = -1;
            process (bank.slots[(size_t) activeSlot], false, numSamples, sampleRate, tempo, ppqNow, swing, emit);
            return;
        }
        if (req != activeSlot)
            pendingSlot = req;
        else
            pendingSlot = -1;

        const auto& cur = bank.slots[(size_t) activeSlot];
        const int steps = (cur.numSteps == 32) ? 32 : 16;
        const double lenBeats = (double) steps * stepBeats;
        const double bpm = (tempo > 10.0) ? tempo : 120.0;
        const double blockBeats = (double) numSamples * (bpm / (60.0 * std::max (1.0, sampleRate)));

        // Detect bar wrap to commit pendingSlot cleanly at the start of the next bar.
        if (pendingSlot >= 0 && wasPlaying)
        {
            const double b0 = ppqNow >= 0.0 ? std::fmod (std::max (0.0, ppqNow), lenBeats) : freeBeat;
            if (b0 + blockBeats >= lenBeats || (b0 < blockBeats && currentStep > steps / 2))
            {
                releaseActiveKeys (0, emit);
                activeSlot = pendingSlot;
                pendingSlot = -1;
            }
        }
        process (bank.slots[(size_t) activeSlot], true, numSamples, sampleRate, tempo, ppqNow, swing, emit);
    }

    // Beat position of step s inside [0, numSteps * stepBeats) with odd-step swing.
    static double beatOfStep (int step, float swing) noexcept
    {
        const double sw = (double) std::clamp (swing, 0.0f, 0.75f);
        return (double) step * stepBeats + ((step & 1) != 0 ? sw * 0.5 * stepBeats : 0.0);
    }

    // Audio-thread processing: strictly zero heap allocations, zero locks.
    template <typename EmitFn>
    void process (const PatternData& pat, bool playing, int numSamples, double sampleRate, double tempo,
                  double ppqNow, float swing, EmitFn&& emit) noexcept
    {
        if (numSamples <= 0 || sampleRate <= 0.0)
            return;

        if (! playing)
        {
            if (wasPlaying)
                releaseActiveKeys (0, emit);
            wasPlaying = false;
            hadPpq = false;
            currentStep = -1;
            return;
        }

        const int steps = (pat.numSteps == 32) ? 32 : 16;
        const int rows = std::clamp (pat.numRows, 0, maxPatternRows);
        const int keyCount = std::clamp (pat.numKeyEvents, 0, maxPatternKeyEvents);
        const double bpm = (tempo > 10.0) ? tempo : 120.0;
        const double lenBeats = (double) steps * stepBeats;
        const double beatsPerSample = bpm / (60.0 * sampleRate);
        const double blockBeats = (double) numSamples * beatsPerSample;

        double b0 = 0.0;
        double spanBeats = blockBeats;
        if (ppqNow >= 0.0)
        {
            double startPpq = ppqNow;
            const double endPpq = ppqNow + blockBeats;
            if (hadPpq)
            {
                const double gap = ppqNow - expectedNextPpq;
                if (std::abs (gap) < 1.0e-4)
                    startPpq = expectedNextPpq; // bit-exact partition: zero 1-ULP cracks or double-triggers
                else if (std::abs (gap) > 0.02)
                    releaseActiveKeys (0, emit);
            }
            spanBeats = std::max (0.0, endPpq - startPpq);
            b0 = std::fmod (startPpq, lenBeats);
            if (b0 < 0.0)
                b0 += lenBeats;
            expectedNextPpq = endPpq;
            hadPpq = true;
        }
        else
        {
            if (! wasPlaying || hadPpq)
            {
                if (hadPpq)
                    releaseActiveKeys (0, emit);
                freeBeat = 0.0;
                hadPpq = false;
            }
            b0 = freeBeat;
            freeBeat = std::fmod (freeBeat + blockBeats, lenBeats);
            if (freeBeat < 0.0)
                freeBeat += lenBeats;
        }

        const double b1 = b0 + spanBeats;
        currentStep = std::clamp ((int) std::floor (b0 / stepBeats), 0, steps - 1);

        bool anySolo = false;
        for (int r = 0; r < rows; ++r)
            if (pat.rows[(size_t) r].solo)
                anySolo = true;

        auto rowActive = [anySolo] (const PatternRow& row) noexcept -> bool
        {
            if (row.muted || row.pad < 0 || row.pad >= numPads)
                return false;
            return ! anySolo || row.solo;
        };

        auto passProb = [this] (uint8_t probPct) noexcept -> bool
        {
            if (probPct == 0 || probPct >= 100)
                return true;
            rngState ^= rngState << 13;
            rngState ^= rngState >> 17;
            rngState ^= rngState << 5;
            return (rngState % 100u) < (uint32_t) probPct;
        };

        // Emit events for every step (and sub-step ratchets) falling in [b0, b1) mod lenBeats.
        for (int s = 0; s < steps; ++s)
        {
            const double sb = beatOfStep (s, swing);
            double rel = sb - b0;
            if (rel < 0.0 && b1 >= lenBeats)
                rel += lenBeats;

            if (rel >= 0.0 && rel < spanBeats)
            {
                const int offset = std::clamp ((int) std::llround (rel / beatsPerSample), 0, numSamples - 1);

                // Key note-offs due on this step fire before new note-ons on the same step.
                for (int k = 0; k < keyCount; ++k)
                {
                    const auto& ke = pat.keyEvents[(size_t) k];
                    if (ke.velocity == 0 || ke.note < 0 || ke.note >= 128)
                        continue;
                    const int endStep = (ke.step + std::max (1, ke.lengthSteps)) % steps;
                    if (endStep == s && activeKeys[(size_t) ke.note])
                    {
                        activeKeys[(size_t) ke.note] = false;
                        emit (PatternEvent { offset, -1, ke.note, 0, true, false });
                    }
                }

                // Pad hits on this step (sub-hit 0).
                for (int r = 0; r < rows; ++r)
                {
                    const auto& row = pat.rows[(size_t) r];
                    if (! rowActive (row))
                        continue;
                    const uint8_t v = row.vel[(size_t) s];
                    if (v > 0 && passProb (row.prob[(size_t) s]))
                        emit (PatternEvent { offset, row.pad, -1, v, false, true });
                }

                // Key note-ons due on this step.
                for (int k = 0; k < keyCount; ++k)
                {
                    const auto& ke = pat.keyEvents[(size_t) k];
                    if (ke.velocity == 0 || ke.step != s || ke.note < 0 || ke.note >= 128)
                        continue;
                    activeKeys[(size_t) ke.note] = true;
                    emit (PatternEvent { offset, -1, ke.note, ke.velocity, true, true });
                }
            }

            // Sub-step Ratchet / Roll hits (k = 1..ratchet-1) evenly spaced inside step s.
            for (int r = 0; r < rows; ++r)
            {
                const auto& row = pat.rows[(size_t) r];
                if (! rowActive (row))
                    continue;
                const uint8_t v = row.vel[(size_t) s];
                const int rc = std::clamp ((int) row.ratchet[(size_t) s], 0, 4);
                if (v == 0 || rc < 2)
                    continue;
                for (int sub = 1; sub < rc; ++sub)
                {
                    const double subBeat = sb + stepBeats * ((double) sub / (double) rc);
                    double srel = subBeat - b0;
                    if (srel < 0.0 && b1 >= lenBeats)
                        srel += lenBeats;
                    if (srel >= 0.0 && srel < spanBeats)
                    {
                        const int subOff = std::clamp ((int) std::llround (srel / beatsPerSample), 0, numSamples - 1);
                        const uint8_t subVel = (uint8_t) std::max (24, (int) v - sub * 6);
                        emit (PatternEvent { subOff, row.pad, -1, subVel, false, true });
                    }
                }
            }
        }

        wasPlaying = true;
    }

private:
    template <typename EmitFn>
    void releaseActiveKeys (int offset, EmitFn&& emit) noexcept
    {
        for (int n = 0; n < 128; ++n)
            if (activeKeys[(size_t) n])
            {
                activeKeys[(size_t) n] = false;
                emit (PatternEvent { offset, -1, n, 0, true, false });
            }
    }

    bool wasPlaying = false;
    bool hadPpq = false;
    double freeBeat = 0.0;
    double expectedNextPpq = 0.0;
    int currentStep = -1;
    int activeSlot = 0;
    int pendingSlot = -1;
    uint32_t rngState = 0x9e3779b9u;
    std::array<bool, 128> activeKeys {};
};

// Builds a PatternData from a GenrePreset's starter pattern (respecting bankBase = bank * 16).
inline PatternData patternFromGenre (const GenrePreset& g, int patternIndex, int bankBase = 0)
{
    PatternData out;
    if (g.patterns.empty())
        return out;
    const auto& src = g.patterns[(size_t) std::clamp (patternIndex, 0, (int) g.patterns.size() - 1)];
    out.numSteps = (src.steps == 32) ? 32 : 16;

    // Collect distinct pads used in the starter pattern (plus core first 6 pads).
    std::array<bool, padsPerBank> used {};
    for (int i = 0; i < 6; ++i)
        used[(size_t) i] = true;
    for (const auto& h : src.hits)
        if (h.pad >= 0 && h.pad < padsPerBank)
            used[(size_t) h.pad] = true;

    int rowIdx = 0;
    std::array<int, padsPerBank> padToRow;
    padToRow.fill (-1);
    for (int p = 0; p < padsPerBank && rowIdx < maxPatternRows; ++p)
        if (used[(size_t) p])
        {
            out.rows[(size_t) rowIdx] = PatternRow {};
            out.rows[(size_t) rowIdx].pad = std::clamp (bankBase + p, 0, numPads - 1);
            padToRow[(size_t) p] = rowIdx++;
        }
    out.numRows = std::max (1, rowIdx);

    for (const auto& h : src.hits)
        if (h.pad >= 0 && h.pad < padsPerBank && h.step >= 0 && h.step < out.numSteps)
        {
            const int r = padToRow[(size_t) h.pad];
            if (r >= 0)
                out.rows[(size_t) r].vel[(size_t) h.step] = (uint8_t) std::clamp (h.velocity, 1, 127);
        }

    // Scale-locked key notes for PHIM lane.
    int ki = 0;
    for (const auto& kn : src.keyNotes)
    {
        if (ki >= maxPatternKeyEvents || kn.step < 0 || kn.step >= out.numSteps)
            continue;
        const int raw = (kn.octave + 1) * 12 + g.defaultTonic + kn.degree;
        const int q = quantizeToScale (std::clamp (raw, 24, 108), (int) g.scale, g.defaultTonic);
        out.keyEvents[(size_t) ki++] = { kn.step, std::clamp (kn.lengthSteps, 1, out.numSteps), q,
                                         (uint8_t) std::clamp (kn.velocity, 1, 127) };
    }
    out.numKeyEvents = ki;
    return out;
}

// Musical variation / density adjustment that strictly preserves locked rows.
inline void varyPattern (PatternData& pat, float density, uint32_t seed) noexcept
{
    const int steps = (pat.numSteps == 32) ? 32 : 16;
    const int rows = std::clamp (pat.numRows, 0, maxPatternRows);
    const float dens = std::clamp (density, 0.0f, 1.0f);
    uint32_t st = seed ? seed : 0x9e3779b9u;
    auto nextRand = [&st]() noexcept -> float {
        st ^= st << 13;
        st ^= st >> 17;
        st ^= st << 5;
        return (float) (st & 0xffffffu) / 16777216.0f;
    };

    for (int r = 0; r < rows; ++r)
    {
        auto& row = pat.rows[(size_t) r];
        if (row.locked)
            continue;
        for (int s = 0; s < steps; ++s)
        {
            const bool strongBeat = (s % 4) == 0;
            const bool backbeat = (s % 8) == 4;
            if (row.vel[(size_t) s] > 0)
            {
                // Lower density thins out weak off-beats first, keeps strong anchors.
                const float keepProb = strongBeat ? std::min (1.0f, dens + 0.45f)
                                     : (backbeat ? std::min (1.0f, dens + 0.30f) : dens);
                if (nextRand() > keepProb)
                    row.vel[(size_t) s] = 0;
            }
            else if (dens > 0.55f)
            {
                // Higher density adds subtle ghost/syncopated hits on unlocked rows.
                const float addProb = (dens - 0.55f) * (strongBeat ? 0.15f : 0.42f);
                if (nextRand() < addProb)
                    row.vel[(size_t) s] = (uint8_t) (64 + (int) (nextRand() * 38.0f));
            }
        }
    }
}

struct PatternMidiNote
{
    double startBeat = 0.0;
    double durBeats = 0.25;
    int note = 36;
    uint8_t velocity = 100;
    int pad = -1;
};

// Collects all MIDI notes for export (or testing). When filterOutput >= 0, only exports rows
// whose corresponding entry in rowOutputs equals filterOutput.
inline std::vector<PatternMidiNote> collectPatternMidi (const PatternData& pat, float swing,
                                                        int filterOutput = -1,
                                                        const std::array<int, maxPatternRows>* rowOutputs = nullptr)
{
    std::vector<PatternMidiNote> out;
    const int steps = (pat.numSteps == 32) ? 32 : 16;
    const int rows = std::clamp (pat.numRows, 0, maxPatternRows);

    for (int r = 0; r < rows; ++r)
    {
        const auto& row = pat.rows[(size_t) r];
        if (row.muted || row.pad < 0 || row.pad >= numPads)
            continue;
        if (filterOutput >= 0 && rowOutputs != nullptr && (*rowOutputs)[(size_t) r] != filterOutput)
            continue;
        const int midiNote = defaultNoteForPad (row.pad);
        for (int s = 0; s < steps; ++s)
        {
            const uint8_t v = row.vel[(size_t) s];
            if (v > 0)
                out.push_back ({ PatternPlayer::beatOfStep (s, swing), PatternPlayer::stepBeats * 0.9, midiNote, v, row.pad });
        }
    }

    // Also include scale-locked PHIM notes when exporting all or Out 7 (KEYS).
    if (filterOutput < 0 || filterOutput == 6)
    {
        const int kCount = std::clamp (pat.numKeyEvents, 0, maxPatternKeyEvents);
        for (int k = 0; k < kCount; ++k)
        {
            const auto& ke = pat.keyEvents[(size_t) k];
            if (ke.velocity == 0 || ke.step < 0 || ke.step >= steps || ke.note < 0 || ke.note >= 128)
                continue;
            out.push_back ({ PatternPlayer::beatOfStep (ke.step, swing),
                             PatternPlayer::stepBeats * std::max (1, ke.lengthSteps) * 0.92,
                             ke.note, ke.velocity, -1 });
        }
    }

    std::sort (out.begin(), out.end(), [] (const PatternMidiNote& a, const PatternMidiNote& b) {
        if (std::abs (a.startBeat - b.startBeat) > 1.0e-9)
            return a.startBeat < b.startBeat;
        return a.note < b.note;
    });
    return out;
}

// Collects MIDI notes for a SINGLE instrument row (rowIndex >= 0) or ONLY the PHIM lane (rowIndex == -1).
inline std::vector<PatternMidiNote> collectSingleTrackMidi (const PatternData& pat, float swing, int rowIndex)
{
    std::vector<PatternMidiNote> out;
    const int steps = (pat.numSteps == 32) ? 32 : 16;
    if (rowIndex < 0)
    {
        const int kCount = std::clamp (pat.numKeyEvents, 0, maxPatternKeyEvents);
        for (int k = 0; k < kCount; ++k)
        {
            const auto& ke = pat.keyEvents[(size_t) k];
            if (ke.velocity == 0 || ke.step < 0 || ke.step >= steps || ke.note < 0 || ke.note >= 128)
                continue;
            out.push_back ({ PatternPlayer::beatOfStep (ke.step, swing),
                             PatternPlayer::stepBeats * std::max (1, ke.lengthSteps) * 0.92,
                             ke.note, ke.velocity, -1 });
        }
    }
    else if (rowIndex < pat.numRows && rowIndex < maxPatternRows)
    {
        const auto& row = pat.rows[(size_t) rowIndex];
        if (row.pad >= 0 && row.pad < numPads)
        {
            const int midiNote = defaultNoteForPad (row.pad);
            for (int s = 0; s < steps; ++s)
                if (row.vel[(size_t) s] > 0)
                    out.push_back ({ PatternPlayer::beatOfStep (s, swing), PatternPlayer::stepBeats * 0.9,
                                     midiNote, row.vel[(size_t) s], row.pad });
        }
    }
    std::sort (out.begin(), out.end(), [] (const PatternMidiNote& a, const PatternMidiNote& b) {
        if (std::abs (a.startBeat - b.startBeat) > 1.0e-9)
            return a.startBeat < b.startBeat;
        return a.note < b.note;
    });
    return out;
}

// Returns the Nth ascending note (degreeIdx = 0..11) in the active scale starting at (octave, tonic).
inline int scaleLaneNote (int scale, int tonic, int octave, int degreeIdx) noexcept
{
    const int base = std::clamp ((octave + 1) * 12 + (tonic % 12 + 12) % 12, 24, 96);
    if (scale <= 0 || scale >= numScales)
        return std::clamp (base + degreeIdx, 0, 127);
    int found = 0;
    for (int semi = 0; semi < 36; ++semi)
    {
        const int n = base + semi;
        if (n > 127)
            break;
        if (inScale (n, scale, tonic))
        {
            if (found == degreeIdx)
                return n;
            ++found;
        }
    }
    return quantizeToScale (std::clamp (base + degreeIdx * 2, 0, 127), scale, tonic);
}

struct CapturedNote
{
    double timeSec = 0.0;
    int note = 60;
    uint8_t velocity = 100;
};

// Quantizes recently played notes (GIU LAI 60s) into the last 16/32-step loop of PatternData.
// Notes matching pad notes (36..51) go onto pad rows; higher notes quantize onto the scale-locked PHIM lane.
inline int quantizeRecentToPattern (const std::vector<CapturedNote>& recent, double tempo, int scale, int tonic,
                                    PatternData& pat)
{
    if (recent.empty())
        return 0;
    const int steps = (pat.numSteps == 32) ? 32 : 16;
    const double bpm = (tempo > 10.0) ? tempo : 120.0;
    const double stepSec = (60.0 / bpm) * PatternPlayer::stepBeats;
    const double loopSec = stepSec * (double) steps;

    double lastTime = recent.back().timeSec;
    for (const auto& c : recent)
        lastTime = std::max (lastTime, c.timeSec);
    const double windowStart = lastTime - loopSec + stepSec * 0.5;

    int imported = 0;
    for (const auto& c : recent)
    {
        if (c.velocity == 0 || c.timeSec < windowStart - stepSec * 0.5)
            continue;
        const int st = std::clamp ((int) std::llround ((c.timeSec - windowStart) / stepSec), 0, steps - 1);
        if (c.note >= 36 && c.note < 36 + padsPerBank)
        {
            const int pad = c.note - 36;
            int row = -1;
            for (int r = 0; r < pat.numRows; ++r)
                if (pat.rows[(size_t) r].pad == pad) { row = r; break; }
            if (row < 0 && pat.numRows < maxPatternRows)
            {
                row = pat.numRows++;
                pat.rows[(size_t) row] = PatternRow {};
                pat.rows[(size_t) row].pad = pad;
            }
            if (row >= 0 && ! pat.rows[(size_t) row].locked)
            {
                pat.rows[(size_t) row].vel[(size_t) st] = std::max<uint8_t> (1, c.velocity);
                ++imported;
            }
        }
        else if (pat.numKeyEvents < maxPatternKeyEvents)
        {
            const int qNote = quantizeToScale (std::clamp (c.note, 24, 108), scale, tonic);
            pat.keyEvents[(size_t) pat.numKeyEvents++] = { st, 2, qNote, std::max<uint8_t> (1, c.velocity) };
            ++imported;
        }
    }
    return imported;
}
} // namespace ttmix::sampler
