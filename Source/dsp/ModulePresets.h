#pragma once

// Factory preset packs for single modules. Each pack belongs to one module key; a preset
// sets only that module's parameters (anything not listed returns to its default).
// Names are UTF-8. Every module also gets a "default" entry, added by the preset manager.

#include <utility>
#include <vector>

namespace ttmix::dsp
{
struct ModulePresetSpec
{
    const char* moduleKey;
    const char* name;
    std::vector<std::pair<const char*, float>> values;
};

const std::vector<ModulePresetSpec>& modulePresets();
} // namespace ttmix::dsp
