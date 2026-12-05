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
    void process (float* const* channels, int numChannels, int numSamples) noexcept;

private:
    static constexpr int chunk = 32;

    bool advanceSmoothing() noexcept;
    void updateCoeffs() noexcept;

    double sampleRate = 44100.0;
    double smoothCoef = 0.0;
    Settings target {}, current {};
    bool needsSnap = true;
    std::array<BiquadCoeffs, numBands> coeffs {};
    std::array<std::array<BiquadState, maxChannels>, numBands> states {};
};
} // namespace ttmix::dsp
