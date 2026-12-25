#pragma once

#include "Biquad.h"
#include <array>
#include <atomic>
#include <complex>
#include <vector>

namespace ttmix::dsp
{
// 8-band equaliser: HP, low shelf, 4 peaks, high shelf, LP.
// - Minimum-phase mode (default): 0 latency, 6-band Dynamic EQ + Mid/Side + External Sidechain.
// - Linear-phase mode: 2048-tap uniform partitioned FFT convolution (zero phase distortion,
//   1024-sample constant group delay, accurate down to 30 Hz, 0 heap alloc in process()).
class EqModule
{
public:
    static constexpr int numBands = 8;
    static constexpr int numDynBands = 6; // bands 1..6 (LS, 1, 2, 3, 4, HS)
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

    // Legacy 4-argument overload (100% backward compatible with existing callers & tests).
    void setExtra (int hpfSlopeIndex, float dynBand3Db, float dynBand5Db, bool useLinearPhase = false) noexcept
    {
        std::array<float, numDynBands> dyn {};
        dyn[1] = dynBand3Db; // band 2 (250 Hz)
        dyn[3] = dynBand5Db; // band 4 (3 kHz)
        setExtraFull (hpfSlopeIndex, dyn, 0, false, useLinearPhase);
    }

    // Full J1+v6 overload: HPF slope, 6-band dynamic amounts, M/S routing, external sidechain,
    // 4096-tap linear-phase FFT mode, and Pitch-Based Auto-HPF (tracks lowest vocal f0).
    void setExtraFull (int hpfSlopeIndex, const std::array<float, numDynBands>& dynDb,
                       int msRouting, bool useExtSidechain, bool useLinearPhase,
                       bool useAutoHpf = false) noexcept
    {
        hpfSlope = std::clamp (hpfSlopeIndex, 0, 2);
        dynAmount = dynDb;
        msMode = std::clamp (msRouting, 0, 2);
        extSc = useExtSidechain;
        autoHpf = useAutoHpf;
        if (linearPhase != useLinearPhase)
        {
            linearPhase = useLinearPhase;
            firDirty = true;
            if (linearPhase)
                resetLinearState();
        }
    }

    float getAutoHpfHz() const noexcept { return autoHpfHz.load (std::memory_order_relaxed); }

    int getLatencySamples() const noexcept { return linearPhase ? (lpHalf + lpBlock) : 0; }

    void process (float* const* channels, int numChannels, int numSamples,
                  const float* const* sidechain = nullptr, int sidechainChannels = 0) noexcept;

private:
    static constexpr int chunk = 32;
    // Uniform partitioned FFT overlap-save: 8 partitions x 512 = 4096-tap linear-phase FIR.
    static constexpr int lpBlock = 512;
    static constexpr int lpFftN = 1024;
    static constexpr int lpParts = 8;
    static constexpr int lpTaps = lpBlock * lpParts; // 4096 taps (~85 ms @ 48 kHz)
    static constexpr int lpHalf = lpTaps / 2;        // 2048-sample symmetric center
    static constexpr int lpDesignFft = 8192;         // 5.86 Hz frequency sampling @ 48 kHz

    bool advanceSmoothing() noexcept;
    void updateCoeffs() noexcept;
    void rebuildLinearFir() noexcept;
    void resetLinearState() noexcept;
    void processLinearBlock (int numChannels) noexcept;
    static void fftInPlace (std::complex<double>* data, int n, bool inverse) noexcept;

    double sampleRate = 44100.0;
    double smoothCoef = 0.0;
    Settings target {}, current {};
    bool needsSnap = true;
    std::array<BiquadCoeffs, numBands> coeffs {};
    std::array<std::array<BiquadState, maxChannels>, numBands> states {};
    int hpfSlope = 0; // 0 = 12 dB/oct, 1 = 24 dB/oct, 2 = 48 dB/oct
    std::array<std::array<BiquadState, maxChannels>, 3> hpfExtra {};
    std::array<float, numDynBands> dynAmount {};
    std::array<BiquadState, numDynBands> dynDetState {};
    std::array<float, numDynBands> dynEnv {};
    float dynAtt = 0.01f, dynRel = 0.001f;
    int msMode = 0; // 0 = Stereo, 1 = Mid only, 2 = Side only
    bool extSc = false;

    bool linearPhase = false;
    bool firDirty = true;
    bool firIsFlat = true;

    // Pre-allocated partitioned convolution state (0 heap allocation in process()).
    std::vector<std::complex<double>> designBuf;
    std::vector<float> firTime;
    std::array<std::vector<std::complex<double>>, lpParts> partH;
    std::array<std::array<std::vector<std::complex<double>>, lpParts>, maxChannels> fdl;
    int fdlPos = 0;
    std::vector<std::complex<double>> fftScratch;
    std::array<std::array<float, lpBlock>, maxChannels> inAccum {};
    std::array<std::array<float, lpBlock>, maxChannels> prevInBlock {};
    std::array<std::array<float, lpBlock>, maxChannels> outReady {};
    int accumPos = 0;
    bool lpPrepared = false;

    // Pitch-Based Auto-HPF (tracks fundamental period via zero-crossing on <320 Hz band).
    bool autoHpf = false;
    BiquadCoeffs f0LpC {};
    BiquadState f0LpS {};
    float f0Prev = 0.0f;
    int f0SamplesSinceZc = 0;
    float f0TrackHz = 115.0f;
    float f0MinHz = 115.0f;
    std::atomic<float> autoHpfHz { 86.0f };
};
} // namespace ttmix::dsp
