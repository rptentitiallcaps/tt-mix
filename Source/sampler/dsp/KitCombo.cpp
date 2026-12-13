#include "KitCombo.h"

#include "Analysis.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <random>

namespace ttmix::sampler
{
namespace
{
    float overlap (const ComboCandidate& a, const ComboCandidate& b, int from, int to)
    {
        if (! a.measured() || ! b.measured())
            return 0.0f;
        float sum = 0.0f;
        for (int k = from; k <= to; ++k)
            sum += std::min (a.bands[(size_t) k], b.bands[(size_t) k]);
        return sum;
    }

    const ComboCandidate* byId (const std::vector<ComboCandidate>& pool, int id)
    {
        if (id >= 0 && id < (int) pool.size() && pool[(size_t) id].id == id)
            return &pool[(size_t) id];
        for (const auto& c : pool)
            if (c.id == id)
                return &c;
        return nullptr;
    }

    float foldSemis (float d) noexcept
    {
        d = std::fmod (d, 12.0f);
        if (d > 6.0f)
            d -= 12.0f;
        if (d < -6.0f)
            d += 12.0f;
        return d;
    }
} // namespace

float comboTargetDb (Tag role) noexcept
{
    switch (role)
    {
        case Tag::Kick: return -14.0f;
        case Tag::Bass808: return -15.0f;
        case Tag::Snare: return -16.0f;
        case Tag::Clap: return -18.0f;
        case Tag::Hat:
        case Tag::OpenHat: return -24.0f;
        case Tag::Cymbal: return -26.0f;
        case Tag::Perc: return -22.0f;
        default: return -24.0f;
    }
}

float comboScore (const std::vector<ComboCandidate>& pool, const std::array<int, comboPads>& picks, const ComboOptions& opt)
{
    float score = 0.0f;
    std::map<int, int> packs;
    for (int i = 0; i < comboPads; ++i)
    {
        const auto* a = byId (pool, picks[(size_t) i]);
        if (a == nullptr)
            continue;
        ++packs[a->pack];
        if (opt.songKey >= 0 && a->tag == Tag::Bass808 && a->note >= 0.0f)
            score += 0.08f * (float) std::abs (semitonesToKey ((int) std::lround (a->note) % 12, opt.songMinor, opt.songKey, opt.songMinor));
        for (int j = i + 1; j < comboPads; ++j)
        {
            const auto* b = byId (pool, picks[(size_t) j]);
            if (b == nullptr)
                continue;
            if (a->id == b->id)
                score += 100.0f;
            const bool kickAnd808 = (a->tag == Tag::Kick && b->tag == Tag::Bass808) || (a->tag == Tag::Bass808 && b->tag == Tag::Kick);
            const bool snareAndClap = (a->tag == Tag::Snare && b->tag == Tag::Clap) || (a->tag == Tag::Clap && b->tag == Tag::Snare);
            const bool hats = (a->tag == Tag::Hat && b->tag == Tag::OpenHat) || (a->tag == Tag::OpenHat && b->tag == Tag::Hat);
            if (kickAnd808)
                score += 2.0f * overlap (*a, *b, 0, 1);   // the low end is where they fight
            else if (snareAndClap)
                score += 1.0f * overlap (*a, *b, 2, 3);
            else if (hats)
                score += 0.5f * overlap (*a, *b, 3, numBands - 1);
            else if (a->tag == b->tag)
                score += 0.3f * overlap (*a, *b, 0, numBands - 1); // two of a kind should differ
        }
    }
    int most = 0;
    for (const auto& [pack, n] : packs)
        most = std::max (most, n);
    return score - 0.15f * (float) most; // sounds from one pack share a colour
}

std::array<ComboPick, comboPads> buildCombo (const std::vector<ComboCandidate>& pool, const std::array<int, comboPads>& fixed,
                                             const ComboOptions& opt)
{
    const auto& layout = comboLayout();
    std::mt19937 rng (opt.seed);
    auto rnd = [&rng] (size_t n) { return (size_t) (rng() % (uint32_t) std::max<size_t> (1, n)); };

    // Candidates by role: the kind itself, else a close kind.
    std::array<std::vector<int>, comboPads> byRole;
    for (int i = 0; i < comboPads; ++i)
    {
        for (const auto& c : pool)
            if (c.tag == layout[(size_t) i])
                byRole[(size_t) i].push_back (c.id);
        if (byRole[(size_t) i].empty())
            for (const auto& c : pool)
                if (c.tag != layout[(size_t) i] && sameGroup (c.tag, layout[(size_t) i]) && isComboTag (c.tag))
                    byRole[(size_t) i].push_back (c.id);
    }

    std::array<int, comboPads> best;
    best.fill (-1);
    float bestScore = 1.0e9f;
    for (int t = 0; t < std::max (1, opt.tries); ++t)
    {
        std::array<int, comboPads> picks;
        picks.fill (-1);
        const int anchor = pool.empty() ? 0 : pool[rnd (pool.size())].pack;
        for (int i = 0; i < comboPads; ++i)
        {
            if (fixed[(size_t) i] >= 0)
            {
                picks[(size_t) i] = fixed[(size_t) i];
                continue;
            }
            const auto& ids = byRole[(size_t) i];
            if (ids.empty())
                continue;
            for (int attempt = 0; attempt < 6; ++attempt)
            {
                int id = ids[rnd (ids.size())];
                if (rng() % 10 < 7) // most of the time from the anchor pack
                {
                    std::vector<int> inPack;
                    for (int k : ids)
                        if (const auto* c = byId (pool, k); c != nullptr && c->pack == anchor)
                            inPack.push_back (k);
                    if (! inPack.empty())
                        id = inPack[rnd (inPack.size())];
                }
                if (std::find (picks.begin(), picks.end(), id) == picks.end() || attempt == 5)
                {
                    picks[(size_t) i] = id;
                    break;
                }
            }
        }
        const float s = comboScore (pool, picks, opt);
        if (s < bestScore)
        {
            bestScore = s;
            best = picks;
        }
    }

    std::array<ComboPick, comboPads> out;
    const ComboCandidate* first808 = nullptr;
    for (int i = 0; i < comboPads; ++i)
    {
        const auto* c = byId (pool, best[(size_t) i]);
        if (c == nullptr)
            continue;
        out[(size_t) i].id = c->id;
        if (c->measured())
            out[(size_t) i].gainDb = std::clamp (comboTargetDb (layout[(size_t) i]) - c->levelDb, -12.0f, 6.0f);
        if (first808 == nullptr && layout[(size_t) i] == Tag::Bass808 && c->note >= 0.0f)
            first808 = c;
    }
    // The kick sits on the 808's note (as the song's key will move it), when it is close.
    if (first808 != nullptr)
    {
        float target = first808->note;
        if (opt.songKey >= 0)
            target += (float) semitonesToKey ((int) std::lround (first808->note) % 12, opt.songMinor, opt.songKey, opt.songMinor);
        for (int i = 0; i < comboPads; ++i)
        {
            const auto* c = byId (pool, best[(size_t) i]);
            if (c != nullptr && layout[(size_t) i] == Tag::Kick && c->note >= 0.0f)
            {
                const float d = foldSemis (target - c->note);
                out[(size_t) i].tuneSemis = std::abs (d) <= 3.0f ? d : 0.0f;
            }
        }
    }
    return out;
}

bool detectKick808PhaseConflict (const float* kick, int64_t kickLen, double kickSr,
                                 const float* bass, int64_t bassLen, double bassSr) noexcept
{
    if (kick == nullptr || bass == nullptr || kickLen < 64 || bassLen < 64)
        return false;
    const double sr = kickSr > 8000.0 ? kickSr : 48000.0;
    const double bassStep = (bassSr > 8000.0 ? bassSr : sr) / sr;
    const int n = (int) std::min<int64_t> ((int64_t) (0.035 * sr),
                                           std::min (kickLen, (int64_t) ((double) bassLen / std::max (0.25, bassStep))));
    if (n < 64)
        return false;

    // 2-pole ~130 Hz low-pass isolates sub-bass fundamentals where Kick/808 cancellation occurs.
    const double alpha = 1.0 - std::exp (-2.0 * 3.14159265358979323846 * 130.0 / sr);
    double k1 = 0.0, k2 = 0.0, b1 = 0.0, b2 = 0.0;
    double dot = 0.0, ek = 0.0, eb = 0.0;
    for (int i = 0; i < n; ++i)
    {
        const double ks = (double) kick[i];
        const int64_t bi = std::min (bassLen - 1, (int64_t) ((double) i * bassStep));
        const double bs = (double) bass[bi];
        k1 += alpha * (ks - k1);
        k2 += alpha * (k1 - k2);
        b1 += alpha * (bs - b1);
        b2 += alpha * (b1 - b2);
        dot += k2 * b2;
        ek += k2 * k2;
        eb += b2 * b2;
    }
    const double denom = std::sqrt (ek * eb);
    if (denom < 1.0e-7)
        return false;
    const double corr = dot / denom;
    return corr < -0.18;
}
} // namespace ttmix::sampler
