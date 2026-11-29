#pragma once

#include <array>
#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace ttmix::dsp
{
// How a parameter value is shown and parsed. The value itself is always the plain number.
enum class Unit { None, Db, Hz, Ms, Seconds, Percent, Ratio, Semitones, Cents, Q, Choice, Toggle, Integer };

// One automatable parameter of a module. The ID is permanent once released:
// renaming it breaks the user's old projects.
struct ParamSpec
{
    const char* id = "";
    const char* name = "";     // host-visible name (ASCII)
    const char* label = "";    // UI caption, UTF-8
    float min = 0.0f, max = 1.0f, def = 0.0f;
    float centre = 0.0f;       // skew so this value sits mid-travel; 0 = linear
    float step = 0.0f;         // 0 = continuous
    Unit unit = Unit::None;
    const char* choices = nullptr; // "A|B|C" for Unit::Choice (UTF-8)
    const char* group = nullptr;   // UI row this control belongs to (UTF-8)

    constexpr ParamSpec inGroup (const char* g) const { auto c = *this; c.group = g; return c; }
    constexpr ParamSpec skew (float c) const { auto s = *this; s.centre = c; return s; }
    constexpr ParamSpec steps (float s) const { auto c = *this; c.step = s; return c; }
};

namespace P
{
    constexpr ParamSpec make (const char* id, const char* name, const char* label, float lo, float hi, float def, Unit u)
    {
        ParamSpec s;
        s.id = id; s.name = name; s.label = label; s.min = lo; s.max = hi; s.def = def; s.unit = u;
        return s;
    }
    constexpr ParamSpec db (const char* id, const char* name, const char* label, float lo, float hi, float def) { return make (id, name, label, lo, hi, def, Unit::Db).steps (0.1f); }
    constexpr ParamSpec hz (const char* id, const char* name, const char* label, float lo, float hi, float def) { return make (id, name, label, lo, hi, def, Unit::Hz); } // log-like skew applied at layout time
    constexpr ParamSpec ms (const char* id, const char* name, const char* label, float lo, float hi, float def, float centre) { return make (id, name, label, lo, hi, def, Unit::Ms).skew (centre); }
    constexpr ParamSpec pct (const char* id, const char* name, const char* label, float lo, float hi, float def) { return make (id, name, label, lo, hi, def, Unit::Percent).steps (1.0f); }
    constexpr ParamSpec semis (const char* id, const char* name, const char* label, float lo, float hi, float def) { return make (id, name, label, lo, hi, def, Unit::Semitones).steps (0.1f); }
    constexpr ParamSpec integer (const char* id, const char* name, const char* label, float lo, float hi, float def) { return make (id, name, label, lo, hi, def, Unit::Integer).steps (1.0f); }
    constexpr ParamSpec toggle (const char* id, const char* name, const char* label, bool def) { return make (id, name, label, 0.0f, 1.0f, def ? 1.0f : 0.0f, Unit::Toggle); }
    constexpr ParamSpec choice (const char* id, const char* name, const char* label, const char* items, int def)
    {
        auto s = make (id, name, label, 0.0f, 0.0f, (float) def, Unit::Choice);
        s.choices = items;
        return s;
    }
} // namespace P

// Number of items in a "A|B|C" list.
inline int countChoices (const char* items) noexcept
{
    if (items == nullptr || *items == 0)
        return 0;
    int n = 1;
    for (const char* c = items; *c != 0; ++c)
        if (*c == '|')
            ++n;
    return n;
}

// Per-block information from the host. Pointers may be null.
struct ProcessContext
{
    double bpm = 120.0;
    double ppqAtStart = 0.0;     // musical position at the first sample of the block
    bool playing = false;
    bool hasPosition = false;
    const float* const* sidechain = nullptr;
    int sidechainChannels = 0;
    const std::array<bool, 128>* heldNotes = nullptr; // MIDI notes held right now
    const std::array<float, 6>* linkedVocalBands = nullptr; // band levels (dB) of linked vocal tracks
};

// Base class of every module in the chain. Real-time rules apply to process():
// no allocation, no locks, no I/O. Values arrive in the order of the module's ParamSpec list.
class ModuleDsp
{
public:
    virtual ~ModuleDsp() = default;

    virtual void prepare (double sampleRate, int maxBlockSize, int numChannels) = 0;
    virtual void reset() noexcept = 0;
    virtual void process (const float* values, const ProcessContext& context,
                          float* const* channels, int numChannels, int numSamples) noexcept = 0;

    // Optional non-parameter data (e.g. a reference curve), message thread to audio thread
    // through atomics inside the module. getExtraData returns live analysis for the UI.
    virtual void setExtraData (const float*, int) noexcept {}
    virtual int getExtraData (float*, int) const noexcept { return 0; }

    // Fixed for a given sample rate; never depends on parameter values.
    virtual int getLatencySamples() const noexcept { return 0; }

    // Largest meter reading since the last call (gain reduction in dB, or the module's own measure).
    float popMeter() noexcept { return meter.exchange (meterIdle); }

protected:
    void pushMeterMax (float v) noexcept
    {
        float prev = meter.load();
        while (v > prev && ! meter.compare_exchange_weak (prev, v)) {}
    }
    void setMeter (float v) noexcept { meter.store (v); }

    float meterIdle = 0.0f;
    std::atomic<float> meter { 0.0f };
};

enum class Category { Core, Vocal, Dynamics, Tone, Space, Creative, Pitch, Master, Utility };

// What the module's meter shows in the UI.
enum class MeterKind { None, GainReduction, Correlation, Cents };

struct ModuleInfo
{
    const char* key;          // stable token used in the saved chain order
    const char* name;         // display name (UTF-8)
    const char* hostName;     // ASCII prefix for host parameter names ("Comp" -> "Comp On")
    const char* description;  // one line for the UI (UTF-8)
    Category category;
    const char* onId;         // enable switch parameter ID
    bool onDefault;
    std::vector<ParamSpec> params;
    std::function<std::unique_ptr<ModuleDsp>()> create;
    MeterKind meter = MeterKind::None;
};

// Every module the plug-in knows, in a fixed order (index = module ID).
const std::vector<ModuleInfo>& moduleRegistry();
int moduleIndexForKey (const char* key) noexcept;
int moduleIndexForKey (const std::string& key) noexcept;
} // namespace ttmix::dsp
