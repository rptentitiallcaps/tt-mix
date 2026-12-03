#pragma once

// A folder of sounds played across the keys: the note of each sound from its file name
// ("Cello_C3_vl1", "Piano-F#4", "harp Db5"), and which sounds become zones.
// Message thread; no JUCE so it can be tested.

#include <algorithm>
#include <cctype>
#include <cmath>
#include <utility>
#include <string>
#include <vector>

namespace ttmix::sampler
{
// MIDI note named in a file name, middle C = C4 = 60 (the usual naming of sample libraries).
// -1 when the name holds no note. The note must stand apart from letters ("Cello" is no C).
inline int noteFromFileName (const std::string& name)
{
    static const int pitch[7] = { 9, 11, 0, 2, 4, 5, 7 }; // A B C D E F G
    const size_t n = name.size();
    for (size_t i = 0; i < n; ++i)
    {
        const char c = (char) std::toupper ((unsigned char) name[i]);
        if (c < 'A' || c > 'G')
            continue;
        if (i > 0 && std::isalpha ((unsigned char) name[i - 1]))
            continue;
        size_t j = i + 1;
        int pc = pitch[c - 'A'];
        if (j < n && (name[j] == '#' || name[j] == 's'))
        {
            // "C#4", and "Cs4" as some libraries write it
            if (name[j] == 's' && ! (j + 1 < n && (std::isdigit ((unsigned char) name[j + 1]) || name[j + 1] == '-')))
                continue;
            ++pc;
            ++j;
        }
        else if (j < n && name[j] == 'b' && j + 1 < n && (std::isdigit ((unsigned char) name[j + 1]) || name[j + 1] == '-'))
        {
            --pc;
            ++j;
        }
        bool negative = false;
        if (j < n && name[j] == '-' && j + 1 < n && name[j + 1] == '1')
        {
            negative = true;
            ++j;
        }
        if (j >= n || ! std::isdigit ((unsigned char) name[j]))
            continue;
        const int octave = negative ? -1 : name[j] - '0';
        ++j;
        if (j < n && std::isdigit ((unsigned char) name[j]))
            continue; // "C12": not a note
        const int note = (octave + 1) * 12 + pc;
        if (note >= 0 && note <= 127)
            return note;
    }
    return -1;
}

// How unsuited a file is to be the zone of its note (lower is better), from its path: release
// tails and effects last, then the velocity layer nearest the middle (v3 of 4, mf), round robin 1.
inline int zonePenalty (const std::string& path)
{
    std::vector<std::string> tokens;
    std::string t;
    for (char c : path)
    {
        if (std::isalnum ((unsigned char) c))
            t += (char) std::tolower ((unsigned char) c);
        else if (! t.empty())
        {
            tokens.push_back (t);
            t.clear();
        }
    }
    if (! t.empty())
        tokens.push_back (t);

    int penalty = 0;
    for (const auto& tok : tokens)
    {
        auto starts = [&tok] (const char* w) { return tok.rfind (w, 0) == 0; };
        if (starts ("rel") || tok.find ("release") != std::string::npos || tok == "nosusrel")
            penalty += 1000;
        else if (tok == "fx" || starts ("gliss") || starts ("noise") || tok == "keyoff" || starts ("slide"))
            penalty += 500;
        // Velocity layer "v2" / "vl3", round robin "rr2", dynamics "mf" / "ff1".
        size_t digits = tok.size();
        while (digits > 0 && std::isdigit ((unsigned char) tok[digits - 1]))
            --digits;
        const std::string word = tok.substr (0, digits);
        const int number = digits < tok.size() && tok.size() - digits < 4 ? std::stoi (tok.substr (digits)) : -1;
        if ((word == "v" || word == "vl") && number >= 0)
            penalty += 2 * std::abs (number - 3);
        else if (word == "rr" && number > 0)
            penalty += number - 1;
        else if (word == "pp" || word == "ppp")
            penalty += 5;
        else if (word == "p")
            penalty += 3;
        else if (word == "mp" || word == "f")
            penalty += 1;
        else if (word == "ff" || word == "fff")
            penalty += 2;
    }
    return penalty;
}

// Which sounds become zones: for each note the best suited sound (zonePenalty; the first on a
// tie), notes in order. Release tails and effects are left out when there are other sounds, and
// sounds without a note in their name are used only when no name has one (their note is found
// when they load). When there are more notes than zones, every k-th note is kept. Returns indices
// into roots (-1 = no note in the name). penalties may be empty (all equal).
inline std::vector<int> pickKeyZones (const std::vector<int>& roots, int maxZones, const std::vector<int>& penalties = {})
{
    auto penaltyOf = [&penalties] (int i) { return i < (int) penalties.size() ? penalties[(size_t) i] : 0; };
    constexpr int unsuited = 500; // zonePenalty of releases and effects
    bool anySuited = false;
    for (int i = 0; i < (int) roots.size(); ++i)
        anySuited = anySuited || (roots[(size_t) i] >= 0 && roots[(size_t) i] <= 127 && penaltyOf (i) < unsuited);
    std::vector<int> best (128, -1), unnamed;
    for (int i = 0; i < (int) roots.size(); ++i)
    {
        const int r = roots[(size_t) i];
        if (r < 0 || r > 127)
            unnamed.push_back (i);
        else if (anySuited && penaltyOf (i) >= unsuited)
            continue;
        else if (best[(size_t) r] < 0 || penaltyOf (i) < penaltyOf (best[(size_t) r]))
            best[(size_t) r] = i;
    }
    std::vector<int> named;
    for (int i : best)
        if (i >= 0)
            named.push_back (i);
    std::vector<int> out;
    if ((int) named.size() > maxZones)
    {
        for (int k = 0; k < maxZones; ++k)
            out.push_back (named[(size_t) (k * (int) named.size() / maxZones)]);
        return out;
    }
    out = named;
    if (named.empty())
        for (int i : unnamed)
            if ((int) out.size() < maxZones)
                out.push_back (i);
    return out;
}

// Libraries name octaves two ways (middle C = C4 or C3). From the named root of each sound and the
// note found in it (-1: none), the octave shift the whole set needs: -12, 0 or +12. Needs at least
// 3 sounds that agree on the pitch class, and 60 % of them on the shift.
inline int zoneOctaveFix (const std::vector<std::pair<int, float>>& namedAndFound)
{
    int votes[3] = { 0, 0, 0 }, total = 0;
    for (const auto& [named, found] : namedAndFound)
    {
        if (named < 0 || found < 0.0f || found < 36.0f || found > 96.0f) // octave errors are rarer mid-range
            continue;
        const float diff = found - (float) named;
        const int octaves = (int) std::lround (diff / 12.0f);
        if (std::abs (diff - 12.0f * (float) octaves) > 0.75f || octaves < -1 || octaves > 1)
            continue;
        ++votes[octaves + 1];
        ++total;
    }
    if (total < 3)
        return 0;
    for (int o : { -1, 1 })
        if (votes[o + 1] * 10 >= total * 6)
            return o * 12;
    return 0;
}

// Zones for every note: the sound whose root is nearest (the lower one on a tie).
// roots: root note of each zone; returns the zone index for notes 0..127 (-1: no zones).
inline std::vector<int> mapKeyZones (const std::vector<int>& roots)
{
    std::vector<int> out (128, -1);
    for (int note = 0; note < 128; ++note)
    {
        int best = -1, bestDist = 1000;
        for (int z = 0; z < (int) roots.size(); ++z)
        {
            if (roots[(size_t) z] < 0)
                continue;
            const int d = std::abs (note - roots[(size_t) z]);
            if (d < bestDist || (d == bestDist && best >= 0 && roots[(size_t) z] < roots[(size_t) best]))
            {
                bestDist = d;
                best = z;
            }
        }
        out[(size_t) note] = best;
    }
    return out;
}
} // namespace ttmix::sampler
