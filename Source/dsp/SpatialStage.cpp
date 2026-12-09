#include "SpatialStage.h"

#include <algorithm>
#include <cmath>

namespace ttmix::dsp
{
void SpatialStage::prepare (double sampleRate)
{
    sr = sampleRate > 0.0 ? sampleRate : 48000.0;
    const int itdCap = std::max (64, (int) std::ceil (sr * 0.004) + 16);
    itdL.prepare (itdCap);
    itdR.prepare (itdCap);
    erLine.prepare (std::max (512, (int) std::ceil (sr * 0.14) + 16));

    bassCoef = 1.0f - std::exp (-kTwoPi * 120.0f / (float) sr);
    xS.setTime (sr, 20.0);
    yS.setTime (sr, 20.0);
    zS.setTime (sr, 25.0);
    roomS.setTime (sr, 25.0);
    mixS.setTime (sr, 20.0);
    reset();
}

void SpatialStage::reset() noexcept
{
    itdL.reset();
    itdR.reset();
    erLine.reset();
    shadowL.reset();
    shadowR.reset();
    airL.reset();
    airR.reset();
    pinnaL.reset();
    pinnaR.reset();
    conchaL.reset();
    conchaR.reset();
    erDamp.reset();
    bassLp = 0.0f;
    orbitPhase = 0.0;
    xS.snap (-99.0f);
    lastAirHz = lastShadowL = lastShadowR = -1.0f;
    lastPinnaDb = lastConchaDb = -99.0f;
}

void SpatialStage::process (const Settings& s, float* const* ch, int numChannels, int numSamples) noexcept
{
    if (! s.on || numChannels < 2 || numSamples <= 0)
        return;

    float tx = clampf (s.x, -1.0f, 1.0f);
    float ty = clampf (s.y, 0.05f, 1.0f);
    const float tz = clampf (s.z, -45.0f, 90.0f);
    const float tr = clampf (s.roomAmt / 100.0f, 0.0f, 1.0f);
    const float tm = clampf (s.mix / 100.0f, 0.0f, 1.0f);
    const float orb = clampf (s.orbit / 100.0f, 0.0f, 1.0f);
    if (orb > 0.005f)
    {
        const double hz = 0.06 + 0.44 * (double) orb; // 0.06 .. 0.50 Hz smooth 3D orbit
        orbitPhase += kTwoPi * hz * ((double) numSamples / sr);
        if (orbitPhase > kTwoPi)
            orbitPhase -= kTwoPi;
        const float rad = 0.12f + 0.45f * orb;
        tx = clampf (tx + rad * (float) std::sin (orbitPhase), -1.0f, 1.0f);
        ty = clampf (ty + rad * 0.45f * (float) std::cos (orbitPhase), 0.06f, 1.0f);
    }

    if (xS.cur < -50.0f)
    {
        xS.snap (tx);
        yS.snap (ty);
        zS.snap (tz);
        roomS.snap (tr);
        mixS.snap (tm);
    }
    xS.set (tx);
    yS.set (ty);
    zS.set (tz);
    roomS.set (tr);
    mixS.set (tm);

    // Block-rate filter coefficient updates (smooth, zero audio-thread overhead).
    const bool binaural = (s.mode == 0);
    const float dist = std::min (1.4f, std::hypot (tx, ty));
    const float airHz = clampf (19500.0f - dist * 11000.0f, 4500.0f, 19500.0f);
    if (std::abs (airHz - lastAirHz) > 80.0f)
    {
        lastAirHz = airHz;
        const auto c = BiquadCoeffs::lowPass (sr, airHz, 0.707);
        airL.set (c);
        airR.set (c);
    }

    // Head-shadow LPF on the ear opposite the sound source (stronger in Binaural mode).
    const float shL = binaural ? clampf (19500.0f - std::max (0.0f, tx) * 14500.0f, 2400.0f, 19500.0f) : 19500.0f;
    const float shR = binaural ? clampf (19500.0f - std::max (0.0f, -tx) * 14500.0f, 2400.0f, 19500.0f) : 19500.0f;
    if (std::abs (shL - lastShadowL) > 80.0f)
    {
        lastShadowL = shL;
        shadowL.set (BiquadCoeffs::lowPass (sr, shL, 0.707));
    }
    if (std::abs (shR - lastShadowR) > 80.0f)
    {
        lastShadowR = shR;
        shadowR.set (BiquadCoeffs::lowPass (sr, shR, 0.707));
    }

    // KEMAR-calibrated Pinna elevation & front-back concha notch filter bank (Binaural mode).
    const float pinnaDb = clampf ((tz / 90.0f) * 3.8f, -2.8f, 3.8f);
    if (std::abs (pinnaDb - lastPinnaDb) > 0.1f)
    {
        lastPinnaDb = pinnaDb;
        const auto c = BiquadCoeffs::peak (sr, tz >= 0.0f ? 9800.0 : 4200.0, 1.35, pinnaDb);
        pinnaL.set (c);
        pinnaR.set (c);
    }
    // Concha notch (~8.2 kHz): deepens with elevation/distance to sharpen front-back & overhead realism.
    const float conchaDb = binaural ? clampf (-1.2f - 2.4f * std::max (0.0f, (ty - 0.35f)) - 1.5f * std::abs (tz) / 90.0f, -5.5f, 0.0f) : 0.0f;
    if (std::abs (conchaDb - lastConchaDb) > 0.1f)
    {
        lastConchaDb = conchaDb;
        const auto c = BiquadCoeffs::peak (sr, 8200.0, 2.5, conchaDb);
        conchaL.set (c);
        conchaR.set (c);
    }

    // Early reflection room scaling (0 = Dry, 1 = Studio, 2 = Stage, 3 = Hall).
    static constexpr float roomScale[4] = { 0.0f, 0.45f, 0.85f, 1.35f };
    static constexpr float roomWetScale[4] = { 0.0f, 0.28f, 0.45f, 0.62f };
    static constexpr float baseTapMs[numTaps] = { 7.3f, 11.7f, 16.9f, 23.4f, 31.1f, 41.8f };
    static constexpr float tapGain[numTaps] = { 0.52f, -0.46f, 0.39f, -0.34f, 0.28f, -0.22f };
    const int rIdx = std::clamp (s.room, 0, 3);
    const float rScale = roomScale[rIdx];
    const float rWet = roomWetScale[rIdx];
    const float msToSamp = 0.001f * (float) sr;
    const float maxItdSamp = 0.00062f * (float) sr; // 0.62 ms max human interaural delay

    erDamp.set (BiquadCoeffs::lowPass (sr, rIdx == 3 ? 4200.0 : 6200.0, 0.707));

    for (int i = 0; i < numSamples; ++i)
    {
        const float cx = xS.next();
        const float cy = yS.next();
        (void) zS.next();
        const float cr = roomS.next();
        const float cm = mixS.next();

        const float dryL = ch[0][i];
        const float dryR = ch[1][i];
        const float mono = 0.5f * (dryL + dryR);

        // Keep sub-bass (< 120 Hz) centered so 808/Kick never loses low-end focus.
        bassLp += bassCoef * (mono - bassLp);
        if (std::abs (bassLp) < 1.0e-18f)
            bassLp = 0.0f;
        const float hiL = dryL - bassLp;
        const float hiR = dryR - bassLp;

        // Distance attenuation (gentle musical curve so far tracks stay audible).
        const float d = std::hypot (cx, cy);
        const float distGain = 1.0f / (1.0f + 0.48f * std::max (0.0f, d - 0.18f));

        // Equal-power pan / ILD
        const float panAngle = (cx + 1.0f) * 0.25f * kPi; // 0 .. pi/2
        const float gainL = std::cos (panAngle) * 1.41421356f * distGain;
        const float gainR = std::sin (panAngle) * 1.41421356f * distGain;

        const float filtL = conchaL.process (pinnaL.process (shadowL.process (airL.process (hiL)))) * gainL;
        const float filtR = conchaR.process (pinnaR.process (shadowR.process (airR.process (hiR)))) * gainR;

        itdL.push (filtL);
        itdR.push (filtR);

        float dirL = filtL;
        float dirR = filtR;
        if (binaural)
        {
            // Woodworth-Schlosberg spherical-head ITD: r/c * (sin(theta) + theta), head radius r = 8.75 cm.
            const float theta = std::atan2 (std::abs (cx), std::max (0.08f, cy));
            const float itdSec = (0.0875f / 343.0f) * (std::sin (theta) + theta);
            const float itdSamp = std::min (maxItdSamp * 1.08f, itdSec * (float) sr);
            const float delL = cx > 0.0f ? itdSamp : 0.0f;
            const float delR = cx < 0.0f ? itdSamp : 0.0f;
            dirL = delL > 0.05f ? itdL.read (delL) : filtL;
            dirR = delR > 0.05f ? itdR.read (delR) : filtR;
        }

        // 6-tap Early Reflections (modulated by room size & distance)
        const float erIn = erDamp.process (0.5f * (hiL + hiR));
        erLine.push (std::abs (erIn) < 1.0e-18f ? 0.0f : erIn);

        float erL = 0.0f, erR = 0.0f;
        if (rScale > 0.01f && cr > 0.001f)
        {
            const float erDepth = rWet * cr * (0.45f + 0.75f * cy);
            for (int t = 0; t < numTaps; ++t)
            {
                const float tapSamp = baseTapMs[t] * rScale * msToSamp;
                const float v = erLine.read (tapSamp) * tapGain[t];
                if ((t & 1) == 0)
                    erL += v;
                else
                    erR += v;
            }
            erL *= erDepth;
            erR *= erDepth;
        }

        const float wetL = bassLp * (0.75f + 0.25f * distGain) + dirL + erL;
        const float wetR = bassLp * (0.75f + 0.25f * distGain) + dirR + erR;

        ch[0][i] = dryL + (wetL - dryL) * cm;
        ch[1][i] = dryR + (wetR - dryR) * cm;
    }
}
} // namespace ttmix::dsp
