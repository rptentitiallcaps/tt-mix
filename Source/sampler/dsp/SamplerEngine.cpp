#include "SamplerEngine.h"
#include "dsp/FastMath.h"
#include "dsp/SimdKernels.h"
#include "Scales.h"

#include <algorithm>
#include <cmath>

namespace ttmix::sampler
{
namespace
{
    constexpr float silence = 1.0e-5f;
    constexpr int endFadeFrames = 72;     // 1.5 ms anti-click fade at slice end, in source frames
    constexpr int diskChunk = 8192;       // frames read per voice per pass
    constexpr double loopFadeSeconds = 0.006; // Lap o: crossfade where the loop starts again

    inline float coefFor (double sampleRate, float ms) noexcept
    {
        // One-pole coefficient: the level falls to ~0.1 % in `ms` (-60 dB).
        const double n = std::max (1.0, (double) ms * 0.001 * sampleRate);
        return (float) std::exp (std::log (0.001) / n);
    }

    inline float clampf (float v, float lo, float hi) noexcept { return std::min (hi, std::max (lo, v)); }

    // LFO cycles per second: free rate, or a note length at the song tempo.
    inline double lfoRate (const LfoSettings& lfo, double tempo) noexcept
    {
        static constexpr double beats[] = { 16.0, 8.0, 4.0, 2.0, 1.0, 0.5, 0.25, 0.125 };
        return lfo.sync ? std::max (1.0, tempo) / 60.0 / beats[std::clamp (lfo.division, 0, 7)]
                        : std::clamp ((double) lfo.rateHz, 0.01, 40.0);
    }

    // Velocity curve: amount 0 = every hit at full level, 1 = level follows velocity squared.
    inline float velocityGain (float velocity, float amount) noexcept
    {
        const float v = clampf (velocity, 0.0f, 1.0f);
        return 1.0f - clampf (amount, 0.0f, 1.0f) * (1.0f - v * v);
    }

    inline float hermite (float xm1, float x0, float x1, float x2, float t) noexcept
    {
        const float c1 = 0.5f * (x1 - xm1);
        const float c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
        const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
        return ((c3 * t + c2) * t + c1) * t + x0;
    }

    // Precomputed 4-band x 256-phase x 32-tap Blackman-Harris Polyphase Sinc LUT (128 KB, L2 resident).
    // Replaces 128 runtime sin/cos calls per sample with a single SIMD dot-product (100x+ faster, < -80 dB foldback).
    struct PolyphaseSincTable
    {
        static constexpr int kBands = 4;
        static constexpr int kPhases = 256;
        static constexpr int kTaps = 32;
        static constexpr int kHalf = 16;
        static constexpr double kCutoffs[kBands] = { 0.74, 0.52, 0.36, 0.24 };

        alignas(64) float coeffs[kBands][kPhases + 1][kTaps] {};

        PolyphaseSincTable() noexcept
        {
            constexpr double pi = 3.14159265358979323846;
            for (int b = 0; b < kBands; ++b)
            {
                const double fc = kCutoffs[b];
                for (int p = 0; p <= kPhases; ++p)
                {
                    const double frac = (double) p / (double) kPhases;
                    double row[kTaps] {};
                    double wSum = 0.0;
                    for (int t = 0; t < kTaps; ++t)
                    {
                        const int k = t - kHalf + 1;
                        const double x = (double) k - frac;
                        const double u = (x + (double) kHalf) / (double) kTaps;
                        if (u <= 0.0 || u >= 1.0)
                            continue;
                        const double win = 0.35875 - 0.48829 * std::cos (2.0 * pi * u)
                                         + 0.14128 * std::cos (4.0 * pi * u)
                                         - 0.01168 * std::cos (6.0 * pi * u);
                        const double arg = pi * fc * x;
                        const double sc = std::abs (arg) < 1.0e-7 ? fc : (std::sin (arg) / (pi * x));
                        const double w = sc * win;
                        row[t] = w;
                        wSum += w;
                    }
                    const double inv = wSum > 1.0e-9 ? (1.0 / wSum) : 1.0;
                    for (int t = 0; t < kTaps; ++t)
                        coeffs[b][p][t] = (float) (row[t] * inv);
                }
            }
        }

        static const PolyphaseSincTable& instance() noexcept
        {
            static const PolyphaseSincTable tbl;
            return tbl;
        }
    };

    inline int sincBandForInc (double inc) noexcept
    {
        if (inc <= 1.25) return 0;
        if (inc <= 1.75) return 1;
        if (inc <= 2.50) return 2;
        return 3;
    }

    template <typename SampleGetter>
    inline float sinc16 (SampleGetter&& get, int64_t ip, double frac, double inc) noexcept
    {
        const auto& tbl = PolyphaseSincTable::instance();
        const int band = sincBandForInc (inc);
        const double safeFrac = std::isfinite (frac) ? std::clamp (frac, 0.0, 0.9999999) : 0.0;
        const double pf = safeFrac * (double) PolyphaseSincTable::kPhases;
        const int p0 = std::clamp ((int) pf, 0, PolyphaseSincTable::kPhases - 1);
        const float alpha = (float) (pf - (double) p0);

        alignas(32) float win[32];
        const int64_t base = ip - (PolyphaseSincTable::kHalf - 1);
        for (int t = 0; t < 32; ++t)
            win[t] = get (base + t);

        return ttmix::dsp::simd::polyphaseDot32 (win, tbl.coeffs[band][p0], tbl.coeffs[band][p0 + 1], alpha);
    }

