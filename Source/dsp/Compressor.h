#pragma once

#include <array>
#include <atomic>

namespace ttmix::dsp
{
// Multi-topology dynamics compressor:
//   - VCA (Classic): clean feed-forward stereo-linked peak detector, soft knee, parallel mix.
//   - FET (1176-style): fast 0.4..4.0 ms attack, crisp <= 2 dB knee, punchy transient grab.
//   - Opto (LA-2A-style): RMS-weighted optical detector, wide smooth knee, two-stage photocell release.
//   - Vari-Mu (Fairchild 670-style): progressive level-dependent ratio, velvety knee, gentle tube warmth.
class Compressor
{
public:
    enum class Circuit : int
    {
        VCA = 0,    // Classic (legacy comp_mode = 0)
        FET = 1,    // 1176-style (legacy comp_mode = 1)
        Opto = 2,   // LA-2A optical photocell
        VariMu = 3, // Fairchild 670 variable-mu tube
    };

    struct Params
    {
        float thresholdDb = -18.0f;
        float ratio = 3.0f;
        float attackMs = 10.0f;
        float releaseMs = 100.0f;
        float kneeDb = 6.0f;
        float makeupDb = 0.0f;
        float mix = 1.0f; // 0..1
        bool fetMode = false; // legacy flag; forces Circuit::FET when true
        Circuit circuit = Circuit::VCA;
        bool autoRatio = false;   // R-Axx dynamic ratio escalation with overshoot
        bool autoMakeup = false;  // analytical makeup compensation
        bool rvoxMode = false;    // R-Vox 1-slider mode (soft-knee gate + comp + auto-makeup + ceiling)
        float rvoxGateDb = -60.0f;
    };

    // Static gain reduction in dB (positive number) for an input level in dBFS.
    static float gainReductionDb (float levelDb, const Params& p) noexcept;

    void prepare (double sampleRate) noexcept;
    void reset() noexcept;
    void setParams (const Params& p) noexcept;
    void process (float* const* channels, int numChannels, int numSamples) noexcept;

    // Largest gain reduction since the last call (dB, positive). Safe from any thread.
    float popGainReductionDb() noexcept { return grMeter.exchange (0.0f); }
    // 3-color status indicator (R-Axx style): 0 = idle, 1 = optimal (yellow), 2 = over-compressed (red).
    int getStatusLevel() const noexcept { return statusLevel.load (std::memory_order_relaxed); }

private:
    Circuit effectiveCircuit (const Params& p) const noexcept
    {
        return p.fetMode ? Circuit::FET : p.circuit;
    }

    double sampleRate = 44100.0;
    Params params;
    float attackCoef = 0.0f, releaseCoef = 0.0f;
    float optoSlowRelCoef = 0.0f;
    float rmsCoef = 0.0f;
    float envDb = 0.0f;
    float optoMemoryDb = 0.0f;
    float rmsSq = 0.0f;
    float makeupGain = 1.0f, makeupTarget = 1.0f;
    float mixCur = 1.0f, mixTarget = 1.0f;
    float smoothStep = 0.001f;
    std::array<float, 2> dcX1 { 0.0f, 0.0f }, dcY1 { 0.0f, 0.0f };
    float dcR = 0.995f;
    float gateEnv = 1.0f, gateAttCoef = 0.01f, gateRelCoef = 0.001f;
    std::atomic<float> grMeter { 0.0f };
    std::atomic<int> statusLevel { 0 };
};
} // namespace ttmix::dsp
