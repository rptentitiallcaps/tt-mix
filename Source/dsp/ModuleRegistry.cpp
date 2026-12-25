#include "Modules.h"

#include <cstring>

namespace ttmix::dsp
{
const std::vector<ModuleInfo>& moduleRegistry()
{
    // Order matters only for display; saved projects refer to modules by key.
    static const std::vector<ModuleInfo> modules = []
    {
        std::vector<ModuleInfo> m;
        m.push_back (makeEqInfo());
        m.push_back (makeCompressorInfo());
        m.push_back (makeLimiterInfo());
        m.push_back (makeGateInfo());
        m.push_back (makeDeEsserInfo());
        m.push_back (makeBreathInfo());
        m.push_back (makeSaturationInfo());
        m.push_back (makeDoublerInfo());
        m.push_back (makeDelayInfo());
        m.push_back (makeReverbInfo());
        m.push_back (makeDuckInfo());
        m.push_back (makeThrowInfo());
        m.push_back (makeTelephoneInfo());
        m.push_back (makeTransientInfo());
        m.push_back (makeGlueInfo());
        m.push_back (makeParallelInfo());
        m.push_back (makeRhythmFilterInfo());
        m.push_back (makeAmpInfo());
        m.push_back (makeTuneInfo());
        m.push_back (makeFormantInfo());
        m.push_back (makeHarmonyInfo());
        m.push_back (makeTrackEqInfo());
        m.push_back (makeImagerInfo());
        m.push_back (makeUnmaskInfo());
        m.push_back (makeMultibandInfo());
        m.push_back (makeMsEqInfo());
        m.push_back (makeDitherInfo());
        m.push_back (makeRefMatchInfo());
        m.push_back (makeDeNoiseInfo());
        m.push_back (makeVocoderInfo());
        m.push_back (makeRiderInfo());
        m.push_back (makeOptoInfo());
        m.push_back (makeAirInfo());
        m.push_back (makeClipperInfo());
        m.push_back (makeDeReverbInfo());
        m.push_back (makeDePlosiveInfo());
        return m;
    }();
    return modules;
}

int moduleIndexForKey (const char* key) noexcept
{
    const auto& modules = moduleRegistry();
    for (size_t i = 0; i < modules.size(); ++i)
        if (std::strcmp (modules[i].key, key) == 0)
            return (int) i;
    return -1;
}

int moduleIndexForKey (const std::string& key) noexcept { return moduleIndexForKey (key.c_str()); }
} // namespace ttmix::dsp
