// Pitch Correction, Formant Shift, Harmony, Note-tracking EQ.

#include "Modules.h"
#include "Pitch.h"

#include <atomic>

namespace ttmix::dsp
{
namespace
{
// ---- Pitch correction ---------------------------------------------------------------

class PitchCorrection final : public ModuleDsp
{
public:
    enum { key, scale, mode, speed, humanize, midi, mix, live,
           flexTune, ignoreVib, sibBypass, formantShift };

    void prepare (double sr, int, int numChannels) override
    {
        sampleRate = sr;
        channels = std::clamp (numChannels, 1, 2);
        engine.prepare (sr, channels, 1, false);
        liveEngine.prepare (sr, channels, 1, true); // <= 15 ms live vocal monitoring (13.5 ms)
        sibHp.set (BiquadCoeffs::highPass (sr, 3800.0, 0.707));
        sibLp.set (BiquadCoeffs::lowPass (sr, 1400.0, 0.707));
        sibEnvCoef = onePoleCoef (sr, 8.0);
        sibWetCoef = onePoleCoef (sr, 6.0);
        mixS.setTime (sr, 20.0);
        reset();
    }
    void reset() noexcept override
    {
        engine.reset();
        liveEngine.reset();
        sibHp.reset();
        sibLp.reset();
        sibHiSq = sibLoSq = 0.0f;
        sibWetGate = 1.0f;
        correction = 0.0f;
        average = -1.0f;
        notePitch = -1.0f;
        previous = -1.0f;
        prevSlope = 0.0f;
        vibReversals = 0.0f;
        lockedTarget = -1;
        lastLive = false;
        liveActive.store (false, std::memory_order_relaxed);
        mixS.snap (-1.0f);
    }
    int getLatencySamples() const noexcept override
    {
        return liveActive.load (std::memory_order_relaxed) ? liveEngine.getLatencySamples()
                                                           : engine.getLatencySamples();
    }

    // Per-note scale override: 12 floats (0 = removed, 1 = active, 2 = bypass).
    void setExtraData (const float* data, int count) noexcept override
    {
        if (data == nullptr || count < 12)
            return;
        uint32_t packed = 0;
        for (int i = 0; i < 12; ++i)
        {
            const uint32_t st = (uint32_t) std::clamp ((int) std::lround (data[i]), 0, 2);
            packed |= (st << (i * 2));
        }
        noteStatesPacked.store (packed, std::memory_order_relaxed);
        hasNoteOverrides.store (true, std::memory_order_relaxed);
    }
    int getExtraData (float* out, int maxCount) const noexcept override
    {
        if (out == nullptr || maxCount < 12)
            return 0;
        const uint32_t packed = noteStatesPacked.load (std::memory_order_relaxed);
        for (int i = 0; i < 12; ++i)
            out[i] = (float) ((packed >> (i * 2)) & 3u);
        return 12;
    }

