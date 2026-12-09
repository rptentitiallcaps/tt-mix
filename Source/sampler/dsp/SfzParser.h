#pragma once

// Lightweight, real-world SFZ instrument parser for Bep Anh Trung 2 (pure C++20, zero JUCE dependency).
// Supports <control> default_path=, <global>, <group>, <region> inheritance, comments (//),
// filenames with spaces, MIDI note names (c3, f#4, bb2) and numbers (0..127), velocity layers, and ADSR.

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <string>
#include <vector>

namespace ttmix::sampler
{
struct SfzRegion
{
    std::string samplePath; // relative path (default_path + sample, normalized with '/')
    int rootNote = 60;      // pitch_keycenter or key (0..127)
    int loKey = 0;
    int hiKey = 127;
    int loVel = 0;
    int hiVel = 127;
    float attackSec = -1.0f;
    float releaseSec = -1.0f;
};

namespace sfz_detail
{
inline std::string trim (const std::string& s)
{
    std::size_t a = 0;
    while (a < s.size() && std::isspace ((unsigned char) s[a])) ++a;
    std::size_t b = s.size();
    while (b > a && std::isspace ((unsigned char) s[b - 1])) --b;
    return s.substr (a, b - a);
}

inline std::string toLower (std::string s)
{
    for (char& c : s) c = (char) std::tolower ((unsigned char) c);
    return s;
}

inline int parseMidiNote (const std::string& raw, int fallback = 60) noexcept
{
    const std::string s = toLower (trim (raw));
    if (s.empty())
        return fallback;
    if (std::isdigit ((unsigned char) s[0]) || s[0] == '-')
    {
        const int v = std::atoi (s.c_str());
        return std::clamp (v, 0, 127);
    }
    int pc = -1;
    switch (s[0])
    {
        case 'c': pc = 0; break;
        case 'd': pc = 2; break;
        case 'e': pc = 4; break;
        case 'f': pc = 5; break;
        case 'g': pc = 7; break;
        case 'a': pc = 9; break;
        case 'b': pc = 11; break;
        default: return fallback;
    }
    std::size_t idx = 1;
    if (idx < s.size() && (s[idx] == '#' || s[idx] == 's')) { ++pc; ++idx; }
    else if (idx < s.size() && s[idx] == 'b') { --pc; ++idx; }
    if (idx >= s.size())
        return fallback;
    const int oct = std::atoi (s.c_str() + idx);
    return std::clamp ((oct + 1) * 12 + pc, 0, 127);
}

inline std::string normSlash (std::string p)
{
    for (char& c : p)
        if (c == '\\') c = '/';
    return p;
}
} // namespace sfz_detail

inline std::vector<SfzRegion> parseSfzText (const std::string& text)
{
    std::vector<SfzRegion> out;
    if (text.empty())
        return out;

    enum class Sec { None, Control, Global, Group, Region };
    Sec sec = Sec::None;
    std::string defaultPath;
    SfzRegion globalReg, groupReg, curReg;
    bool inRegion = false;

    auto flushRegion = [&] {
        if (inRegion && ! curReg.samplePath.empty())
        {
            if (curReg.loKey > curReg.hiKey) std::swap (curReg.loKey, curReg.hiKey);
            if (curReg.loVel > curReg.hiVel) std::swap (curReg.loVel, curReg.hiVel);
            out.push_back (curReg);
        }
        inRegion = false;
    };

    auto applyOpcode = [&] (const std::string& keyRaw, const std::string& valRaw) {
        const std::string k = sfz_detail::toLower (sfz_detail::trim (keyRaw));
        const std::string v = sfz_detail::trim (valRaw);
        if (k.empty() || v.empty())
            return;
        if (sec == Sec::Control)
        {
            if (k == "default_path")
                defaultPath = sfz_detail::normSlash (v);
            return;
        }
        SfzRegion* target = (sec == Sec::Global) ? &globalReg : (sec == Sec::Group ? &groupReg : (sec == Sec::Region ? &curReg : nullptr));
        if (target == nullptr)
            return;

        if (k == "sample")
        {
            std::string sp = sfz_detail::normSlash (v);
            if (! defaultPath.empty() && sp.find (defaultPath) != 0)
            {
                if (defaultPath.back() != '/' && ! sp.empty() && sp.front() != '/')
                    sp = defaultPath + "/" + sp;
                else
                    sp = defaultPath + sp;
            }
            target->samplePath = sp;
        }
        else if (k == "pitch_keycenter") target->rootNote = sfz_detail::parseMidiNote (v, target->rootNote);
        else if (k == "key")             target->rootNote = target->loKey = target->hiKey = sfz_detail::parseMidiNote (v, target->rootNote);
        else if (k == "lokey")           target->loKey = sfz_detail::parseMidiNote (v, 0);
        else if (k == "hikey")           target->hiKey = sfz_detail::parseMidiNote (v, 127);
        else if (k == "lovel")           target->loVel = std::clamp (std::atoi (v.c_str()), 0, 127);
        else if (k == "hivel")           target->hiVel = std::clamp (std::atoi (v.c_str()), 0, 127);
        else if (k == "ampeg_attack")    target->attackSec = std::max (0.0f, (float) std::atof (v.c_str()));
        else if (k == "ampeg_release")   target->releaseSec = std::max (0.0f, (float) std::atof (v.c_str()));
    };

    // Process line by line so `//` comments and `sample=file with spaces.wav` parse cleanly.
    std::size_t linePos = 0;
    while (linePos < text.size())
    {
        std::size_t nl = text.find ('\n', linePos);
        std::string line = text.substr (linePos, nl == std::string::npos ? std::string::npos : nl - linePos);
        linePos = (nl == std::string::npos) ? text.size() : nl + 1;

        const std::size_t cmt = line.find ("//");
        if (cmt != std::string::npos)
            line.resize (cmt);
        line = sfz_detail::trim (line);
        if (line.empty())
            continue;

        // Parse headers <...> and key=value pairs along the line.
        std::size_t i = 0;
        while (i < line.size())
        {
            while (i < line.size() && std::isspace ((unsigned char) line[i])) ++i;
            if (i >= line.size()) break;

            if (line[i] == '<')
            {
                const std::size_t close = line.find ('>', i + 1);
                if (close == std::string::npos) break;
                const std::string hdr = sfz_detail::toLower (line.substr (i + 1, close - i - 1));
                i = close + 1;
                if (hdr == "control")     { flushRegion(); sec = Sec::Control; }
                else if (hdr == "global") { flushRegion(); sec = Sec::Global; globalReg = {}; }
                else if (hdr == "group")  { flushRegion(); sec = Sec::Group;  groupReg = globalReg; }
                else if (hdr == "region") { flushRegion(); sec = Sec::Region; curReg = groupReg; inRegion = true; }
                continue;
            }

            const std::size_t eq = line.find ('=', i);
            if (eq == std::string::npos) break;
            const std::string key = line.substr (i, eq - i);
            const std::string keyLo = sfz_detail::toLower (sfz_detail::trim (key));
            std::size_t valStart = eq + 1;
            std::size_t valEnd = line.size();

            if (keyLo == "sample" || keyLo == "default_path")
            {
                // Filenames may contain spaces: stop at next `<header>` or next ` opcode=` token.
                std::size_t scan = valStart;
                while (scan < line.size())
                {
                    if (line[scan] == '<') { valEnd = scan; break; }
                    if (std::isspace ((unsigned char) line[scan]))
                    {
                        std::size_t tokStart = scan;
                        while (tokStart < line.size() && std::isspace ((unsigned char) line[tokStart])) ++tokStart;
                        std::size_t nextEq = line.find ('=', tokStart);
                        std::size_t nextSp = line.find_first_of (" \t\r", tokStart);
                        if (nextEq != std::string::npos && (nextSp == std::string::npos || nextEq < nextSp))
                        {
                            valEnd = scan;
                            break;
                        }
                    }
                    ++scan;
                }
            }
            else
            {
                std::size_t sp = line.find_first_of (" \t\r<", valStart);
                if (sp != std::string::npos) valEnd = sp;
            }
            applyOpcode (key, line.substr (valStart, valEnd - valStart));
            i = valEnd;
        }
    }
    flushRegion();
    return out;
}
} // namespace ttmix::sampler
