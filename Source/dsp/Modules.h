#pragma once

#include "DspUtil.h"
#include "ModuleApi.h"

// Module descriptions. Each lives next to its DSP code; ModuleRegistry.cpp lists them.
namespace ttmix::dsp
{
ModuleInfo makeEqInfo();
ModuleInfo makeCompressorInfo();
ModuleInfo makeLimiterInfo();
ModuleInfo makeGateInfo();
ModuleInfo makeDeEsserInfo();
ModuleInfo makeBreathInfo();
ModuleInfo makeSaturationInfo();
ModuleInfo makeDoublerInfo();
ModuleInfo makeDelayInfo();
ModuleInfo makeReverbInfo();
ModuleInfo makeDuckInfo();
ModuleInfo makeThrowInfo();
ModuleInfo makeTelephoneInfo();
ModuleInfo makeTransientInfo();
ModuleInfo makeGlueInfo();
ModuleInfo makeParallelInfo();
ModuleInfo makeRhythmFilterInfo();
ModuleInfo makeAmpInfo();
ModuleInfo makeTuneInfo();
ModuleInfo makeFormantInfo();
ModuleInfo makeHarmonyInfo();
ModuleInfo makeTrackEqInfo();
ModuleInfo makeImagerInfo();
ModuleInfo makeUnmaskInfo();
ModuleInfo makeMultibandInfo();
ModuleInfo makeMsEqInfo();
ModuleInfo makeDitherInfo();
ModuleInfo makeRefMatchInfo();
ModuleInfo makeDeNoiseInfo();
ModuleInfo makeDeReverbInfo();
ModuleInfo makeDePlosiveInfo();
ModuleInfo makeVocoderInfo();
ModuleInfo makeRiderInfo();
ModuleInfo makeOptoInfo();
ModuleInfo makeAirInfo();
ModuleInfo makeClipperInfo();

// Long-term level (dB) of a reference song in the 10 octave bands Reference Match uses.
// Feed it the song in chunks (any length), then read result().
class ReferenceAnalyser
{
public:
    void prepare (double sampleRate);
    void push (const float* mono, int numSamples) noexcept;
    std::array<float, 10> result() const;

private:
    std::array<Biquad, 10> filters;
    std::array<double, 10> sums {};
    long long count = 0;
};

std::array<float, 10> analyseReferenceBands (const float* mono, int numSamples, double sampleRate);
} // namespace ttmix::dsp