    void process (const float* v, const ProcessContext& ctx, float* const* ch, int nch, int n) noexcept override
    {
        sanitizeBuffer (ch, nch, n);
        const bool useLive = isOn (v[live]);
        if (useLive != lastLive)
        {
            lastLive = useLive;
            liveActive.store (useLive, std::memory_order_relaxed);
            (useLive ? liveEngine : engine).reset();
            correction = 0.0f;
            average = notePitch = previous = -1.0f;
            prevSlope = 0.0f;
            vibReversals = 0.0f;
            lockedTarget = -1;
        }
        auto& eng = useLive ? liveEngine : engine;

        if (mixS.cur < 0.0f)
            mixS.snap (v[mix] / 100.0f);
        mixS.set (v[mix] / 100.0f);
        const bool keepSib = isOn (v[sibBypass]);
        const float formantRatio = std::pow (2.0f, clampf (v[formantShift], -12.0f, 12.0f) / 12.0f);
        const int nc = std::min (nch, channels);
        float maxCents = 0.0f;

        for (int i = 0; i < n; ++i)
        {
            const float monoIn = nc > 1 ? 0.5f * (ch[0][i] + ch[1][i]) : ch[0][i];
            const float hf = sibHp.process (monoIn);
            const float lf = sibLp.process (monoIn);
            sibHiSq += sibEnvCoef * (hf * hf - sibHiSq);
            sibLoSq += sibEnvCoef * (lf * lf - sibLoSq);
            const float sibRatio = sibHiSq / (sibHiSq + sibLoSq + 1.0e-12f);
            const bool isSib = keepSib && sibHiSq > 1.0e-7f && sibRatio > 0.62f;
            const float sibTarget = isSib ? 0.0f : 1.0f;
            sibWetGate += sibWetCoef * (sibTarget - sibWetGate);

            float frame[2] = { ch[0][i], nc > 1 ? ch[1][i] : ch[0][i] };
            if (eng.push (frame))
            {
                updateCorrection (v, ctx, eng);
                eng.setVoice (0, std::pow (2.0f, correction / 12.0f), formantRatio);
                maxCents = std::max (maxCents, std::abs (correction) * 100.0f);
            }
            const float m = mixS.next() * sibWetGate;
            for (int c = 0; c < nc; ++c)
                ch[c][i] = eng.readDry (c) + (eng.read (0, c) - eng.readDry (c)) * m;
            if (nch > nc)
                ch[1][i] = ch[0][i];
        }
        pushMeterMax (maxCents);
    }

private:
    void updateCorrection (const float* v, const ProcessContext& ctx, const PsolaEngine& eng) noexcept
    {
        const auto& det = eng.detector();
        const float hopSeconds = (float) det.getHop() / (float) sampleRate;

        if (! det.isVoiced())
        {
            average = -1.0f;
            notePitch = -1.0f;
            previous = -1.0f;
            prevSlope = 0.0f;
            vibReversals *= 0.8f;
            lockedTarget = -1;
            correction *= 0.85f;
            if (std::abs (correction) < 0.005f)
                correction = 0.0f;
            return;
        }

        const float pitch = hzToMidi (det.getHz());
        const int k = choiceIndex (v[key], 12);
        int maskBits = scaleMask (choiceIndex (v[scale], numScaleChoices));
        int bypassMask = 0;

        // Apply optional per-note Bypass / Remove overrides from UI keyboard strip.
        if (hasNoteOverrides.load (std::memory_order_relaxed))
        {
            const uint32_t packed = noteStatesPacked.load (std::memory_order_relaxed);
            int customMask = 0;
            for (int pc = 0; pc < 12; ++pc)
            {
                const int st = (int) ((packed >> (pc * 2)) & 3u);
                const int rel = ((pc - k) % 12 + 12) % 12;
                if (st == 1)
                    customMask |= (1 << rel);
                else if (st == 2)
                {
                    customMask |= (1 << rel);
                    bypassMask |= (1 << rel);
                }
            }
            if (customMask != 0)
                maskBits = customMask;
        }

        const int m = choiceIndex (v[mode], 3); // 0 natural, 1 hard, 2 ornament
        const bool ignVib = isOn (v[ignoreVib]);

        // Vibrato oscillation detector: tracks periodic 4-8 Hz slope sign reversals.
        if (previous >= 0.0f)
        {
            const float slope = pitch - previous;
            if (std::abs (slope) > 0.03f && std::abs (slope) < 1.2f)
            {
                if (prevSlope * slope < 0.0f)
                    vibReversals = std::min (6.0f, vibReversals + 1.0f);
                prevSlope = slope;
            }
            vibReversals *= std::exp (-hopSeconds / 0.28f);
        }
        const bool wideVibrato = ignVib && vibReversals >= 1.6f;

        if (average < 0.0f)
            average = pitch;
        if (notePitch < 0.0f)
        {
            notePitch = pitch;
        }
        else
        {
            const float diff = std::abs (pitch - notePitch);
            const float baseTau = wideVibrato ? 0.14f : 0.055f;
            const float tau = diff <= (wideVibrato ? 1.35f : 0.65f)
                                  ? baseTau
                                  : std::max (0.012f, baseTau / (1.0f + 2.5f * (diff - 0.65f)));
            notePitch += (1.0f - std::exp (-hopSeconds / tau)) * (pitch - notePitch);
        }

        const float avgCoef = 1.0f - std::exp (-hopSeconds / (0.12f + v[speed] * 0.001f));
        average += avgCoef * (pitch - average);

        const float reference = (m == 2 || wideVibrato) ? notePitch : ((m == 0) ? notePitch : pitch);

        int target = nearestScaleNote (reference, k, maskBits);
        const bool midiMode = isOn (v[midi]) && ctx.heldNotes != nullptr;
        if (midiMode)
        {
            float best = 1.0e9f;
            for (int note = 0; note < 128; ++note)
                if ((*ctx.heldNotes)[(size_t) note] && std::abs ((float) note - reference) < best)
                {
                    best = std::abs ((float) note - reference);
                    target = note;
                }
            lockedTarget = target;
        }
        else
        {
            const float hyst = wideVibrato ? 0.42f : (m == 1 ? 0.08f : 0.14f);
            if (lockedTarget >= 0 && ((maskBits >> (((lockedTarget - k) % 12 + 12) % 12)) & 1) != 0)
            {
                const float distLocked = std::abs ((float) lockedTarget - reference);
                const float distNew = std::abs ((float) target - reference);
                if (distLocked <= distNew + hyst)
                    target = lockedTarget;
            }
            lockedTarget = target;
        }

        // Bypass note: let pitch pass untouched when target note is marked Bypass.
        const int targetRel = ((target - k) % 12 + 12) % 12;
        if (! midiMode && ((bypassMask >> targetRel) & 1) != 0)
        {
            previous = pitch;
            correction *= 0.85f;
            return;
        }

        float wanted = (float) target - reference;

        // Auto-Tune Pro 11 Flex-Tune: narrows capture radius around target note so intentional
        // slides/melisma outside the zone stay expressive.
        const float flex = clampf (v[flexTune] / 100.0f, 0.0f, 1.0f);
        if (flex > 0.01f && ! midiMode && m != 1)
        {
            const float captureRadius = std::max (0.12f, 0.75f * (1.0f - 0.78f * flex));
            const float dist = std::abs (wanted);
            if (dist > captureRadius)
            {
                const float fade = std::exp (-3.2f * (dist - captureRadius));
                wanted *= fade;
            }
        }

        if (m == 0 && ! midiMode)
        {
            const float absW = std::abs (wanted);
            if (absW < 0.08f)
                wanted *= (absW / 0.08f) * (absW / 0.08f);
            const float vibrato = pitch - notePitch;
            const float keepVib = clampf (v[humanize] / 100.0f, 0.0f, 0.85f);
            wanted -= vibrato * (1.0f - keepVib);
        }
        previous = pitch;

        const float ms = m == 1 ? 0.0f : v[speed];
        const float coef = ms <= 0.5f ? 1.0f : 1.0f - std::exp (-hopSeconds * 1000.0f / ms);
        correction += coef * (wanted - correction);
        const float maxCorr = (m == 0 && ! midiMode) ? 3.5f : 6.0f;
        correction = clampf (correction, -maxCorr, maxCorr);
    }

