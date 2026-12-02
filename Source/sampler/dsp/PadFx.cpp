#include "PadFx.h"

#include <algorithm>

namespace ttmix::sampler
{
const std::vector<std::string>& padFxKeys()
{
    static const std::vector<std::string> keys { "eq", "comp", "sat", "trans", "gate", "amp", "tele", "rfilter",
                                                 "doubler", "delay", "reverb", "glue", "parallel", "mband", "imager", "trackeq" };
    return keys;
}

bool isPadFxKey (const std::string& key)
{
    const auto& k = padFxKeys();
    return std::find (k.begin(), k.end(), key) != k.end() && dsp::moduleIndexForKey (key) >= 0;
}

FxSlotSettings defaultFxSlot (const std::string& key)
{
    FxSlotSettings s;
    const int index = dsp::moduleIndexForKey (key);
    if (index < 0)
        return s;
    s.key = key;
    const auto& params = dsp::moduleRegistry()[(size_t) index].params;
    for (size_t i = 0; i < params.size() && i < (size_t) maxFxParams; ++i)
        s.values[i] = params[i].def;
    return s;
}

FxChain::FxChain (const std::array<std::string, fxSlotsPerPad>& k) : keys (k)
{
    for (size_t i = 0; i < keys.size(); ++i)
    {
        const int index = keys[i].empty() ? -1 : dsp::moduleIndexForKey (keys[i]);
        if (index >= 0 && dsp::moduleRegistry()[(size_t) index].params.size() <= (size_t) maxFxParams)
            modules[i] = dsp::moduleRegistry()[(size_t) index].create();
    }
}

void FxChain::prepare (double sampleRate, int maxBlock)
{
    preparedBlock = std::max (16, maxBlock);
    for (auto& m : modules)
        if (m != nullptr)
            m->prepare (sampleRate, preparedBlock, 2);
    running.fill (false);
}

void FxChain::reset() noexcept
{
    for (auto& m : modules)
        if (m != nullptr)
            m->reset();
    running.fill (false);
}

void FxChain::process (const std::array<FxSlotSettings, fxSlotsPerPad>& settings, const dsp::ProcessContext& context,
                       float* const* channels, int numSamples) noexcept
{
    for (int start = 0; start < numSamples; start += preparedBlock)
    {
        const int n = std::min (preparedBlock, numSamples - start);
        float* sub[2] = { channels[0] + start, channels[1] + start };
        for (size_t i = 0; i < modules.size(); ++i)
        {
            auto* m = modules[i].get();
            if (m == nullptr || settings[i].key != keys[i])
                continue;
            if (! settings[i].on)
            {
                running[i] = false;
                continue;
            }
            if (! running[i])
            {
                m->reset();
                running[i] = true;
            }
            m->process (settings[i].values.data(), context, sub, 2, n);
        }
    }
}
} // namespace ttmix::sampler
