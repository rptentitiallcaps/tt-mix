#include "SamplerEngine.h"
#include "Scales.h"

#include <algorithm>
#include <cmath>

namespace ttmix::sampler
{
namespace
{
    constexpr float silence = 1.0e-5f;
    constexpr int endFadeFrames = 48;     // short fade at the end point, in source frames
    constexpr int diskChunk = 8192;       // frames read per voice per pass

    inline float coefFor (double sampleRate, float ms) noexcept
    {
        // One-pole coefficient: the level falls to ~0.1 % in `ms` (-60 dB).
        const double n = std::max (1.0, (double) ms * 0.001 * sampleRate);
        return (float) std::exp (std::log (0.001) / n);
    }

    inline float clampf (float v, float lo, float hi) noexcept { return std::min (hi, std::max (lo, v)); }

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
    reset();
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

void SamplerEngine::noteOn (int slot, float velocity) noexcept
{
    if (snapshot == nullptr || slot < 0 || slot >= numSlots || snapshot->samples[(size_t) slot] == nullptr)
        return;

    const auto& pad = snapshot->pads[(size_t) slot];

    // Choke groups and mono pads cut what is playing (3 ms fade, no click).
    for (auto& v : voices)
    {
        if (v.stage == Stage::Off || v.stage == Stage::Kill)
            continue;
        const bool samePad = v.slot == slot;
        const bool choked = pad.choke > 0 && ! samePad && v.slot >= 0
                            && snapshot->pads[(size_t) v.slot].choke == pad.choke;
        if ((samePad && pad.mono) || choked)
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
    auto* sample = snapshot->samples[(size_t) slot];
    const auto& pad = snapshot->pads[(size_t) slot];
    if (sample == nullptr || sample->length < 2)
        return;

    const double s = clampf (pad.start, 0.0f, 1.0f), e = clampf (pad.end, 0.0f, 1.0f);
    const auto len = (double) sample->length;
    v = Voice {};
    v.slot = slot;
    v.sample = sample;
    v.play = snapshot->play[(size_t) slot];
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
    v.semis = fromSemis;
    glideTo (v, toSemis);

    sample->voiceRefs.fetch_add (1);

    // Streamed part: tell the disk thread where to start (a little before the start point
    // for the interpolator) and bump the generation so stale reads are discarded.
    auto& st = streams[(size_t) index];
    v.streamFrom = std::max (sample->preloadLength, v.startFrame - 2);
    if (! sample->fullyLoaded() && sample->stream != nullptr && v.endFrame > sample->preloadLength)
    {
        const uint64_t gen = ((st.state.load() >> stateShift) + 1) & 0xffffff;
        st.readPos.store (v.startFrame);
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
    if (snapshot->pads[(size_t) slot].oneShot)
        return;
    for (auto& v : voices)
        if (v.slot == slot && v.keyNote < 0 && v.stage != Stage::Off && v.stage != Stage::Kill && ! v.released)
        {
            v.released = true;
            v.stage = Stage::Release;
        }
}

void SamplerEngine::allNotesOff() noexcept
{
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
    const int slot = k.sourcePad;
    if (slot < 0 || slot >= numPads || snapshot->samples[(size_t) slot] == nullptr)
        return;

    const int played = quantizeToScale (note, k.scale, k.scaleKey);
    keyMap[(size_t) note] = (int8_t) played;
    const float semis = (float) (played - k.rootNote);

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
        glideTo (v, semis);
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
        glideTo (v, (float) (v.keyNote - k.rootNote));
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
    std::array<float, numSlots> peak {};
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
        const int64_t filled = (int64_t) (st.state.load() & filledMask);
        const bool stereo = s->numChannels > 1;

        int o = pad.output;
        if (o < 0 || o >= numPairs || outs[2 * o] == nullptr)
            o = 0;
        float* outL = outs[2 * o];
        float* outR = outs[2 * o + 1] != nullptr ? outs[2 * o + 1] : outs[2 * o];

        // Per-block targets.
        const float base = std::pow (10.0f, clampf (pad.gainDb, -60.0f, 12.0f) * 0.05f) * velocityGain (v.velocity, pad.velToVol);
        const float pan = clampf (pad.pan, -1.0f, 1.0f);
        const float angle = (pan + 1.0f) * 0.25f * 3.14159265f;
        const float targetL = base * std::cos (angle) * 1.41421356f;
        const float targetR = base * std::sin (angle) * 1.41421356f;
        if (! v.gainSet)
        {
            v.gainL = targetL;
            v.gainR = targetR;
            v.gainSet = true;
        }
        const double tempo = hostTempo > 0.0 ? hostTempo : snapshot->songTempo;
        const double speed = v.play.tapeBpm > 0.0f && tempo > 0.0 ? std::clamp (tempo / v.play.tapeBpm, 0.25, 4.0) : 1.0;
        const double ratio = s->sampleRate / sampleRate * speed;
        const double padSemis = v.play.baked ? pad.fine * 0.01 : pad.tune + pad.fine * 0.01 + v.play.extraSemis;
        const float bendSemis = v.keyNote >= 0 ? bendSmoothed * (float) snapshot->keys.bendRange : 0.0f;
        auto pitchInc = [&] { return std::pow (2.0, (padSemis + (v.keyNote >= 0 ? v.semis + bendSemis : 0.0f)) / 12.0) * ratio; };
        v.inc = pitchInc();

        const float attackStep = (float) (1.0 / std::max (1.0, pad.attackMs * 0.001 * sampleRate));
        const float decayCoef = coefFor (sampleRate, std::max (5.0f, pad.decayMs));
        const float releaseCoef = coefFor (sampleRate, std::max (5.0f, pad.releaseMs));
        const float sustain = clampf (pad.sustain, 0.0f, 1.0f);

        // State-variable low-pass (TPT), smoothed cutoff per block.
        const float targetCut = clampf (pad.cutoffHz, 40.0f, 20000.0f);
        v.cutoff += 0.5f * (targetCut - v.cutoff);
        const bool filterOn = v.cutoff < 19500.0f;
        const float g = (float) std::tan (3.14159265 * std::min ((double) v.cutoff, sampleRate * 0.45) / sampleRate);
        const float k = 2.0f - 1.9f * clampf (pad.resonance, 0.0f, 1.0f);
        const float a1 = 1.0f / (1.0f + g * (g + k)), a2 = g * a1, a3 = g * a2;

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
            if (finished || v.pos >= (double) v.endFrame)
            {
                const int pendingSlot = v.pendingSlot, pendingKey = v.pendingKey;
                const float pendingVelocity = v.pendingVelocity, from = v.pendingFrom, to = v.pendingTo;
                stopVoice (v, vi);
                if (pendingSlot >= 0)
                    startVoice (vi, pendingSlot, pendingVelocity, pendingKey, from, to); // sounds from the next block
                break;
            }

            // Read with 4-point interpolation.
            const auto ip = (int64_t) v.pos;
            const auto t = (float) (v.pos - (double) ip);
            float l = hermite (frameAt (v, vi, ip - 1, 0, filled), frameAt (v, vi, ip, 0, filled),
                               frameAt (v, vi, ip + 1, 0, filled), frameAt (v, vi, ip + 2, 0, filled), t);
            float r = stereo ? hermite (frameAt (v, vi, ip - 1, 1, filled), frameAt (v, vi, ip, 1, filled),
                                        frameAt (v, vi, ip + 1, 1, filled), frameAt (v, vi, ip + 2, 1, filled), t)
                             : l;
            if (ip >= s->preloadLength && ip + 2 >= filled && ip + 2 < s->length && ip >= v.streamFrom)
                underrunCount.fetch_add (1, std::memory_order_relaxed);

            if (filterOn)
            {
                float* in[2] = { &l, &r };
                for (int c = 0; c < 2; ++c)
                {
                    const float v3 = *in[c] - v.ic2[c];
                    const float v1 = a1 * v.ic1[c] + a2 * v3;
                    const float v2 = v.ic2[c] + a2 * v.ic1[c] + a3 * v3;
                    v.ic1[c] = 2.0f * v1 - v.ic1[c];
                    v.ic2[c] = 2.0f * v2 - v.ic2[c];
                    *in[c] = v2;
                }
            }

            // Fade at the end point so a cut sample never clicks.
            const double remaining = ((double) v.endFrame - v.pos) / std::max (1.0e-9, v.inc);
            const float fade = remaining < endFadeFrames ? (float) (remaining / endFadeFrames) : 1.0f;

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