    // Contiguous fast-path: zero-copy SIMD directly on memory-resident sample buffer!
    inline float sinc16Contiguous (const float* data, int64_t ip, double frac, int band) noexcept
    {
        const auto& tbl = PolyphaseSincTable::instance();
        const double safeFrac = std::isfinite (frac) ? std::clamp (frac, 0.0, 0.9999999) : 0.0;
        const double pf = safeFrac * (double) PolyphaseSincTable::kPhases;
        const int p0 = std::clamp ((int) pf, 0, PolyphaseSincTable::kPhases - 1);
        const float alpha = (float) (pf - (double) p0);
        return ttmix::dsp::simd::polyphaseDot32 (data + (ip - 15), tbl.coeffs[band][p0], tbl.coeffs[band][p0 + 1], alpha);
    }
}

void SamplerEngine::prepare (double sr)
{
    sampleRate = sr > 0.0 ? sr : 44100.0;
    killStep = (float) (1.0 / (0.003 * sampleRate));   // 3 ms fade when a voice is cut
    gainCoef = (float) (1.0 - std::exp (-1.0 / (0.005 * sampleRate)));
    for (auto& s : streams)
        for (auto& ch : s.ring)
            ch.assign ((size_t) ringFrames, 0.0f);
    for (auto& ch : diskScratch)
        ch.assign ((size_t) diskChunk, 0.0f);
    padBus.assign ((size_t) numPads * 2 * chunkFrames, 0.0f);
    sendBus.assign ((size_t) numSends * 2 * chunkFrames, 0.0f);
    for (auto& c : capture)
        c.assign ((size_t) (maxCaptureSeconds * sampleRate), 0.0f);
    captureWanted.store (captureOff);
    captureRunning.store (false);
    reset();
}

void SamplerEngine::startCapture (int source) noexcept
{
    captureDone.store (false);
    captureLength.store (0);
    captureWanted.store (source < -1 || source >= numPads ? captureOff : source);
}

void SamplerEngine::takeCapture (std::vector<float>& left, std::vector<float>& right)
{
    const auto n = (size_t) std::min<int64_t> (captureLength.load(), (int64_t) capture[0].size());
    left.assign (capture[0].begin(), capture[0].begin() + (std::ptrdiff_t) n);
    right.assign (capture[1].begin(), capture[1].begin() + (std::ptrdiff_t) n);
    captureDone.store (false);
}

void SamplerEngine::reset() noexcept
{
    for (int i = 0; i < maxVoices; ++i)
        if (voices[(size_t) i].stage != Stage::Off)
            stopVoice (voices[(size_t) i], i);
    for (auto& v : voices)
        v = Voice {};
    for (auto& l : levels)
        l.store (0.0f);
    voicesActive.store (0);
    keyMap.fill (-1);
    numHeld = 0;
    bend = bendSmoothed = 0.0f;
    roundRobin.fill (0);
    pending.fill (Pending {});
    numPending = 0;
    gridBeat = gridBarStart = 0.0;
}

float SamplerEngine::nextRandom() noexcept
{
    rngState ^= rngState << 13;
    rngState ^= rngState >> 17;
    rngState ^= rngState << 5;
    return (float) ((double) rngState / 2147483647.5 - 1.0);
}

SampleData* SamplerEngine::pickLayer (int slot, float velocity) noexcept
{
    // Layers whose velocity range holds this hit; several take turns.
    const auto& pad = snapshot->pads[(size_t) slot];
    const int vel = (int) std::lround (clampf (velocity, 0.0f, 1.0f) * 127.0f);
    std::array<SampleData*, maxLayers> fit {};
    int n = 0;
    for (int l = 0; l < maxLayers; ++l)
    {
        auto* smp = l == 0 ? snapshot->samples[(size_t) slot] : snapshot->layers[(size_t) slot][(size_t) l - 1];
        const auto& r = pad.layerVel[(size_t) l];
        if (smp != nullptr && vel >= r.lo && vel <= r.hi)
            fit[(size_t) n++] = smp;
    }
    if (n == 0)
        return snapshot->samples[(size_t) slot]; // nothing fits: the pad's own sample
    const int pick = roundRobin[(size_t) slot] % n;
    roundRobin[(size_t) slot] = (uint8_t) ((roundRobin[(size_t) slot] + 1) % 240);
    return fit[(size_t) pick];
}

void SamplerEngine::modValues (Voice& v, const PadSettings& pad, double tempo, float* targets) noexcept
{
    for (int t = 0; t < numModTargets; ++t)
        targets[t] = 0.0f;
    float src[numModSources] {};
    for (int l = 0; l < 2; ++l)
    {
        const auto& lfo = pad.lfo[(size_t) l];
        const double phase = lfo.retrigger ? v.lfoPhase[l] : std::fmod (clockSeconds * lfoRate (lfo, tempo), 1.0);
        float value = 0.0f;
        switch (lfo.shape)
        {
            case 1: value = (float) (phase < 0.5 ? 4.0 * phase - 1.0 : 3.0 - 4.0 * phase); break;
            case 2: value = (float) (1.0 - 2.0 * phase); break;
            case 3: value = phase < 0.5 ? 1.0f : -1.0f; break;
            case 4: value = v.lfoHold[l]; break;
            default: value = (float) std::sin (6.283185307179586 * phase); break;
        }
        src[(int) ModSource::Lfo1 + l] = value;
            }
    for (int e = 0; e < 2; ++e)
    {
        const auto& env = pad.modEnv[(size_t) e];
        const double a = std::max (0.0, (double) env.attackMs) * 0.001, d = std::max (0.005, (double) env.decayMs * 0.001);
        src[(int) ModSource::Env1 + e] = (float) (v.time < a ? v.time / a : std::exp (-6.9 * (v.time - a) / d));
    }
    src[(int) ModSource::Velocity] = v.velocity;
    src[(int) ModSource::ModWheel] = modWheel;
    src[(int) ModSource::Aftertouch] = aftertouch;
    src[(int) ModSource::Random] = v.noteRandom;
    for (int m = 0; m < numMacros; ++m)
        src[(int) ModSource::Macro1 + m] = macros[(size_t) m];

    for (const auto& r : pad.mod)
        if (r.source > 0 && r.source < numModSources && r.target > 0 && r.target < numModTargets)
            targets[r.target] += src[r.source] * clampf (r.amount, -1.0f, 1.0f);
}

int SamplerEngine::findVoice() noexcept
{
    for (int i = 0; i < maxVoices; ++i)
        if (voices[(size_t) i].stage == Stage::Off)
            return i;
    return -1;
}

void SamplerEngine::killVoice (Voice& v) noexcept
{
    if (v.stage != Stage::Off)
        v.stage = Stage::Kill;
}

double SamplerEngine::currentTempo() const noexcept
{
    return hostTempo > 0.0 ? hostTempo : (snapshot != nullptr ? snapshot->songTempo : 120.0);
}

double SamplerEngine::nextLine (int mode, double from) const noexcept
{
    const double period = mode == 1 ? 1.0 : beatsPerBar;
    const double base = mode == 1 ? 0.0 : gridBarStart;
    return base + std::ceil ((from - base) / period - 1.0e-9) * period;
}

void SamplerEngine::cancelPending (int slot) noexcept
{
    for (auto& p : pending)
        if (p.slot == slot)
        {
            p = Pending {};
            --numPending;
        }
}

void SamplerEngine::setTransport (double ppq, double barStartPpq) noexcept
{
    if (ppq < 0.0)
        return; // stopped: the grid keeps counting on its own
    const double delta = ppq - gridBeat;
    gridBeat = ppq;
    if (barStartPpq >= 0.0)
        gridBarStart = barStartPpq;
    if (numPending > 0 && (delta < -0.01 || delta > 0.25)) // the DAW jumped: wait for a line from there
        for (auto& p : pending)
            if (p.slot >= 0)
                p.target = nextLine (p.mode, gridBeat);
}

void SamplerEngine::noteOn (int slot, float velocity) noexcept
{
    if (snapshot == nullptr || slot < 0 || slot >= numSlots || snapshot->samples[(size_t) slot] == nullptr)
        return;

    // Lap o: on a ONE-SHOT pad, tapping toggles Latch (tap 1 = start/queue loop, tap 2 = stop/cancel).
    const auto& pad = snapshot->pads[(size_t) slot];
    if (slot < numPads && pad.loopBars > 0 && pad.oneShot)
    {
        // If already queued for next beat/bar, 2nd tap cancels the queued launch.
        for (const auto& p : pending)
            if (p.slot == slot)
            {
                cancelPending (slot);
                return;
            }
        // If already looping on this pad, 2nd tap stops it cleanly (3 ms fade).
        bool stoppedExisting = false;
        for (auto& v : voices)
            if (v.slot == slot && v.keyNote < 0 && v.stage != Stage::Off && v.stage != Stage::Kill && ! v.released)
            {
                killVoice (v);
                stoppedExisting = true;
            }
        if (stoppedExisting)
            return;
    }

    // Lap o with a launch: wait for the next beat or bar line.
    if (slot < numPads && pad.loopBars > 0 && pad.loopStart > 0)
    {
        const int mode = std::clamp (pad.loopStart, 1, 2);
        const double target = nextLine (mode, gridBeat);
        if (target - gridBeat > 1.0e-6)
        {
            cancelPending (slot);
            for (auto& p : pending)
                if (p.slot < 0)
                {
                    p = { slot, mode, velocity, target };
                    ++numPending;
                    return;
                }
        }
    }
    noteOnNow (slot, velocity);
}

void SamplerEngine::noteOnNow (int slot, float velocity) noexcept
{
    const auto& pad = snapshot->pads[(size_t) slot];

    // Choke groups and mono pads cut what is playing (3 ms fade, no click).
    for (auto& v : voices)
    {
        if (v.stage == Stage::Off || v.stage == Stage::Kill)
            continue;
        const bool samePad = v.slot == slot;
        const bool choked = pad.choke > 0 && ! samePad && v.slot >= 0
                            && snapshot->pads[(size_t) v.slot].choke == pad.choke;
        if ((samePad && (pad.mono || pad.loopBars > 0)) || choked) // a loop hit again starts over
            killVoice (v);
    }

    startNote (slot, velocity, -1, 0.0f, 0.0f);
}

void SamplerEngine::startNote (int slot, float velocity, int keyNote, float fromSemis, float toSemis) noexcept
{
    const int free = findVoice();
    if (free >= 0)
    {
        startVoice (free, slot, velocity, keyNote, fromSemis, toSemis);
        return;
    }

    // All voices busy: fade out the quietest releasing voice, else the oldest, and start the
    // new note in it once the fade is done.
    int victim = -1;
    float quietest = 2.0f;
    for (int i = 0; i < maxVoices; ++i)
    {
        const auto& v = voices[(size_t) i];
        if ((v.stage == Stage::Release || v.stage == Stage::Kill) && v.env < quietest)
        {
            quietest = v.env;
            victim = i;
        }
    }
    if (victim < 0)
    {
        uint32_t oldest = UINT32_MAX;
        for (int i = 0; i < maxVoices; ++i)
            if (voices[(size_t) i].age < oldest)
            {
                oldest = voices[(size_t) i].age;
                victim = i;
            }
    }
    auto& v = voices[(size_t) victim];
    killVoice (v);
    v.keyNote = -1;
    v.pendingSlot = slot;
    v.pendingVelocity = velocity;
    v.pendingKey = keyNote;
    v.pendingFrom = fromSemis;
    v.pendingTo = toSemis;
}

void SamplerEngine::startVoice (int index, int slot, float velocity, int keyNote, float fromSemis, float toSemis) noexcept
{
    auto& v = voices[(size_t) index];
    auto* sample = pickLayer (slot, velocity);
    const auto& pad = snapshot->pads[(size_t) slot];
    if (sample == nullptr || sample->length < 2)
        return;

    const double s = clampf (pad.start, 0.0f, 1.0f), e = clampf (pad.end, 0.0f, 1.0f);
    const auto len = (double) sample->length;
    v = Voice {};
    v.slot = slot;
    v.sample = sample;
    v.play = snapshot->play[(size_t) slot];
    if (sample != snapshot->samples[(size_t) slot])
        v.play.baked = false; // an extra layer is never a stretch render
    v.startFrame = (int64_t) (std::min (s, e) * (len - 1.0));
    v.endFrame = std::max (v.startFrame + 1, (int64_t) (std::max (s, e) * len));
    v.pos = (double) v.startFrame;
    v.inc = std::pow (2.0, (pad.tune + pad.fine * 0.01) / 12.0) * sample->sampleRate / sampleRate;
    v.velocity = velocity;
    v.env = 0.0f;
    v.stage = Stage::Attack;
    v.cutoff = pad.cutoffHz;
    v.age = ++ageCounter;
    v.keyNote = keyNote;
    v.keyRoot = keyNote >= 0 ? keyNote - (int) std::lround (toSemis) : 60;
    v.semis = fromSemis;
    glideTo (v, toSemis);

    // Modulation state; a Start route moves the start point once, at the hit.
    v.noteRandom = nextRandom();
    for (int l = 0; l < 2; ++l)
    {
        v.lfoPhase[l] = 0.0;
        v.lfoHold[l] = nextRandom();
    }
    {
        float mods[numModTargets];
        modValues (v, pad, 0.0, mods);
        if (std::abs (mods[(int) ModTarget::Start]) > 1.0e-4f)
        {
            const auto shift = (int64_t) ((double) mods[(int) ModTarget::Start] * 0.5 * len);
            v.startFrame = std::clamp<int64_t> (v.startFrame + shift, 0, v.endFrame - 1);
            v.pos = (double) v.startFrame;
        }
    }

    sample->voiceRefs.fetch_add (1);

    seekStream (v, index);
}

void SamplerEngine::seekStream (Voice& v, int index) noexcept
{
    // Streamed part: tell the disk thread where to start (a little before the read position
    // for the interpolator) and bump the generation so stale reads are discarded.
    auto* sample = v.sample;
    auto& st = streams[(size_t) index];
    const auto from = (int64_t) v.pos;
    v.streamFrom = std::max (sample->preloadLength, from - 2);
    if (! sample->fullyLoaded() && sample->stream != nullptr && v.endFrame > sample->preloadLength)
    {
        const uint64_t gen = ((st.state.load() >> stateShift) + 1) & 0xffffff;
        st.readPos.store (from);
        st.state.store ((gen << stateShift) | ((uint64_t) v.streamFrom & filledMask));
        st.sample.store (sample);
    }
}

void SamplerEngine::stopVoice (Voice& v, int index) noexcept
{
    auto& st = streams[(size_t) index];
    st.sample.store (nullptr);
    st.state.store (((st.state.load() >> stateShift) + 1) << stateShift); // new generation, nothing filled
    if (v.sample != nullptr)
        v.sample->voiceRefs.fetch_sub (1);
    v.sample = nullptr;
    v.stage = Stage::Off;
    v.slot = -1;
}

void SamplerEngine::noteOff (int slot) noexcept
{
    if (snapshot == nullptr || slot < 0 || slot >= numSlots)
        return;
    const auto& pad = snapshot->pads[(size_t) slot];
    // ONE-SHOT pads ignore note-off (both plain hits and Latch-mode bar loops).
    // GATE pads (oneShot == false) stop or cancel queued launches on note-off.
    if (pad.oneShot)
        return;
    cancelPending (slot);
    for (auto& v : voices)
        if (v.slot == slot && v.keyNote < 0 && v.stage != Stage::Off && v.stage != Stage::Kill && ! v.released)
        {
            v.released = true;
            v.stage = Stage::Release;
        }
}

void SamplerEngine::allNotesOff() noexcept
{
    pending.fill (Pending {});
    numPending = 0;
    for (auto& v : voices)
    {
        v.pendingSlot = -1;
        killVoice (v);
    }
    keyMap.fill (-1);
    numHeld = 0;
}

void SamplerEngine::glideTo (Voice& v, float target) const noexcept
{
    v.targetSemis = target;
    const float ms = snapshot != nullptr ? snapshot->keys.glideMs : 0.0f;
    const double frames = (double) ms * 0.001 * sampleRate;
    if (frames < 1.0 || v.keyNote < 0)
    {
        v.semis = target;
        v.glideStep = 0.0f;
        return;
    }
    v.glideStep = (float) (std::abs (target - v.semis) / frames);
}

int SamplerEngine::monoKeyVoice() const noexcept
{
    int best = -1;
    uint32_t newest = 0;
    for (int i = 0; i < maxVoices; ++i)
    {
        const auto& v = voices[(size_t) i];
        if (v.keyNote >= 0 && v.stage != Stage::Off && v.stage != Stage::Kill && ! v.released && v.age >= newest)
        {
            newest = v.age;
            best = i;
        }
    }
    return best;
}

void SamplerEngine::keyOn (int note, float velocity) noexcept
{
    if (snapshot == nullptr || note < 0 || note > 127)
        return;
    const auto& k = snapshot->keys;
    int scale = 0, scaleKey = 0;
    keysScaleFor (k, snapshot->songKey, snapshot->songMinor, scale, scaleKey);
    const int played = quantizeToScale (note, scale, scaleKey);

    // The keys' own sounds (a folder, one per zone) or sound when they have them; else
    // multi-sample (the zone's pad and root note), else the source pad.
    int slot = k.sourcePad, root = k.rootNote;
    if (snapshot->keyZones && snapshot->zonePad[(size_t) played] >= 0)
    {
        slot = snapshot->zonePad[(size_t) played];
        root = snapshot->zoneRoot[(size_t) played];
    }
    else if (snapshot->samples[(size_t) keysSlot] != nullptr)
        slot = keysSlot;
    else if (k.multi && snapshot->zonePad[(size_t) played] >= 0)
    {
        slot = snapshot->zonePad[(size_t) played];
        root = snapshot->zoneRoot[(size_t) played];
    }
    if (slot < 0 || slot >= numSlots || slot == previewSlot || snapshot->samples[(size_t) slot] == nullptr)
        return;

    keyMap[(size_t) note] = (int8_t) played;
    const float semis = (float) (played - root);

    if (k.mode == 0)
    {
        // Poly: the same note again cuts the previous one (3 ms fade).
        for (auto& v : voices)
            if (v.keyNote == played && v.stage != Stage::Off)
                killVoice (v);
        startNote (slot, velocity, played, semis, semis);
        return;
    }

    // Mono and slide keep a stack of held notes; releasing one goes back to the previous.
    int w = 0;
    for (int i = 0; i < numHeld; ++i)
        if (heldKeys[(size_t) i] != played)
            heldKeys[(size_t) w++] = heldKeys[(size_t) i];
    numHeld = w;
    if (numHeld == (int) heldKeys.size())
    {
        std::copy (heldKeys.begin() + 1, heldKeys.end(), heldKeys.begin());
        --numHeld;
    }
    heldKeys[(size_t) numHeld++] = (int8_t) played;

    const int mv = monoKeyVoice();
    if (mv < 0)
    {
        startNote (slot, velocity, played, semis, semis);
        return;
    }

    auto& v = voices[(size_t) mv];
    if (k.mode == 2)
    {
        // Slide: same voice, same envelope, the pitch glides (808 slides).
        v.keyNote = played;
        glideTo (v, (float) (played - v.keyRoot)); // the voice keeps its own zone
        return;
    }

    // Mono: new attack, starting from the pitch that was sounding.
    const float from = v.semis;
    killVoice (v);
    v.keyNote = -1;
    for (auto& other : voices)
        if (other.keyNote >= 0 && other.stage != Stage::Off)
            killVoice (other);
    startNote (slot, velocity, played, from, semis);
}

void SamplerEngine::keyOff (int note) noexcept
{
    if (snapshot == nullptr || note < 0 || note > 127)
        return;
    const int played = keyMap[(size_t) note];
    keyMap[(size_t) note] = -1;
    if (played < 0)
        return;

    auto release = [] (Voice& v) {
        if (v.stage != Stage::Off && v.stage != Stage::Kill && ! v.released)
        {
            v.released = true;
            v.stage = Stage::Release;
        }
    };

    const auto& k = snapshot->keys;
    if (k.mode == 0)
    {
        for (auto& v : voices)
            if (v.keyNote == played)
                release (v);
        return;
    }

    int w = 0;
    for (int i = 0; i < numHeld; ++i)
        if (heldKeys[(size_t) i] != played)
            heldKeys[(size_t) w++] = heldKeys[(size_t) i];
    numHeld = w;

    const int mv = monoKeyVoice();
    if (mv < 0 || voices[(size_t) mv].keyNote != played)
        return;
    auto& v = voices[(size_t) mv];
    if (numHeld > 0)
    {
        v.keyNote = heldKeys[(size_t) numHeld - 1];
        glideTo (v, (float) (v.keyNote - v.keyRoot));
    }
    else
        release (v);
}

float SamplerEngine::frameAt (const Voice& v, int index, int64_t frame, int ch, int64_t filled) const noexcept
{
    const auto* s = v.sample;
    if (frame < 0 || frame >= s->length)
        return 0.0f;
    const int c = ch < s->numChannels ? ch : 0;
    if (frame < s->preloadLength)
        return s->preload[c][(size_t) frame];
    if (frame >= v.streamFrom && frame < filled)
        return streams[(size_t) index].ring[c][(size_t) (frame & (ringFrames - 1))];
    return 0.0f;
}

void SamplerEngine::render (float* const* outs, int numPairs, int numSamples) noexcept
{
    const double samplesPerBeat = 60.0 / std::max (1.0, currentTempo()) * sampleRate;
    int start = 0;
    while (start < numSamples)
    {
        int n = std::min (chunkFrames, numSamples - start);

        // Hits waiting for a line start on it, to the sample: the chunk ends where one is due.
        if (numPending > 0)
        {
            for (auto& p : pending)
                if (p.slot >= 0 && (p.target - gridBeat) * samplesPerBeat < 0.5)
                {
                    const int slot = p.slot;
                    const float vel = p.velocity;
                    p = Pending {};
                    --numPending;
                    if (snapshot != nullptr && snapshot->samples[(size_t) slot] != nullptr)
                        noteOnNow (slot, vel);
                }
            for (const auto& p : pending)
                if (p.slot >= 0)
                    n = std::min (n, std::max (1, (int) std::ceil ((p.target - gridBeat) * samplesPerBeat)));
        }

        std::array<float*, numOutputs * 2> o {};
        for (int i = 0; i < numPairs * 2 && i < (int) o.size(); ++i)
            o[(size_t) i] = outs[i] != nullptr ? outs[i] + start : nullptr;
        renderChunk (o.data(), std::min (numPairs, numOutputs), n);
        gridBeat += n / samplesPerBeat;
        start += n;
    }
}

void SamplerEngine::renderChunk (float* const* outs, int numPairs, int numSamples) noexcept
{
    std::array<float, numSlots> peak {};
    const double tempo = hostTempo > 0.0 ? hostTempo : (snapshot != nullptr ? snapshot->songTempo : 120.0);

    // Recording: follows the UI's start / stop at chunk boundaries.
    {
        const int wanted = captureWanted.load();
        const bool full = captureLength.load() >= (int64_t) capture[0].size();
        if (captureRunning.load() && (wanted == captureOff || full))
        {
            captureRunning.store (false);
            captureWanted.store (captureOff);
            captureDone.store (true);
        }
        else if (! captureRunning.load() && wanted != captureOff && ! capture[0].empty())
            captureRunning.store (true);
        captureSource = captureRunning.load() ? wanted : captureOff;
    }

    // Pads with FX or sends play into their own bus (a pad being recorded too).
    if (snapshot != nullptr && ! padBus.empty())
    {
        for (int p = 0; p < numPads; ++p)
        {
            const auto& fx = snapshot->fx[(size_t) p];
            routed[(size_t) p] = snapshot->fxChain[(size_t) p] != nullptr || fx.send[0] > 0.0f || fx.send[1] > 0.0f
                                 || captureSource == p;
            if (routed[(size_t) p])
                std::fill_n (padBus.data() + (size_t) p * 2 * chunkFrames, 2 * chunkFrames, 0.0f);
        }
        std::fill (sendBus.begin(), sendBus.end(), 0.0f);
    }
    else
        routed.fill (false);
    int active = 0;
    bendSmoothed += 0.5f * (bend - bendSmoothed);
    if (std::abs (bend - bendSmoothed) < 1.0e-4f)
        bendSmoothed = bend;

    for (int vi = 0; vi < maxVoices; ++vi)
    {
        auto& v = voices[(size_t) vi];
        if (v.stage == Stage::Off || snapshot == nullptr)
            continue;
        ++active;

        const auto& pad = snapshot->pads[(size_t) v.slot];
        const auto* s = v.sample;
        auto& st = streams[(size_t) vi];
        int64_t filled = (int64_t) (st.state.load() & filledMask);
        const bool stereo = s->numChannels > 1;

        int o = v.keyNote >= 0 ? snapshot->keys.output : pad.output;
        if (o < 0 || o >= numPairs || outs[2 * o] == nullptr)
            o = 0;
        float* outL = outs[2 * o];
        float* outR = outs[2 * o + 1] != nullptr ? outs[2 * o + 1] : outs[2 * o];
        if (v.slot < numPads && routed[(size_t) v.slot] && (v.keyNote < 0 || snapshot->keys.output == pad.output))
        {
            outL = padBus.data() + (size_t) v.slot * 2 * chunkFrames;
            outR = outL + chunkFrames;
        }

        // Modulation, once per chunk.
        float mods[numModTargets];
        modValues (v, pad, tempo, mods);
        for (int l = 0; l < 2; ++l)
        {
            v.lfoPhase[l] += lfoRate (pad.lfo[(size_t) l], tempo) * numSamples / sampleRate;
            if (v.lfoPhase[l] >= 1.0)
            {
                v.lfoPhase[l] -= std::floor (v.lfoPhase[l]);
                v.lfoHold[l] = nextRandom();
            }
        }
        v.time += numSamples / sampleRate;
        const double modSemis = mods[(int) ModTarget::Pitch] * modPitchRange;
        v.resonanceMod = mods[(int) ModTarget::Resonance];

        // Per-block targets.
        const float base = std::pow (10.0f, (clampf (pad.gainDb, -60.0f, 12.0f) + volumeModDb (mods[(int) ModTarget::Volume])) * 0.05f)
                           * velocityGain (v.velocity, pad.velToVol);
        const float pan = clampf (pad.pan + mods[(int) ModTarget::Pan], -1.0f, 1.0f);
        const float angle = (pan + 1.0f) * 0.25f * 3.14159265f;
        const float targetL = base * std::cos (angle) * 1.41421356f;
        const float targetR = base * std::sin (angle) * 1.41421356f;
        if (! v.gainSet)
        {
            v.gainL = targetL;
            v.gainR = targetR;
            v.gainSet = true;
        }
        const double speed = v.play.tapeBpm > 0.0f && tempo > 0.0 ? std::clamp (tempo / v.play.tapeBpm, 0.25, 4.0) : 1.0;
        const double ratio = s->sampleRate / sampleRate * speed;
        const double padSemis = (v.play.baked ? pad.fine * 0.01 : pad.tune + pad.fine * 0.01 + v.play.extraSemis) + modSemis;
        const float bendSemis = v.keyNote >= 0 ? bendSmoothed * (float) snapshot->keys.bendRange : 0.0f;
        // Kong Audio QIN RV-inspired Folk Expression on Keys: delayed vibrato (blooms after 140 ms)
        // driven by Mod Wheel / Aftertouch, plus gentle soft-bow attack at very low velocity.
        float folkVibSemis = 0.0f;
        float folkExprGain = 1.0f;
        if (v.keyNote >= 0)
        {
            const float expr = std::max (modWheel, aftertouch);
            if (expr > 0.01f)
            {
                const double vibEnv = std::clamp ((v.time - 0.14) / 0.22, 0.0, 1.0);
                folkVibSemis = (float) (std::sin (6.283185307179586 * 5.2 * v.time) * 0.42 * vibEnv * (double) expr);
                folkExprGain = 1.0f + 0.16f * expr;
            }
        }
        auto pitchInc = [&] { return std::pow (2.0, (padSemis + (v.keyNote >= 0 ? v.semis + bendSemis + folkVibSemis : 0.0f)) / 12.0) * ratio; };
        v.inc = pitchInc();

        const float softVelAttackMs = (v.keyNote >= 0 && v.velocity < 0.35f) ? (0.35f - v.velocity) * 45.0f : 0.0f;
        const float sliceFadeMs = (v.startFrame > 0 && pad.attackMs < 1.5f) ? 1.5f : 0.0f;
        const float attackStep = (float) (1.0 / std::max (1.0, (std::max (pad.attackMs, sliceFadeMs) + softVelAttackMs) * 0.001 * sampleRate));
        const float decayCoef = coefFor (sampleRate, std::max (5.0f, pad.decayMs));
        const float releaseCoef = coefFor (sampleRate, std::max (5.0f, pad.releaseMs));
        const float sustain = clampf (pad.sustain, 0.0f, 1.0f);

        // State-variable multi-mode filter (TPT Cytomic SVF: 0=LP12, 1=LP24, 2=HP12, 3=BP12).
        const int fMode = std::clamp (pad.filterMode, 0, 3);
        const float targetCut = clampf (pad.cutoffHz * folkExprGain * std::exp2 (mods[(int) ModTarget::Cutoff] * modCutoffRange), 40.0f, 20000.0f);
        v.cutoff += 0.5f * (targetCut - v.cutoff);
        const bool filterOn = (fMode >= 2) ? (v.cutoff > 45.0f) : (v.cutoff < 19500.0f);
        const float g = ttmix::dsp::fastTanf ((float) (3.14159265358979323846 * std::min ((double) v.cutoff, sampleRate * 0.45) / sampleRate));
        const float k = 2.0f - 1.9f * clampf (pad.resonance + v.resonanceMod, 0.0f, 1.0f);
        const float a1 = 1.0f / (1.0f + g * (g + k)), a2 = g * a1, a3 = g * a2;

        // Lap o: the loop's length at this block's tempo (0 = plays once).
        const double loopPeriod = v.slot < numPads ? loopPeriodFrames (pad.loopBars, tempo, beatsPerBar, sampleRate) : 0.0;
        const bool looping = loopPeriod >= 1.0;
        auto endFade = [&] (double p) {
            const double remaining = ((double) v.endFrame - p) / std::max (1.0e-9, v.inc);
            return remaining <= 0.0 ? 0.0f : (remaining < endFadeFrames ? (float) (remaining / endFadeFrames) : 1.0f);
        };
        const float phaseSign = pad.phaseInvert ? -1.0f : 1.0f;
        const bool useSinc = v.inc > 1.05;
        const int sincBand = useSinc ? sincBandForInc (v.inc) : 0;
        const float* memL = (v.sample != nullptr && ! v.sample->preload[0].empty()) ? v.sample->preload[0].data() : nullptr;
        const float* memR = (v.sample != nullptr && stereo && ! v.sample->preload[1].empty()) ? v.sample->preload[1].data() : nullptr;
        const int64_t memN = (v.sample != nullptr) ? v.sample->preloadLength : 0;
        auto readAt = [&] (double p, float& l, float& r) {
            const auto ip = (int64_t) p;
            const double frac = p - (double) ip;
            if (useSinc)
            {
                if (memL != nullptr && ip >= 15 && ip + 16 < memN)
                {
                    l = sinc16Contiguous (memL, ip, frac, sincBand);
                    r = memR != nullptr ? sinc16Contiguous (memR, ip, frac, sincBand) : l;
                }
                else
                {
                    l = sinc16 ([&] (int64_t k) noexcept { return frameAt (v, vi, k, 0, filled); }, ip, frac, v.inc);
                    r = stereo ? sinc16 ([&] (int64_t k) noexcept { return frameAt (v, vi, k, 1, filled); }, ip, frac, v.inc) : l;
                }
            }
            else
            {
                const auto t = (float) frac;
                l = hermite (frameAt (v, vi, ip - 1, 0, filled), frameAt (v, vi, ip, 0, filled),
                             frameAt (v, vi, ip + 1, 0, filled), frameAt (v, vi, ip + 2, 0, filled), t);
                r = stereo ? hermite (frameAt (v, vi, ip - 1, 1, filled), frameAt (v, vi, ip, 1, filled),
                                      frameAt (v, vi, ip + 1, 1, filled), frameAt (v, vi, ip + 2, 1, filled), t)
                           : l;
            }
            l *= phaseSign;
            r *= phaseSign;
        };

        float voicePeak = 0.0f;
        for (int i = 0; i < numSamples; ++i)
        {
            // Envelope.
            switch (v.stage)
            {
                case Stage::Attack:
                    v.env += attackStep;
                    if (v.env >= 1.0f) { v.env = 1.0f; v.stage = Stage::Decay; }
                    break;
                case Stage::Decay:
                    v.env = sustain + (v.env - sustain) * decayCoef;
                    if (v.env - sustain < 1.0e-4f) { v.env = sustain; v.stage = Stage::Sustain; }
                    break;
                case Stage::Sustain:
                    v.env = sustain;
                    break;
                case Stage::Release:
                    v.env *= releaseCoef;
                    break;
                case Stage::Kill:
                    v.env -= killStep;
                    break;
                case Stage::Off:
                    break;
            }

            const bool finished = v.env <= silence && (v.stage == Stage::Release || v.stage == Stage::Kill
                                                       || (v.stage == Stage::Sustain && sustain <= silence));
            if (finished || (! looping && v.pos >= (double) v.endFrame))
            {
                const int pendingSlot = v.pendingSlot, pendingKey = v.pendingKey;
                const float pendingVelocity = v.pendingVelocity, from = v.pendingFrom, to = v.pendingTo;
                stopVoice (v, vi);
                if (pendingSlot >= 0)
                    startVoice (vi, pendingSlot, pendingVelocity, pendingKey, from, to); // sounds from the next block
                break;
            }

            // Lap o: the loop starts again from the start point, the old read head fading out.
            if (looping && v.loopClock >= loopPeriod)
            {
                v.loopClock -= loopPeriod;
                v.xfPos = v.pos;
                v.xfLength = v.xfLeft = std::max (1, (int) std::min (loopFadeSeconds * sampleRate, loopPeriod * 0.25));
                v.pos = (double) v.startFrame;
            }
            v.loopClock += 1.0;

            // Read with 4-point interpolation (past the end point a loop is silent until it starts again).
            const auto ip = (int64_t) v.pos;
            float l = 0.0f, r = 0.0f;
            float fade = endFade (v.pos);
            if (fade > 0.0f)
                readAt (v.pos, l, r);
            if (fade > 0.0f && ip >= s->preloadLength && ip + 2 >= filled && ip + 2 < s->length && ip >= v.streamFrom)
                underrunCount.fetch_add (1, std::memory_order_relaxed);
            if (v.xfLeft > 0)
            {
                // Equal-power crossfade: new head in, old head out.
                const float x = 1.0f - (float) v.xfLeft / (float) v.xfLength;
                const float gin = std::sin (x * 1.5707963f), gout = std::cos (x * 1.5707963f);
                float ol = 0.0f, orr = 0.0f;
                const float oldFade = endFade (v.xfPos);
                if (oldFade > 0.0f)
                    readAt (v.xfPos, ol, orr);
                l = l * fade * gin + ol * oldFade * gout;
                r = r * fade * gin + orr * oldFade * gout;
                fade = 1.0f;
                v.xfPos += v.inc;
                if (--v.xfLeft == 0)
                {
                    // The streamed part now follows the new read head.
                    seekStream (v, vi);
                    filled = (int64_t) (st.state.load() & filledMask);
                }
            }

            if (filterOn)
            {
                float* in[2] = { &l, &r };
                for (int c = 0; c < 2; ++c)
                {
                    const float x0 = *in[c];
                    const float v3 = x0 - v.ic2[c];
                    const float v1 = a1 * v.ic1[c] + a2 * v3;
                    const float v2 = v.ic2[c] + a2 * v.ic1[c] + a3 * v3;
                    v.ic1[c] = 2.0f * v1 - v.ic1[c];
                    v.ic2[c] = 2.0f * v2 - v.ic2[c];

                    if (fMode == 0)
                    {
                        *in[c] = v2; // LP12
                    }
                    else if (fMode == 1)
                    {
                        // LP24: 2nd cascaded TPT SVF stage (zero latency, steeper 24 dB/oct rolloff)
                        const float v3b = v2 - v.ic2b[c];
                        const float v1b = a1 * v.ic1b[c] + a2 * v3b;
                        const float v2b = v.ic2b[c] + a2 * v.ic1b[c] + a3 * v3b;
                        v.ic1b[c] = 2.0f * v1b - v.ic1b[c];
                        v.ic2b[c] = 2.0f * v2b - v.ic2b[c];
                        *in[c] = v2b;
                    }
                    else if (fMode == 2)
                    {
                        *in[c] = x0 - k * v1 - v2; // HP12 (cleans up muddy chops & percussion)
                    }
                    else
                    {
                        *in[c] = v1; // BP12
                    }
                }
            }

            v.gainL += gainCoef * (targetL - v.gainL);
            v.gainR += gainCoef * (targetR - v.gainR);
            const float e = std::max (0.0f, v.env) * fade;
            outL[i] += l * v.gainL * e;
            outR[i] += r * v.gainR * e;
            voicePeak = std::max (voicePeak, e * base);

            v.pos += v.inc;

            // Glide (keys): constant-time move to the target pitch.
            if (v.glideStep > 0.0f)
            {
                if (std::abs (v.targetSemis - v.semis) <= v.glideStep)
                {
                    v.semis = v.targetSemis;
                    v.glideStep = 0.0f;
                }
                else
                    v.semis += v.targetSemis > v.semis ? v.glideStep : -v.glideStep;
                v.inc = pitchInc();
            }
        }

        if (v.stage != Stage::Off)
        {
            st.readPos.store ((int64_t) v.pos - 4);
            peak[(size_t) v.slot] = std::max (peak[(size_t) v.slot], voicePeak);
        }
    }

    // Pad buses: FX, then to the pad's output and the sends.
    if (snapshot != nullptr && ! padBus.empty())
    {
        dsp::ProcessContext ctx;
        ctx.bpm = tempo;
        for (int p = 0; p < numPads; ++p)
        {
            if (! routed[(size_t) p])
                continue;
            float* bus[2] = { padBus.data() + (size_t) p * 2 * chunkFrames, padBus.data() + (size_t) p * 2 * chunkFrames + chunkFrames };
            const auto& fx = snapshot->fx[(size_t) p];
            if (auto* chain = snapshot->fxChain[(size_t) p])
                chain->process (fx.slots, ctx, bus, numSamples);
            int o = snapshot->pads[(size_t) p].output;
            if (o < 0 || o >= numPairs || outs[2 * o] == nullptr)
                o = 0;
            float* outL = outs[2 * o];
            float* outR = outs[2 * o + 1] != nullptr ? outs[2 * o + 1] : outs[2 * o];
            if (captureSource == p)
            {
                const int64_t at = captureLength.load();
                const int n = (int) std::min<int64_t> (numSamples, (int64_t) capture[0].size() - at);
                if (n > 0)
                {
                    std::copy_n (bus[0], n, capture[0].data() + at);
                    std::copy_n (bus[1], n, capture[1].data() + at);
                    captureLength.store (at + n);
                }
            }
            float busPeak = 0.0f;
            for (int i = 0; i < numSamples; ++i)
            {
                outL[i] += bus[0][i];
                outR[i] += bus[1][i];
                busPeak = std::max (busPeak, std::max (std::abs (bus[0][i]), std::abs (bus[1][i])));
            }
            peak[(size_t) p] = std::max (peak[(size_t) p], busPeak); // FX tails light the pad too
            for (int k = 0; k < numSends; ++k)
            {
                const float g = clampf (fx.send[(size_t) k], 0.0f, 1.0f);
                if (g <= 0.0f)
                    continue;
                float* sl = sendBus.data() + (size_t) k * 2 * chunkFrames;
                for (int i = 0; i < numSamples; ++i)
                {
                    sl[i] += g * bus[0][i];
                    sl[chunkFrames + i] += g * bus[1][i];
                }
            }
        }

        // Send returns on the main output.
        for (int k = 0; k < numSends; ++k)
        {
            auto* chain = snapshot->sendChain[(size_t) k];
            if (chain == nullptr || outs[0] == nullptr)
                continue;
            float* sb[2] = { sendBus.data() + (size_t) k * 2 * chunkFrames, sendBus.data() + (size_t) k * 2 * chunkFrames + chunkFrames };
            chain->process (snapshot->sendFx[(size_t) k], ctx, sb, numSamples);
            float* outR = outs[1] != nullptr ? outs[1] : outs[0];
            for (int i = 0; i < numSamples; ++i)
            {
                outs[0][i] += sb[0][i];
                outR[i] += sb[1][i];
            }
        }
    }
    // Whole kit: every output summed (the main mix and the extra outputs).
    if (captureSource == -1)
    {
        const int64_t at = captureLength.load();
        const int n = (int) std::min<int64_t> (numSamples, (int64_t) capture[0].size() - at);
        if (n > 0)
        {
            std::fill_n (capture[0].data() + at, n, 0.0f);
            std::fill_n (capture[1].data() + at, n, 0.0f);
            for (int o = 0; o < numPairs; ++o)
            {
                const float* l = outs[2 * o];
                const float* r = outs[2 * o + 1] != nullptr ? outs[2 * o + 1] : l;
                if (l == nullptr)
                    continue;
                for (int i = 0; i < n; ++i)
                {
                    capture[0][(size_t) (at + i)] += l[i];
                    capture[1][(size_t) (at + i)] += r[i];
                }
            }
            captureLength.store (at + n);
        }
    }
    clockSeconds += numSamples / sampleRate;

    for (int i = 0; i < numSlots; ++i)
        levels[(size_t) i].store (peak[(size_t) i], std::memory_order_relaxed);
    voicesActive.store (active, std::memory_order_relaxed);
}

bool SamplerEngine::serviceStreams() noexcept
{
    bool didWork = false;
    for (auto& st : streams)
    {
        auto* sample = st.sample.load();
        if (sample == nullptr)
            continue;
        diskBusy.store (sample);
        if (st.sample.load() != sample || sample->stream == nullptr)
        {
            diskBusy.store (nullptr);
            continue;
        }

        const uint64_t state = st.state.load();
        const auto filled = (int64_t) (state & filledMask);
        const int64_t limit = std::min (sample->length, st.readPos.load() + ringFrames - 64);
        if (filled < limit)
        {
            const int n = (int) std::min<int64_t> (diskChunk, limit - filled);
            float* dest[2] = { diskScratch[0].data(), diskScratch[1].data() };
            const int ch = std::min (2, sample->numChannels);
            if (sample->stream->read (filled, dest, ch, n))
            {
                for (int c = 0; c < ch; ++c)
                    for (int i = 0; i < n; ++i)
                        st.ring[c][(size_t) ((filled + i) & (ringFrames - 1))] = diskScratch[(size_t) c][(size_t) i];
                // Publish only if the voice still wants this sample from this point.
                uint64_t expected = state;
                st.state.compare_exchange_strong (expected, state + (uint64_t) n);
                didWork = true;
            }
        }
        diskBusy.store (nullptr);
    }
    return didWork;
}
} // namespace ttmix::sampler