    double sampleRate = 44100.0;
    int channels = 2;
    PsolaEngine engine, liveEngine;
    Biquad sibHp, sibLp;
    float sibHiSq = 0.0f, sibLoSq = 0.0f, sibEnvCoef = 0.01f, sibWetCoef = 0.01f, sibWetGate = 1.0f;
    bool lastLive = false;
    std::atomic<bool> liveActive { false };
    std::atomic<uint32_t> noteStatesPacked { 0x555555u }; // all 12 = 1 (active)
    std::atomic<bool> hasNoteOverrides { false };
    Smooth mixS;
    float correction = 0.0f, average = -1.0f, notePitch = -1.0f, previous = -1.0f;
    float prevSlope = 0.0f, vibReversals = 0.0f;
    int lockedTarget = -1;
};

// ---- Formant shift (pitch + formant, like a voice changer) --------------------------

class FormantShift final : public ModuleDsp
{
public:
    enum { pitch, formant, mix };

    void prepare (double sr, int, int numChannels) override
    {
        channels = std::clamp (numChannels, 1, 2);
        engine.prepare (sr, channels, 1);
        mixS.setTime (sr, 20.0);
        reset();
    }
    void reset() noexcept override
    {
        engine.reset();
        mixS.snap (-1.0f);
    }
    int getLatencySamples() const noexcept override { return engine.getLatencySamples(); }

