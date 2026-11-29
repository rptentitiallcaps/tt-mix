#pragma once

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

// Long-term level (dB) of a reference song in the 10 octave bands Reference Match uses.
std::array<float, 10> analyseReferenceBands (const float* mono, int numSamples, double sampleRate);
} // namespace ttmix::dsp
