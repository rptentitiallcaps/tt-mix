// Chain adapters for the phase 1 modules. Parameter IDs here were released in 0.1: never rename.

#include "Compressor.h"
#include "DspUtil.h"
#include "EqModule.h"
#include "Limiter.h"
#include "Modules.h"

#include <deque>
#include <string>

namespace ttmix::dsp
{
namespace
{
const char* keep (std::string s)
{
    static std::deque<std::string> storage; // filled once, before any audio thread exists
    storage.push_back (std::move (s));
    return storage.back().c_str();
}

class EqAdapter final : public ModuleDsp
{
public:
    void prepare (double sr, int, int) override { eq.prepare (sr); }
    void reset() noexcept override { eq.reset(); }
    int getLatencySamples() const noexcept override { return eq.getLatencySamples(); }
    void process (const float* v, const ProcessContext& ctx, float* const* ch, int nch, int n) noexcept override
    {
        EqModule::Settings s {};
        for (size_t b = 0; b < (size_t) EqModule::numBands; ++b)
            s[b] = { isOn (v[b * 4]), v[b * 4 + 1], v[b * 4 + 2], v[b * 4 + 3] };
        eq.setTarget (s);
        std::array<float, EqModule::numDynBands> dyn {
            v[37], // LS
            v[33], // Band 1 (250 Hz, legacy eq_dyn1)
            v[38], // Band 2 (1 kHz)
            v[34], // Band 3 (3 kHz, legacy eq_dyn2)
            0.0f,  // Band 4
            0.0f,  // HS
        };
        eq.setExtraFull (choiceIndex (v[32], 3), dyn, choiceIndex (v[36], 3),
                         isOn (v[39]), choiceIndex (v[35], 2) == 1, isOn (v[40]));
        eq.process (ch, std::min (nch, EqModule::maxChannels), n, ctx.sidechain, ctx.sidechainChannels);
    }
    int getExtraData (float* out, int maxCount) const noexcept override
    {
        if (out == nullptr || maxCount < 1)
            return 0;
        out[0] = eq.getAutoHpfHz();
        return 1;
    }

private:
    EqModule eq;
};

class CompAdapter final : public ModuleDsp
{
public:
    void prepare (double sr, int, int) override { comp.prepare (sr); }
    void reset() noexcept override { comp.reset(); }
    void process (const float* v, const ProcessContext&, float* const* ch, int nch, int n) noexcept override
    {
        const int modeIdx = choiceIndex (v[7], 4);
        Compressor::Params p;
        p.thresholdDb = v[0];
        p.ratio = v[1];
        p.attackMs = v[2];
        p.releaseMs = v[3];
        p.kneeDb = v[4];
        p.makeupDb = v[5];
        p.mix = v[6] / 100.0f;
        p.fetMode = (modeIdx == 1);
        p.circuit = (Compressor::Circuit) modeIdx;
        p.autoRatio = isOn (v[8]);
        p.autoMakeup = isOn (v[9]);
        p.rvoxMode = isOn (v[10]);
        p.rvoxGateDb = v[11];
        comp.setParams (p);
        comp.process (ch, nch, n);
        pushMeterMax (comp.popGainReductionDb());
    }
    int getExtraData (float* out, int maxCount) const noexcept override
    {
        if (out == nullptr || maxCount < 1)
            return 0;
        out[0] = (float) comp.getStatusLevel();
        return 1;
    }

private:
    Compressor comp;
};

class LimAdapter final : public ModuleDsp
{
public:
    void prepare (double sr, int, int nch) override { lim.prepare (sr, std::min (2, std::max (1, nch))); }
    void reset() noexcept override { lim.reset(); }
    int getLatencySamples() const noexcept override { return lim.getLatencySamples(); }
    void process (const float* v, const ProcessContext&, float* const* ch, int nch, int n) noexcept override
    {
        Limiter::Params p;
        p.enabled = true;
        p.inputGainDb = v[0];
        p.ceilingDb = v[1];
        p.releaseMs = v[2];
        p.autoRelease = isOn (v[3]);
        p.style = choiceIndex (v[4], 5);
        p.transientLink = v[5] / 100.0f;
        p.releaseLink = v[6] / 100.0f;
        p.dcFilter = isOn (v[7]);
        p.auditionDelta = isOn (v[8]);
        p.unityGain = isOn (v[9]);
        lim.setParams (p);
        lim.process (ch, std::min (nch, 2), n);
        pushMeterMax (lim.popGainReductionDb());
    }
    int getExtraData (float* out, int maxCount) const noexcept override
    {
        if (out == nullptr || maxCount < 1)
            return 0;
        out[0] = (float) lim.getStatusLevel();
        return 1;
    }

private:
    Limiter lim;
};

struct EqBandDefaultDsp
{
    const char* shortName;
    bool on;
    float freq, q;
};

constexpr EqBandDefaultDsp bandDefaults[8] = {
    { "HP", false, 30.0f, 0.707f }, { "LS", true, 100.0f, 0.707f }, { "1", true, 250.0f, 1.0f },
    { "2", true, 1000.0f, 1.0f },   { "3", true, 3000.0f, 1.0f },  { "4", true, 6000.0f, 1.0f },
    { "HS", true, 10000.0f, 0.707f }, { "LP", false, 20000.0f, 0.707f },
};
} // namespace

ModuleInfo makeEqInfo()
{
    std::vector<ParamSpec> params;
    for (int b = 0; b < 8; ++b)
    {
        const auto& d = bandDefaults[b];
        const std::string id = "eq" + std::to_string (b + 1) + "_";
        const std::string name = std::string ("EQ ") + d.shortName + " ";
        const char* group = keep (d.shortName);
        params.push_back (P::toggle (keep (id + "on"), keep (name + "On"), "On", d.on).inGroup (group));
        params.push_back (P::hz (keep (id + "freq"), keep (name + "Freq"), "Freq", 20.0f, 20000.0f, d.freq).skew (632.0f).inGroup (group));
        params.push_back (P::db (keep (id + "gain"), keep (name + "Gain"), "Gain", -18.0f, 18.0f, 0.0f).inGroup (group));
        params.push_back (P::make (keep (id + "q"), keep (name + "Q"), "Q", 0.1f, 10.0f, d.q, Unit::Q).skew (1.0f).inGroup (group));
    }

    params.push_back (P::choice ("eq_hpf_slope", "EQ HPF Slope", "HPF Slope", "12 dB|24 dB|48 dB", 0).inGroup ("HP"));
    params.push_back (P::db ("eq_dyn1", "EQ Dyn Band 1", "Dyn 250Hz", -12.0f, 12.0f, 0.0f).inGroup ("1"));
    params.push_back (P::db ("eq_dyn2", "EQ Dyn Band 3", "Dyn 3kHz", -12.0f, 12.0f, 0.0f).inGroup ("3"));
    params.push_back (P::choice ("eq_phase", "EQ Phase", "Phase", "T\xe1\xbb\x91i thi\xe1\xbb\x83u|Tuy\xe1\xba\xbfn t\xc3\xadnh", 0));
    params.push_back (P::choice ("eq_ms_mode", "EQ M/S Mode", "K\xc3\xaanh", "Stereo|Mid|Side", 0));
    params.push_back (P::db ("eq_dyn_ls", "EQ Dyn LS", "Dyn LS", -12.0f, 12.0f, 0.0f).inGroup ("LS"));
    params.push_back (P::db ("eq_dyn_2", "EQ Dyn Band 2", "Dyn 1kHz", -12.0f, 12.0f, 0.0f).inGroup ("2"));
    params.push_back (P::toggle ("eq_dyn_sc", "EQ External Sidechain", "Ext SC", false));
    params.push_back (P::toggle ("eq_auto_hpf", "EQ Pitch Auto-HPF", "Auto HPF", false).inGroup ("HP"));

    return { "eq", "EQ", "EQ", "EQ 8 b\xc4\x83ng: c\xe1\xba\xaft tr\xe1\xba\xa7m, shelf, 4 peak, l\xe1\xbb\x8d" "c cao", Category::Core,
             "eq_on", true, std::move (params), [] { return std::make_unique<EqAdapter>(); }, MeterKind::None };
}

ModuleInfo makeCompressorInfo()
{
    return { "comp", "Compressor", "Comp", "N\xc3\xa9n d\xe1\xba\xa3i \xc4\x91\xe1\xbb\x99ng 4 m\xe1\xba\xa1" "ch + Auto-Ratio + 1-Num R-Vox",
             Category::Core, "comp_on", true,
             {
                 P::db ("comp_threshold", "Comp Threshold", "Threshold", -60.0f, 0.0f, -18.0f),
                 P::make ("comp_ratio", "Comp Ratio", "Ratio", 1.0f, 20.0f, 3.0f, Unit::Ratio).skew (4.0f),
                 P::ms ("comp_attack", "Comp Attack", "Attack", 0.1f, 100.0f, 10.0f, 10.0f),
                 P::ms ("comp_release", "Comp Release", "Release", 10.0f, 1000.0f, 100.0f, 100.0f),
                 P::db ("comp_knee", "Comp Knee", "Knee", 0.0f, 24.0f, 6.0f),
                 P::db ("comp_makeup", "Comp Makeup", "Makeup", -12.0f, 24.0f, 0.0f),
                 P::pct ("comp_mix", "Comp Mix", "Mix", 0.0f, 100.0f, 100.0f),
                 P::choice ("comp_mode", "Comp Mode", "Mode", "Classic|FET|Opto|Vari-Mu", 0),
                 P::toggle ("comp_auto_ratio", "Comp Auto Ratio", "Auto Ratio", false),
                 P::toggle ("comp_auto_gain", "Comp Auto Makeup", "Auto Gain", false),
                 P::toggle ("comp_rvox", "Comp 1-Slider R-Vox", "1-Num R-Vox", false),
                 P::db ("comp_rvox_gate", "Comp R-Vox Gate", "Gate", -80.0f, -20.0f, -60.0f),
             },
             [] { return std::make_unique<CompAdapter>(); }, MeterKind::GainReduction };
}

ModuleInfo makeLimiterInfo()
{
    return { "lim", "Limiter", "Limiter", "Limiter True-Peak 5 ki\xe1\xbb\x83u + T\xc3\xa1" "ch Link \xc4\x90\xe1\xbb\x89nh/H\xe1\xbb\x93i + 1:1 + Delta",
             Category::Core, "lim_on", true,
             {
                 P::db ("lim_input", "Limiter Input", "Input", 0.0f, 24.0f, 0.0f),
                 P::db ("lim_ceiling", "Limiter Ceiling", "Ceiling", -12.0f, 0.0f, -1.0f),
                 P::ms ("lim_release", "Limiter Release", "Release", 1.0f, 500.0f, 50.0f, 50.0f),
                 P::toggle ("lim_auto", "Limiter Auto Release", "Auto Rel", false),
                 P::choice ("lim_style", "Limiter Style", "Style", "Trong|Punchy|Modern Loud|Dynamic|Safe", 0),
                 P::pct ("lim_trans_link", "Limiter Transient Link", "Link \xc4\x90\xe1\xbb\x89nh", 0.0f, 100.0f, 100.0f),
                 P::pct ("lim_rel_link", "Limiter Release Link", "Link H\xe1\xbb\x93i", 0.0f, 100.0f, 100.0f),
                 P::toggle ("lim_dc", "Limiter DC Filter", "DC Filter", true),
                 P::toggle ("lim_delta", "Limiter Audition Delta", "Delta C\xe1\xba\xaft", false),
                 P::toggle ("lim_unity", "Limiter 1:1 Unity Gain", "1:1 M\xe1\xbb\xa9" "c", false),
             },
             [] { return std::make_unique<LimAdapter>(); }, MeterKind::GainReduction };
}
} // namespace ttmix::dsp