    void process (const float* v, const ProcessContext&, float* const* ch, int nch, int n) noexcept override
    {
        if (mixS.cur < 0.0f)
        {
            mixS.snap (v[mix] / 100.0f);
            engine.setVoice (0, std::pow (2.0f, v[pitch] / 12.0f), std::pow (2.0f, v[formant] / 12.0f));
        }
        mixS.set (v[mix] / 100.0f);
        const int nc = std::min (nch, channels);

        for (int i = 0; i < n; ++i)
        {
            float frame[2] = { ch[0][i], nc > 1 ? ch[1][i] : ch[0][i] };
            if (engine.push (frame))
                engine.setVoice (0, std::pow (2.0f, v[pitch] / 12.0f), std::pow (2.0f, v[formant] / 12.0f));
            const float m = mixS.next();
            for (int c = 0; c < nc; ++c)
                ch[c][i] = engine.readDry (c) + (engine.read (0, c) - engine.readDry (c)) * m;
            if (nch > nc)
                ch[1][i] = ch[0][i];
        }
    }

private:
    int channels = 2;
    PsolaEngine engine;
    Smooth mixS;
};

// ---- Harmony (8 voices) -------------------------------------------------------------

class Harmony final : public ModuleDsp
{
public:
    enum { key, scale, mode, dry, wet, humanize, firstVoice };
    enum { vOn, vInterval, vLevel, vPan, perVoice };
    static constexpr int numVoices = 8;

    void prepare (double sr, int, int) override
    {
        sampleRate = sr;
        engine.prepare (sr, 1, numVoices);
        for (auto& g : gains)
            g.setTime (sr, 30.0);
        for (auto& p : pans)
            p.setTime (sr, 30.0);
        dryS.setTime (sr, 20.0);
        reset();
    }
    void reset() noexcept override
    {
        engine.reset();
        for (auto& g : gains)
            g.snap (0.0f);
        for (auto& p : pans)
            p.snap (0.0f);
        drift.fill (0.0f);
        dryS.snap (-1.0f);
    }
    int getLatencySamples() const noexcept override { return engine.getLatencySamples(); }

    void process (const float* v, const ProcessContext& ctx, float* const* ch, int nch, int n) noexcept override
    {
        if (dryS.cur < 0.0f)
            dryS.snap (v[dry] / 100.0f);
        dryS.set (v[dry] / 100.0f);
        const float wetGain = v[wet] / 100.0f;
        const int m = choiceIndex (v[mode], 3);

        // MIDI mode: voices take the held notes, lowest first.
        std::array<int, numVoices> midiNotes {};
        int held = 0;
        if (m == 2 && ctx.heldNotes != nullptr)
            for (int note = 0; note < 128 && held < numVoices; ++note)
                if ((*ctx.heldNotes)[(size_t) note])
                    midiNotes[(size_t) held++] = note;

        std::array<bool, numVoices> active {};
        for (int k = 0; k < numVoices; ++k)
        {
            const float* pv = v + firstVoice + k * perVoice;
            active[(size_t) k] = isOn (pv[vOn]) && (m != 2 || k < held);
            gains[(size_t) k].set (active[(size_t) k] ? dbToGain (pv[vLevel]) * wetGain : 0.0f);
            pans[(size_t) k].set (pv[vPan] / 100.0f);
        }

        for (int i = 0; i < n; ++i)
        {
            const float mono = nch > 1 ? 0.5f * (ch[0][i] + ch[1][i]) : ch[0][i];
            if (engine.push (&mono))
                updateVoices (v, m, midiNotes, active);

            const float d = engine.readDry (0) * dryS.next();
            float l = 0.0f, r = 0.0f;
            for (int k = 0; k < numVoices; ++k)
            {
                const float g = gains[(size_t) k].next();
                const float p = pans[(size_t) k].next();
                if (g <= 1.0e-5f)
                    continue;
                const float s = engine.read (k, 0) * g;
                l += s * std::sqrt (0.5f * (1.0f - p));
                r += s * std::sqrt (0.5f * (1.0f + p));
            }

            if (nch > 1)
            {
                ch[0][i] = d + l;
                ch[1][i] = d + r;
            }
            else
            {
                ch[0][i] = d + 0.7071f * (l + r);
            }
        }
    }

private:
    void updateVoices (const float* v, int m, const std::array<int, numVoices>& midiNotes,
                       const std::array<bool, numVoices>& active) noexcept
    {
        const auto& det = engine.detector();
        const float pitch = det.isVoiced() ? hzToMidi (det.getHz()) : -1.0f;
        const int k = choiceIndex (v[key], 12);
        const int maskBits = scaleMask (choiceIndex (v[scale], 7));
        const float driftAmount = v[humanize] / 100.0f * 0.12f; // up to 12 cents

        for (int vi = 0; vi < numVoices; ++vi)
        {
            if (! active[(size_t) vi])
            {
                engine.setVoice (vi, 1.0f, 1.0f, 0.0f);
                continue;
            }
            const float* pv = v + firstVoice + vi * perVoice;
            const int interval = (int) std::lround (pv[vInterval]);

            float semis = (float) interval;
            if (pitch > 0.0f)
            {
                if (m == 0)
                {
                    const int root = nearestScaleNote (pitch, k, maskBits);
                    semis = (float) (shiftByScaleDegrees (root, interval, k, maskBits) - root);
                }
                else if (m == 2)
                {
                    semis = (float) midiNotes[(size_t) vi] - pitch;
                }
            }
            else if (m == 2)
            {
                semis = 0.0f;
            }

            // Each voice wanders a little on its own, like separate singers.
            drift[(size_t) vi] = clampf (drift[(size_t) vi] * 0.995f + noise.next() * 0.01f, -1.0f, 1.0f);
            semis += drift[(size_t) vi] * driftAmount;

            engine.setVoice (vi, std::pow (2.0f, semis / 12.0f), 1.0f, 0.3f);
        }
    }

