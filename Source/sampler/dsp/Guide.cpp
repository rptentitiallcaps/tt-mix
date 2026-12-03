#include "Guide.h"
#include "Scales.h"

#include <algorithm>
#include <cmath>

namespace ttmix::sampler
{
namespace
{
    // How loud each kind of sound usually sits against the kick / 808 (dB).
    float levelOffset (Tag t)
    {
        switch (t)
        {
            case Tag::Kick: case Tag::Bass808: case Tag::Bass: return 0.0f;
            case Tag::Snare: return -1.0f;
            case Tag::Clap: return -2.0f;
            case Tag::Vox: return -2.0f;
            case Tag::Keys: case Tag::Folk: case Tag::Piano: case Tag::Guitar: case Tag::Strings: case Tag::Wind:
            case Tag::Synth: case Tag::Atmos: case Tag::Pluck: case Tag::Bell: return -3.0f;
            case Tag::Perc: return -6.0f;
            case Tag::Fx: return -6.0f;
            case Tag::Hat: case Tag::OpenHat: return -8.0f;
            case Tag::Cymbal: return -9.0f;
            case Tag::Other: case Tag::NumTags: default: return -4.0f;
        }
    }

    bool pitched (Tag t)
    {
        return t == Tag::Bass808 || t == Tag::Bass || isInstrument (t);
    }

    float db (float lin) { return 20.0f * std::log10 (std::max (1.0e-9f, lin)); }
}

std::vector<GuideIssue> checkBank (const std::array<GuidePad, 16>& pads, int songKey, bool songMinor)
{
    std::vector<GuideIssue> out;

    // Loudness of the bank: median of what each pad would be at the kick's level.
    std::vector<float> norm;
    for (const auto& p : pads)
        if (p.used && ! p.loop && p.rmsDb > -90.0f)
            norm.push_back (p.rmsDb + p.gainDb - levelOffset (p.tag));
    float median = 0.0f;
    if (! norm.empty())
    {
        std::sort (norm.begin(), norm.end());
        median = norm[norm.size() / 2];
    }

    int closedHat = -1, openHat = -1;
    for (int i = 0; i < (int) pads.size(); ++i)
    {
        const auto& p = pads[(size_t) i];
        if (! p.used)
            continue;

        const float overDb = db (p.peak) + p.gainDb;
        if (overDb > 0.0f)
            out.push_back ({ GuideKind::Clip, i, overDb, p.gainDb - overDb - 1.0f });
        else if (norm.size() >= 3 && ! p.loop && p.rmsDb > -90.0f)
        {
            const float off = p.rmsDb + p.gainDb - levelOffset (p.tag) - median;
            if (std::abs (off) > 6.0f)
            {
                // Not above 0 dBFS once fixed.
                const float target = std::min (p.gainDb - off, -db (p.peak) - 1.0f);
                out.push_back ({ GuideKind::Level, i, off, std::clamp (target, -60.0f, 12.0f) });
            }
        }

        if (songKey >= 0 && pitched (p.tag) && ! p.loop && ! p.followKey && p.note >= 0.0f)
        {
            const int played = (int) std::lround (p.note + p.tune);
            const int scale = (int) (songMinor ? Scale::Minor : Scale::Major);
            if (played >= 0 && played <= 127 && ! inScale (played, scale, songKey))
            {
                const int to = quantizeToScale (played, scale, songKey);
                out.push_back ({ GuideKind::OffKey, i, (float) (played - to), p.tune + (float) (to - played) });
            }
        }

        const double silence = (p.soundStart - p.start) * p.seconds;
        if (silence > 0.015 && ! p.loop && p.tag != Tag::Fx) // risers fade in on purpose
            out.push_back ({ GuideKind::Silence, i, (float) silence,
                             std::max (p.start, p.soundStart - (float) (0.002 / std::max (1.0e-6, p.seconds))) });

        if (p.tag == Tag::Hat && closedHat < 0)
            closedHat = i;
        if (p.tag == Tag::OpenHat && openHat < 0)
            openHat = i;
    }

    if (closedHat >= 0 && openHat >= 0)
    {
        const int a = pads[(size_t) closedHat].choke, b = pads[(size_t) openHat].choke;
        if (a == 0 || a != b)
        {
            // The closed hat's group, else the first group no pad of the bank uses.
            int group = a;
            for (int g = 1; group == 0 && g <= 8; ++g)
            {
                bool usedGroup = false;
                for (const auto& p : pads)
                    usedGroup = usedGroup || (p.used && p.choke == g);
                if (! usedGroup)
                    group = g;
            }
            out.push_back ({ GuideKind::Choke, openHat, (float) closedHat, (float) std::max (1, group) });
        }
    }
    return out;
}
} // namespace ttmix::sampler
