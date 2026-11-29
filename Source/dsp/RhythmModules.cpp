// Rhythm Duck (tempo or sidechain volume ducking) and Rhythm Filter (tempo-synced filter LFO).

#include "DspUtil.h"
#include "Modules.h"

namespace ttmix::dsp
{
namespace
{
class RhythmDuck final : public ModuleDsp
{
public:
    enum { source, division, depth, release, curve };

    void prepare (double sr, int, int) override
    {
        sampleRate = sr;
        gainS.setTime (sr, 1.5);
        reset();
    }
    void reset() noexcept override
    {
        gainS.snap (1.0f);
        sc.env = 0.0f;
        phase.freePhase = 0.0;
    }
    void process (const float* v, const ProcessContext& ctx, float* const* ch, int nch, int n) noexcept override
    {
        const float d = v[depth] / 100.0f;
        const float rel = clampf (v[release] / 100.0f, 0.05f, 1.0f);
        const float power = 0.5f + v[curve] / 100.0f * 3.5f;
        const bool sidechain = choiceIndex (v[source], 2) == 1;
        float maxDuck = 0.0f;

        if (sidechain)
        {
            sc.setTimes (sampleRate, 1.0, 30.0 + rel * 570.0);
            for (int i = 0; i < n; ++i)
            {
                float key = 0.0f;
                if (ctx.sidechain != nullptr)
                    for (int c = 0; c < ctx.sidechainChannels; ++c)
                        key = std::max (key, std::abs (ctx.sidechain[c][i]));
                const float e = std::min (1.0f, sc.process (key) * 4.0f);
                gainS.set (1.0f - d * std::pow (e, 1.0f / power));
                const float g = gainS.next();
                for (int c = 0; c < nch; ++c)
                    ch[c][i] *= g;
                maxDuck = std::max (maxDuck, -gainToDb (g));
            }
        }
        else
        {
            double ph = 0.0, inc = 0.0;
            phase.begin (ctx, divisionBeats (choiceIndex (v[division], divisionCount)), sampleRate, ph, inc);
            for (int i = 0; i < n; ++i)
            {
                // Deepest at the start of each note, recovering over `release` of the cycle.
                const float x = clampf ((float) ph / rel, 0.0f, 1.0f);
                gainS.set (1.0f - d * std::pow (1.0f - x, power));
                const float g = gainS.next();
                for (int c = 0; c < nch; ++c)
                    ch[c][i] *= g;
                maxDuck = std::max (maxDuck, -gainToDb (g));
                ph += inc;
                if (ph >= 1.0)
                    ph -= 1.0;
            }
            phase.end (ph);
        }
        pushMeterMax (maxDuck);
    }

private:
    double sampleRate = 44100.0;
    Smooth gainS;
    EnvFollower sc;
    SyncedPhase phase;
};

class RhythmFilter final : public ModuleDsp
{
public:
    enum { type, cutoff, resonance, division, depth, shape, mix };

