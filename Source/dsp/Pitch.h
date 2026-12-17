#pragma once

#include "DspUtil.h"

#include <array>
#include <vector>

namespace ttmix::dsp
{
// YIN pitch detector on a 2x decimated mono signal. Feed every sample; a new estimate is
// produced every `hop` input samples.
class PitchDetector
{
public:
    static constexpr float minHz = 70.0f, maxHz = 1000.0f;

    void prepare (double sampleRate, bool lowLatency = false);
    void reset() noexcept;

    // Returns true when a new estimate is ready.
    bool push (float x) noexcept;

    bool isVoiced() const noexcept { return voiced; }
    float getHz() const noexcept { return hz; }
    float getPeriod() const noexcept { return period; } // in input samples
    float getConfidence() const noexcept { return confidence; }
    int getHop() const noexcept { return hop; }
    int getAnalysisCentre() const noexcept { return window; } // center of YIN window in input samples

private:
    void analyse() noexcept;
    void fftRadix2 (float* re, float* im, bool inverse) const noexcept;

    double sampleRate = 44100.0;
    int hop = 256;
    int tauMin = 2, tauMax = 300, window = 300;
    int fftN = 0;
    std::vector<float> ring;
    std::vector<float> frame, diff;
    std::vector<double> prefixSq;
    std::vector<float> fftRe, fftIm, fftOutRe, fftOutIm;
    std::vector<float> twRe, twIm;
    std::vector<int> bitRev;
    int ringPos = 0, mask = 0;
    int counter = 0;
    float decimAcc = 0.0f;
    bool decimPhase = false;
    float lp1 = 0.0f, lp2 = 0.0f;
    float prevIn = 0.0f;
    int zcrCount = 0;
    float lastGoodTau = 0.0f;
    float lastGoodMidi = -1.0f;
    int unvoicedRun = 0;

    bool voiced = false;
    float hz = 0.0f, period = 0.0f, confidence = 0.0f;
    std::array<float, 3> medPeriods {};
    std::array<bool, 3> medVoiced {};
    int medPos = 0;
};

// Pitch-synchronous overlap-add (TD-PSOLA) pitch and formant shifter with several voices
// sharing one analysis. Formants are kept when only the pitch moves; the formant ratio
// resamples each grain to move them. Latency is fixed (about 43 ms).
class PsolaEngine
{
public:
    static constexpr int maxVoices = 8;
    static constexpr int ratioHistory = 64;

    // sourceChannels: 1 (mono analysis + mono grains) or 2 (grains per channel).
    // lowLatency: true for ~13.5 ms live vocal monitoring (<= 15 ms), false for 42.7 ms studio mode.
    void prepare (double sampleRate, int sourceChannels, int numVoices, bool lowLatency = false);
    void reset() noexcept;

    int getLatencySamples() const noexcept { return latency; }
    int getNumVoices() const noexcept { return voicesUsed; }

    // Push one input frame (sourceChannels values). Returns true when the detector produced a
    // new estimate; set voice ratios right after (they apply to audio at the same time).
    bool push (const float* frame) noexcept;

    // Pitch ratio (2 = octave up) and formant ratio for a voice, for the current hop.
    void setVoice (int v, float pitchRatio, float formantRatio, float unvoicedGain = 1.0f) noexcept;

    // Output of voice v, channel c, delayed by the latency.
    float read (int v, int c) const noexcept;
    // Source delayed by the same latency (for dry/wet mixing).
    float readDry (int c) const noexcept;

    const PitchDetector& detector() const noexcept { return det; }

private:
    struct Mark
    {
        long long pos = 0;
        float period = 0.0f;
        bool voiced = false;
    };

    struct Voice
    {
        long long nextSynth = 0;
        double synthFrac = 0.0;
        size_t markIndex = 0;
        std::array<float, ratioHistory> ratio {};
        std::array<float, ratioHistory> formant {};
        std::array<float, ratioHistory> unvoiced {};
        std::array<std::vector<float>, 2> acc;
        std::vector<float> norm;
        std::array<float, 2> out {};
        float voicedMix = 0.0f;
    };

    void placeMarks() noexcept;
    void placeGrain (Voice& v) noexcept;
    float sourceAt (int c, double pos) const noexcept;

    double sampleRate = 44100.0;
    int channels = 1, voicesUsed = 1;
    int size = 1, mask = 0;
    int latency = 0, lookBack = 0;
    long long inPos = 0;

    std::array<std::vector<float>, 2> src;
    std::vector<float> monoRing;
    std::vector<float> lpRing; // < 750 Hz filtered mono purely for jitter-free glottal peak marks
    float markLp1 = 0.0f, markLp2 = 0.0f, markLpCoef = 0.1f;
    std::vector<float> window; // Hann table
    PitchDetector det;
    int hopIndex = 0;
    std::array<float, ratioHistory> periodHist {};
    std::array<bool, ratioHistory> voicedHist {};

    std::vector<Mark> marks; // ring
    size_t markCount = 0;
    long long pendingMark = 0;

    std::array<Voice, maxVoices> voices;
};
} // namespace ttmix::dsp
