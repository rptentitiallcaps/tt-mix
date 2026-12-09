#pragma once

#include "Biquad.h"
#include <array>

namespace ttmix::dsp
{
// 8-band equaliser: HP, low shelf, 4 peaks, high shelf, LP.
// Parameters are smoothed every 32 samples so moving a knob does not click.
class EqModule
{
public:
    static constexpr int numBands = 8;
    static constexpr int maxChannels = 2;

    enum class BandType { HighPass, LowShelf, Peak, HighShelf, LowPass };

    struct BandParams
    {
        bool on = false;
        float freq = 1000.0f;
        float gainDb = 0.0f;
        float q = 0.707f;
    };

    using Settings = std::array<BandParams, numBands>;

    static BandType bandType (int band) noexcept;
    static bool bandHasGain (int band) noexcept;
    static BiquadCoeffs makeCoeffs (int band, const BandParams& p, double sampleRate) noexcept;

    // Combined response in dB of every active band (for the UI curve).
    static double magnitudeDb (const Settings& s, double sampleRate, double freq) noexcept;

    void prepare (double sampleRate) noexcept;
    void reset() noexcept;
    void setTarget (const Settings& s) noexcept { target = s; }
    void setExtra (int hpfSlopeIndex, float dynBand3Db, float dynBand5Db, bool useLinearPhase = false) noexcept
    {
        hpfSlope = std::clamp (hpfSlopeIndex, 0, 2);
        dynAmount[0] = dynBand3Db;
        dynAmount[1] = dynBand5Db;
        if (linearPhase != useLinearPhase)
        {
            linearPhase = useLinearPhase;
            firDirty = true;
        }
    }
    void process (float* const* channels, int numChannels, int numSamples) noexcept;

private:
    static constexpr int chunk = 32;
    static constexpr int firTaps = 63;
    static constexpr int firHalf = firTaps / 2;

    bool advanceSmoothing() noexcept;
    void updateCoeffs() noexcept;
    void rebuildLinearFir() noexcept;

    double sampleRate = 44100.0;
    double smoothCoef = 0.0;
    Settings target {}, current {};
    bool needsSnap = true;
    std::array<BiquadCoeffs, numBands> coeffs {};
    std::array<std::array<BiquadState, maxChannels>, numBands> states {};
    int hpfSlope = 0; // 0 = 12 dB/oct, 1 = 24 dB/oct, 2 = 48 dB/oct
    std::array<std::array<BiquadState, maxChannels>, 3> hpfExtra {};
    std::array<float, 2> dynAmount { 0.0f, 0.0f }; // dynamic dB for bands 2 (250Hz) and 4 (3kHz)
    std::array<BiquadState, 2> dynDetState {};
    std::array<float, 2> dynEnv { 0.0f, 0.0f };
    float dynAtt = 0.01f, dynRel = 0.001f;
    bool linearPhase = false;
    bool firDirty = true;
    std::array<float, firTaps> firKernel {};
    std::array<std::array<float, firTaps>, maxChannels> firRing {};
    int firPos = 0;
};
} // namespace ttmix::dsp
