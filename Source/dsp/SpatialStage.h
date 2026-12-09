#pragma once

// Real-time 3D Spatial Mixing engine ("KHONG GIAN 3D"):
//   - Binaural Headphone mode: ITD (0..0.62 ms) + ILD + Head-Shadow LPF + Pinna Elevation EQ
//   - Speaker Stereo mode: mono-safe ILD + Distance Air Absorption + Early Reflections (zero ITD)
//   - Sub-bass (< 120 Hz) kept mono-centered so Kick/808 never loses punch
//   - Zero audio-thread allocations, anti-denormal protected, 20 ms parameter smoothing.

#include "DspUtil.h"

#include <array>

namespace ttmix::dsp
{
class SpatialStage
{
public:
    struct Settings
    {
        bool on = false;
        float x = 0.0f;         // -1 (left) .. +1 (right)
        float y = 0.22f;        // 0.06 (near) .. 1.0 (far)
        float z = 0.0f;         // -45 .. +90 degrees elevation
        int room = 1;           // 0 = Dry, 1 = Studio, 2 = Stage, 3 = Hall
        float roomAmt = 45.0f;  // 0..100 %
        int mode = 0;           // 0 = Headphone 3D (Binaural), 1 = Speaker (Stereo-safe)
        float mix = 100.0f;     // 0..100 %
        float orbit = 0.0f;     // 0..100 % Auto-Orbit 3D LFO speed/radius (0 = off)
    };

    void prepare (double sampleRate);
    void reset() noexcept;
    void process (const Settings& s, float* const* ch, int numChannels, int numSamples) noexcept;

private:
    static constexpr int numTaps = 6;

    double sr = 48000.0;
    DelayLine itdL, itdR;
    DelayLine erLine;
    Biquad shadowL, shadowR;
    Biquad airL, airR;
    Biquad pinnaL, pinnaR;
    Biquad conchaL, conchaR;
    Biquad erDamp;
    float bassLp = 0.0f, bassCoef = 0.015f;

    Smooth xS, yS, zS, roomS, mixS;
    double orbitPhase = 0.0;
    float lastAirHz = -1.0f, lastShadowL = -1.0f, lastShadowR = -1.0f, lastPinnaDb = -99.0f, lastConchaDb = -99.0f;
};
} // namespace ttmix::dsp
