#pragma once

// FX of Bep Anh Trung 2: up to 4 Bep Anh Trung modules on each pad, and 2 send buses (reverb,
// delay) shared by the kit. Settings are kit data (not host parameters). The running modules
// live in an FxChain: built and prepared on the message thread, processed on the audio thread.

#include "dsp/ModuleApi.h"

#include <array>
#include <memory>
#include <string>
#include <vector>

namespace ttmix::sampler
{
constexpr int fxSlotsPerPad = 4;
constexpr int maxFxParams = 32;
constexpr int numSends = 2; // A = reverb, B = delay

// Module keys a pad may use: no look-ahead (the sampler reports no latency), no vocal-only tools.
const std::vector<std::string>& padFxKeys();
bool isPadFxKey (const std::string& key);

struct FxSlotSettings
{
    std::string key;                 // module key, empty = free slot
    bool on = true;
    std::array<float, maxFxParams> values {}; // in the module's ParamSpec order
};

struct PadFxSettings
{
    std::array<FxSlotSettings, fxSlotsPerPad> slots;
    std::array<float, numSends> send {}; // 0..1, taken after the pad's FX

    bool hasModules() const noexcept
    {
        for (const auto& s : slots)
            if (! s.key.empty())
                return true;
        return false;
    }
};

// A slot with the module's default values.
FxSlotSettings defaultFxSlot (const std::string& key);

// The modules of one pad (or one send bus), in slot order.
class FxChain
{
public:
    // Creates the modules for these keys (message thread, allocates).
    explicit FxChain (const std::array<std::string, fxSlotsPerPad>& keys);

    void prepare (double sampleRate, int maxBlock);
    void reset() noexcept;

    // In place, any block size (split into prepared blocks). Slots that are off are skipped and
    // reset when they come back, so they start clean.
    void process (const std::array<FxSlotSettings, fxSlotsPerPad>& settings, const dsp::ProcessContext& context,
                  float* const* channels, int numSamples) noexcept;

    const std::array<std::string, fxSlotsPerPad>& getKeys() const noexcept { return keys; }

private:
    std::array<std::string, fxSlotsPerPad> keys;
    std::array<std::unique_ptr<dsp::ModuleDsp>, fxSlotsPerPad> modules;
    std::array<bool, fxSlotsPerPad> running {};
    int preparedBlock = 512;
};
} // namespace ttmix::sampler