    double sampleRate = 44100.0;
    PsolaEngine engine;
    std::array<Smooth, numVoices> gains, pans;
    std::array<float, numVoices> drift {};
    Smooth dryS;
    Noise noise;
};

// ---- Note-tracking EQ ---------------------------------------------------------------

class TrackingEq final : public ModuleDsp
{
public:
    enum { harmonic, gain, q, glide };

    void prepare (double sr, int, int) override
    {
        sampleRate = sr;
        detector.prepare (sr);
        gainS.setTime (sr, 30.0);
        reset();
    }
    void reset() noexcept override
    {
        detector.reset();
        for (auto& f : filters)
            f.reset();
        freq = -1.0f;
        gainS.snap (0.0f);
    }
    void process (const float* v, const ProcessContext&, float* const* ch, int nch, int n) noexcept override
    {
        const float glideCoef = onePoleCoef (sampleRate, v[glide]);
        const int nc = std::min (nch, 2);
        for (int start = 0; start < n; start += 32)
        {
            const int end = std::min (n, start + 32);
            for (int i = start; i < end; ++i)
            {
                const float mono = nc > 1 ? 0.5f * (ch[0][i] + ch[1][i]) : ch[0][i];
                if (detector.push (mono) && detector.isVoiced())
                {
                    const float target = clampf (detector.getHz() * std::round (v[harmonic]), 20.0f, (float) sampleRate * 0.45f);
                    if (freq < 0.0f)
                        freq = target;
                    tracked = target;
                }
            }
            if (freq < 0.0f)
                continue; // nothing tracked yet: flat
            freq += (1.0f - std::pow (1.0f - glideCoef, (float) (end - start))) * (tracked - freq);
            gainS.set (v[gain]);
            const auto c = BiquadCoeffs::peak (sampleRate, freq, std::max (0.3f, v[q]), gainS.advance (end - start));
            for (int k = 0; k < nc; ++k)
            {
                filters[(size_t) k].set (c);
                for (int i = start; i < end; ++i)
                    ch[k][i] = filters[(size_t) k].process (ch[k][i]);
            }
        }
    }

private:
    double sampleRate = 44100.0;
    PitchDetector detector;
    std::array<Biquad, 2> filters;
    float freq = -1.0f, tracked = 100.0f;
    Smooth gainS;
};

std::vector<ParamSpec> harmonyParams()
{
    static const char* ids[8][4] = {
        { "harm_v1_on", "harm_v1_interval", "harm_v1_level", "harm_v1_pan" },
        { "harm_v2_on", "harm_v2_interval", "harm_v2_level", "harm_v2_pan" },
        { "harm_v3_on", "harm_v3_interval", "harm_v3_level", "harm_v3_pan" },
        { "harm_v4_on", "harm_v4_interval", "harm_v4_level", "harm_v4_pan" },
        { "harm_v5_on", "harm_v5_interval", "harm_v5_level", "harm_v5_pan" },
        { "harm_v6_on", "harm_v6_interval", "harm_v6_level", "harm_v6_pan" },
        { "harm_v7_on", "harm_v7_interval", "harm_v7_level", "harm_v7_pan" },
        { "harm_v8_on", "harm_v8_interval", "harm_v8_level", "harm_v8_pan" },
    };
    static const char* names[8][4] = {
        { "Harmony V1 On", "Harmony V1 Interval", "Harmony V1 Level", "Harmony V1 Pan" },
        { "Harmony V2 On", "Harmony V2 Interval", "Harmony V2 Level", "Harmony V2 Pan" },
        { "Harmony V3 On", "Harmony V3 Interval", "Harmony V3 Level", "Harmony V3 Pan" },
        { "Harmony V4 On", "Harmony V4 Interval", "Harmony V4 Level", "Harmony V4 Pan" },
        { "Harmony V5 On", "Harmony V5 Interval", "Harmony V5 Level", "Harmony V5 Pan" },
        { "Harmony V6 On", "Harmony V6 Interval", "Harmony V6 Level", "Harmony V6 Pan" },
        { "Harmony V7 On", "Harmony V7 Interval", "Harmony V7 Level", "Harmony V7 Pan" },
        { "Harmony V8 On", "Harmony V8 Interval", "Harmony V8 Level", "Harmony V8 Pan" },
    };
    static const char* groups[8] = { "V1", "V2", "V3", "V4", "V5", "V6", "V7", "V8" };
    // Default stack: 3rd up, 5th up, 4th down, octave down on; the rest ready to switch on.
    static constexpr float intervals[8] = { 2, 4, -3, -7, 7, -2, 5, -5 };
    static constexpr float pans[8] = { -40, 40, -70, 70, 0, -25, 25, 0 };

    std::vector<ParamSpec> p {
        P::choice ("harm_key", "Harmony Key", "Key", keyChoices, 0).inGroup ("GLOBAL"),
        P::choice ("harm_scale", "Harmony Scale", "Scale", scaleChoices, 1).inGroup ("GLOBAL"),
        P::choice ("harm_mode", "Harmony Mode", "Mode", "Scale|Semitones|MIDI", 0).inGroup ("GLOBAL"),
        P::pct ("harm_dry", "Harmony Dry", "Dry", 0.0f, 100.0f, 100.0f).inGroup ("GLOBAL"),
        P::pct ("harm_wet", "Harmony Wet", "Wet", 0.0f, 100.0f, 70.0f).inGroup ("GLOBAL"),
        P::pct ("harm_humanize", "Harmony Humanize", "Humanize", 0.0f, 100.0f, 30.0f).inGroup ("GLOBAL"),
    };
    for (int k = 0; k < 8; ++k)
    {
        p.push_back (P::toggle (ids[k][0], names[k][0], "On", k < 4).inGroup (groups[k]));
        p.push_back (P::integer (ids[k][1], names[k][1], "Interval", -24.0f, 24.0f, intervals[k]).inGroup (groups[k]));
        p.push_back (P::db (ids[k][2], names[k][2], "Level", -36.0f, 6.0f, -6.0f).inGroup (groups[k]));
        p.push_back (P::pct (ids[k][3], names[k][3], "Pan", -100.0f, 100.0f, pans[k]).inGroup (groups[k]));
    }
    return p;
}
} // namespace

ModuleInfo makeTuneInfo()
{
    return { "tune", "Pitch Correction", "Tune", "Ch\xe1\xbb\x89nh cao \xc4\x91\xe1\xbb\x99: 14 thang \xc3\xa2m, Flex-Tune, B\xe1\xbb\x8f qua rung, Gi\xe1\xbb\xaf \xc3\xa2m x\xc3\xac v\xc3\xa0 Formant t\xc3\xad" "ch h\xe1\xbb\xa3p", Category::Pitch, "tune_on", true,
             {
                 P::choice ("tune_key", "Tune Key", "Key", keyChoices, 0),
                 P::choice ("tune_scale", "Tune Scale", "Scale", scaleChoices, 0),
                 P::choice ("tune_mode", "Tune Mode", "Mode", "Natural|Hard|Ornament", 0),
                 P::ms ("tune_speed", "Tune Speed", "Speed", 0.0f, 400.0f, 20.0f, 60.0f),
                 P::pct ("tune_humanize", "Tune Humanize", "Humanize", 0.0f, 100.0f, 20.0f),
                 P::toggle ("tune_midi", "Tune MIDI", "MIDI", false),
                 P::pct ("tune_mix", "Tune Mix", "Mix", 0.0f, 100.0f, 100.0f),
                 P::toggle ("tune_live", "Tune Live Low-Latency", "Thu live", false),
                 P::pct ("tune_flex", "Tune Flex-Tune", "Flex-Tune", 0.0f, 100.0f, 0.0f),
                 P::toggle ("tune_ign_vib", "Tune Ignore Vibrato", "Bo qua rung", true),
                 P::toggle ("tune_sib_bypass", "Tune Keep Sibilants", "Giu am xi", true),
                 P::semis ("tune_formant", "Tune Formant", "Formant", -12.0f, 12.0f, 0.0f),
             },
             [] { return std::make_unique<PitchCorrection>(); }, MeterKind::Cents };
}

ModuleInfo makeFormantInfo()
{
    return { "formant", "Formant Shift", "Formant", "\xc4\x90\xe1\xbb\x95i cao \xc4\x91\xe1\xbb\x99 v\xc3\xa0 formant ri\xc3\xaang: Formant \xc3\xa2m cho gi\xe1\xbb\x8dng d\xc3\xa0y, t\xe1\xbb\x91i; d\xc6\xb0\xc6\xa1ng cho gi\xe1\xbb\x8dng m\xe1\xbb\x8fng", Category::Pitch, "formant_on", true,
             {
                 P::semis ("formant_pitch", "Formant Pitch", "Pitch", -12.0f, 12.0f, 0.0f),
                 P::semis ("formant_formant", "Formant Formant", "Formant", -12.0f, 12.0f, -3.0f),
                 P::pct ("formant_mix", "Formant Mix", "Mix", 0.0f, 100.0f, 100.0f),
             },
             [] { return std::make_unique<FormantShift>(); }, MeterKind::None };
}

ModuleInfo makeHarmonyInfo()
{
    return { "harmony", "Harmony", "Harmony", "B\xc3\xa8 8 gi\xe1\xbb\x8dng (m\xe1\xba\xb7" "c \xc4\x91\xe1\xbb\x8bnh 4): theo thang \xc3\xa2m, theo s\xe1\xbb\x91 b\xc3\xa1n cung c\xe1\xbb\x91 \xc4\x91\xe1\xbb\x8bnh ho\xe1\xba\xb7" "c theo n\xe1\xbb\x91t MIDI. Interval = s\xe1\xbb\x91 b\xe1\xba\xad" "c trong thang \xc3\xa2m", Category::Pitch, "harmony_on", true,
             harmonyParams(), [] { return std::make_unique<Harmony>(); }, MeterKind::None };
}

ModuleInfo makeTrackEqInfo()
{
    return { "trackeq", "Tracking EQ", "TrackEQ", "EQ b\xc3\xa1m n\xe1\xbb\x91t: b\xc4\x83ng peak t\xe1\xbb\xb1 \xc4\x91i theo cao \xc4\x91\xe1\xbb\x99 (h\xc3\xa0i 1 = n\xe1\xbb\x91t g\xe1\xbb\x91" "c, h\xe1\xbb\xa3p 808 v\xc3\xa0 bass)", Category::Tone, "trackeq_on", true,
             {
                 P::integer ("trackeq_harmonic", "TrackEQ Harmonic", "Harmonic", 1.0f, 8.0f, 1.0f),
                 P::db ("trackeq_gain", "TrackEQ Gain", "Gain", -18.0f, 18.0f, 4.0f),
                 P::make ("trackeq_q", "TrackEQ Q", "Q", 0.5f, 20.0f, 4.0f, Unit::Q).skew (4.0f),
                 P::ms ("trackeq_glide", "TrackEQ Glide", "Glide", 1.0f, 200.0f, 30.0f, 30.0f),
             },
             [] { return std::make_unique<TrackingEq>(); }, MeterKind::None };
}
} // namespace ttmix::dsp