    void prepare (double sr, int, int) override
    {
        sampleRate = sr;
        lfoS.setTime (sr, 2.0);
        mixS.setTime (sr, 20.0);
        reset();
    }
    void reset() noexcept override
    {
        for (auto& f : filters)
            f.reset();
        lfoS.snap (0.0f);
        mixS.snap (-1.0f);
        phase.freePhase = 0.0;
        held = 0.0f;
    }
    void process (const float* v, const ProcessContext& ctx, float* const* ch, int nch, int n) noexcept override
    {
        if (mixS.cur < 0.0f)
            mixS.snap (v[mix] / 100.0f);
        mixS.set (v[mix] / 100.0f);

        const int t = choiceIndex (v[type], 3);
        const int s = choiceIndex (v[shape], 6);
        const float octaves = v[depth] / 100.0f * 4.0f;
        const double q = 0.5 + std::pow (v[resonance] / 100.0, 2.0) * 11.5;

        double ph = 0.0, inc = 0.0;
        phase.begin (ctx, divisionBeats (choiceIndex (v[division], divisionCount)), sampleRate, ph, inc);
        const int nc = std::min (nch, 2);

        for (int i = 0; i < n; ++i)
        {
            float lfo = 0.0f;
            const float p = (float) ph;
            switch (s)
            {
                case 0: lfo = std::sin (kTwoPi * p); break;
                case 1: lfo = 1.0f - 4.0f * std::abs (p - 0.5f); break;
                case 2: lfo = 2.0f * p - 1.0f; break;
                case 3: lfo = 1.0f - 2.0f * p; break;
                case 4: lfo = p < 0.5f ? 1.0f : -1.0f; break;
                default: lfo = held; break; // random step, new value each cycle
            }
            lfoS.set (lfo);
            const float l = lfoS.next();

            if ((i & 7) == 0)
            {
                const double f = v[cutoff] * std::pow (2.0, (double) (l * octaves));
                for (int c = 0; c < nc; ++c)
                    filters[(size_t) c].set (sampleRate, f, q);
            }

            const float m = mixS.next();
            for (int c = 0; c < nc; ++c)
            {
                auto& f = filters[(size_t) c];
                const float x = ch[c][i];
                f.process (x);
                const float y = t == 0 ? f.lp : t == 1 ? f.hp : f.bp;
                ch[c][i] = x + (y - x) * m;
            }

            ph += inc;
            if (ph >= 1.0)
            {
                ph -= 1.0;
                held = noise.next();
            }
        }
        phase.end (ph);
    }

private:
    double sampleRate = 44100.0;
    std::array<Svf, 2> filters;
    Smooth lfoS, mixS;
    SyncedPhase phase;
    Noise noise;
    float held = 0.0f;
};
} // namespace

ModuleInfo makeDuckInfo()
{
    return { "duck", "Rhythm Duck", "Duck", "Nh\xe1\xbb\x8bp n\xc3\xa9n theo ph\xc3\xa1" "ch (sidechain gi\xe1\xba\xa3 l\xe1\xba\xadp) ho\xe1\xba\xb7" "c theo kick qua sidechain th\xe1\xba\xadt", Category::Creative, "duck_on", true,
             {
                 P::choice ("duck_source", "Duck Source", "Source", "Tempo|Sidechain", 0),
                 P::choice ("duck_division", "Duck Division", "Note", divisionChoices, 4),
                 P::pct ("duck_depth", "Duck Depth", "Depth", 0.0f, 100.0f, 70.0f),
                 P::pct ("duck_release", "Duck Release", "Release", 5.0f, 100.0f, 60.0f),
                 P::pct ("duck_curve", "Duck Curve", "Curve", 0.0f, 100.0f, 50.0f),
             },
             [] { return std::make_unique<RhythmDuck>(); }, MeterKind::GainReduction };
}

ModuleInfo makeRhythmFilterInfo()
{
    return { "rfilter", "Rhythm Filter", "RFilter", "B\xe1\xbb\x99 l\xe1\xbb\x8d" "c ch\xe1\xba\xa1y theo nh\xe1\xbb\x8bp (house, build-up): LP/HP/BP, 6 d\xe1\xba\xa1ng s\xc3\xb3ng", Category::Creative, "rfilter_on", true,
             {
                 P::choice ("rfilter_type", "RFilter Type", "Type", "Low-pass|High-pass|Band-pass", 0),
                 P::hz ("rfilter_cutoff", "RFilter Cutoff", "Cutoff", 20.0f, 20000.0f, 1200.0f),
                 P::pct ("rfilter_resonance", "RFilter Resonance", "Resonance", 0.0f, 100.0f, 30.0f),
                 P::choice ("rfilter_division", "RFilter Division", "Note", divisionChoices, 7),
                 P::pct ("rfilter_depth", "RFilter Depth", "Depth", 0.0f, 100.0f, 50.0f),
                 P::choice ("rfilter_shape", "RFilter Shape", "Shape", "Sine|Triangle|Saw Up|Saw Down|Square|Random", 0),
                 P::pct ("rfilter_mix", "RFilter Mix", "Mix", 0.0f, 100.0f, 100.0f),
             },
             [] { return std::make_unique<RhythmFilter>(); }, MeterKind::None };
}
} // namespace ttmix::dsp
