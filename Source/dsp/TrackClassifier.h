#pragma once

// Smart DAW track classifier & canonical colour palette (Vietnamese + English).
// Header-only pure C++ (no JUCE dependency) so it runs in both the plugin and TTMixTests.

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <string>

namespace ttmix::dsp
{
enum class BusGroup : int
{
    Vocal = 0,
    Drums = 1,
    Bass  = 2,
    Music = 3,
    Fx    = 4,
    None  = 5,
    Count = 5 // number of controllable virtual buses (Vocal..Fx)
};

struct TrackClass
{
    bool matched = false;
    int role = 0;       // 0=Vocal, 1=Instrument, 2=Bus, 3=Master
    int instrument = 0; // 0..16 matching MixRules::instrumentNames()
    BusGroup bus = BusGroup::None;
    uint32_t colourArgb = 0xfff59e28u;
};

inline const char* busGroupName (BusGroup g) noexcept
{
    switch (g)
    {
        case BusGroup::Vocal: return "VOCAL";
        case BusGroup::Drums: return "DRUMS";
        case BusGroup::Bass:  return "BASS";
        case BusGroup::Music: return "MUSIC";
        case BusGroup::Fx:    return "FX";
        case BusGroup::None:
        default:              return "NONE";
    }
}

inline uint32_t busGroupColourArgb (BusGroup g) noexcept
{
    switch (g)
    {
        case BusGroup::Vocal: return 0xfff59e28u; // Brass Gold
        case BusGroup::Drums: return 0xfff97316u; // Flame Orange
        case BusGroup::Bass:  return 0xffa855f7u; // Deep Violet
        case BusGroup::Music: return 0xff14b8a6u; // Jade Teal
        case BusGroup::Fx:    return 0xff38bdf8u; // Electric Cyan
        case BusGroup::None:
        default:              return 0xff94a3b8u; // Steel Grey
    }
}

inline BusGroup defaultBusForRole (int role, int instrument) noexcept
{
    if (role == 0) return BusGroup::Vocal;
    if (role == 2 || role == 3) return BusGroup::None; // real DAW Bus / Master stays independent
    if (instrument >= 1 && instrument <= 4) return BusGroup::Drums;
    if (instrument == 5 || instrument == 6) return BusGroup::Bass;
    if (instrument == 16) return BusGroup::Fx;
    return BusGroup::Music;
}

inline uint32_t colourForRoleAndBus (int role, int instrument, BusGroup bus) noexcept
{
    if (bus != BusGroup::None)
        return busGroupColourArgb (bus);
    if (role == 2) return 0xffeab308u; // Bus Amber
    if (role == 3) return 0xff22c55eu; // Master Emerald
    return busGroupColourArgb (defaultBusForRole (role, instrument));
}

// Lowercases ASCII and folds common Vietnamese UTF-8 characters to ASCII for robust matching.
inline std::string normalizeTrackName (const std::string& raw)
{
    std::string s = raw;
    // Fold UTF-8 Vietnamese accents & d-stroke before ASCII lowercasing
    auto replaceAll = [&] (const char* from, const char* to) {
        std::size_t pos = 0;
        const std::size_t flen = std::char_traits<char>::length (from);
        const std::size_t tlen = std::char_traits<char>::length (to);
        while ((pos = s.find (from, pos)) != std::string::npos)
        {
            s.replace (pos, flen, to);
            pos += tlen;
        }
    };
    for (auto* a : { "\xc3\xa0","\xc3\xa1","\xc3\xa2","\xc3\xa3","\xe1\xba\xa1","\xe1\xba\xa3","\xc4\x83","\xe1\xba\xa5","\xe1\xba\xa7","\xe1\xba\xa9","\xe1\xba\xab","\xe1\xba\xad","\xe1\xba\xaf","\xe1\xba\xb1","\xe1\xba\xb3","\xe1\xba\xb5","\xe1\xba\xb7",
                     "\xc3\x80","\xc3\x81","\xc3\x82","\xc3\x83","\xe1\xba\xa0","\xe1\xba\xa2","\xc4\x82","\xe1\xba\xa4","\xe1\xba\xa6","\xe1\xba\xa8","\xe1\xba\xaa","\xe1\xba\xac","\xe1\xba\xae","\xe1\xba\xb0","\xe1\xba\xb2","\xe1\xba\xb4","\xe1\xba\xb6" })
        replaceAll (a, "a");
    for (auto* e : { "\xc3\xa8","\xc3\xa9","\xc3\xaa","\xe1\xba\xb9","\xe1\xba\xbb","\xe1\xba\xbd","\xe1\xba\xbf","\xe1\xbb\x81","\xe1\xbb\x83","\xe1\xbb\x85","\xe1\xbb\x87",
                     "\xc3\x88","\xc3\x89","\xc3\x8a","\xe1\xba\xb8","\xe1\xba\xba","\xe1\xba\xbc","\xe1\xba\xbe","\xe1\xbb\x80","\xe1\xbb\x82","\xe1\xbb\x84","\xe1\xbb\x86" })
        replaceAll (e, "e");
    for (auto* i : { "\xc3\xac","\xc3\xad","\xc4\xa9","\xe1\xbb\x89","\xe1\xbb\x8b","\xc3\x8c","\xc3\x8d","\xc4\xa8","\xe1\xbb\x88","\xe1\xbb\x8a" })
        replaceAll (i, "i");
    for (auto* o : { "\xc3\xb2","\xc3\xb3","\xc3\xb4","\xc3\xb5","\xe1\xbb\x8d","\xe1\xbb\x8f","\xc6\xa1","\xe1\xbb\x91","\xe1\xbb\x93","\xe1\xbb\x95","\xe1\xbb\x97","\xe1\xbb\x99","\xe1\xbb\x9b","\xe1\xbb\x9d","\xe1\xbb\x9f","\xe1\xbb\xa1","\xe1\xbb\xa3",
                     "\xc3\x92","\xc3\x93","\xc3\x94","\xc3\x95","\xe1\xbb\x8c","\xe1\xbb\x8e","\xc6\xa0","\xe1\xbb\x90","\xe1\xbb\x92","\xe1\xbb\x94","\xe1\xbb\x96","\xe1\xbb\x98","\xe1\xbb\x9a","\xe1\xbb\x9c","\xe1\xbb\x9e","\xe1\xbb\xa0","\xe1\xbb\xa2" })
        replaceAll (o, "o");
    for (auto* u : { "\xc3\xb9","\xc3\xba","\xc5\xa9","\xe1\xbb\xa5","\xe1\xbb\xa7","\xc6\xb0","\xe1\xbb\xa9","\xe1\xbb\xab","\xe1\xbb\xad","\xe1\xbb\xaf","\xe1\xbb\xb1",
                     "\xc3\x99","\xc3\x9a","\xc5\xa8","\xe1\xbb\xa4","\xe1\xbb\xa6","\xc6\xaf","\xe1\xbb\xa8","\xe1\xbb\xaa","\xe1\xbb\xac","\xe1\xbb\xae","\xe1\xbb\xb0" })
        replaceAll (u, "u");
    for (auto* y : { "\xc3\xbd","\xe1\xbb\xb3","\xe1\xbb\xb5","\xe1\xbb\xb7","\xe1\xbb\xb9","\xc3\x9d","\xe1\xbb\xb2","\xe1\xbb\xb4","\xe1\xbb\xb6","\xe1\xbb\xb8" })
        replaceAll (y, "y");
    replaceAll ("\xc4\x91", "d");
    replaceAll ("\xc4\x90", "d");

    for (char& c : s)
        c = (char) std::tolower ((unsigned char) c);
    return s;
}

inline TrackClass classifyTrackName (const std::string& rawName)
{
    TrackClass out;
    const std::string n = normalizeTrackName (rawName);
    if (n.empty())
        return out;

    auto has = [&] (std::initializer_list<const char*> keys) {
        for (auto* k : keys)
            if (n.find (k) != std::string::npos)
                return true;
        return false;
    };

    // Master & real Bus first
    if (has ({ "master", "2bus", "2-bus", "mixbus", "mix bus", "main out" }))
    {
        out.matched = true;
        out.role = 3;
        out.bus = BusGroup::None;
        out.colourArgb = colourForRoleAndBus (3, 0, BusGroup::None);
        return out;
    }
    if (has ({ "bus", "group", "stem", "submix" }))
    {
        out.matched = true;
        out.role = 2;
        out.bus = BusGroup::None;
        out.colourArgb = colourForRoleAndBus (2, 0, BusGroup::None);
        return out;
    }

    // Vocal
    if (has ({ "vocal", "vox", "giong", "rap", "hook", "chorus", "adlib", "backing", "choir", "hat chinh", "lead vox", "ca si" }))
    {
        out.matched = true;
        out.role = 0;
        out.bus = BusGroup::Vocal;
        out.colourArgb = busGroupColourArgb (BusGroup::Vocal);
        return out;
    }

    // Bass / 808
    if (has ({ "808" }))
    {
        out.matched = true; out.role = 1; out.instrument = 5; out.bus = BusGroup::Bass;
        out.colourArgb = busGroupColourArgb (BusGroup::Bass);
        return out;
    }
    if (has ({ "bass", "sub", "reese" }))
    {
        out.matched = true; out.role = 1; out.instrument = 6; out.bus = BusGroup::Bass;
        out.colourArgb = busGroupColourArgb (BusGroup::Bass);
        return out;
    }

    // Drums
    if (has ({ "kick", "bd ", "bd_", "trong cai" }))
    {
        out.matched = true; out.role = 1; out.instrument = 1; out.bus = BusGroup::Drums;
        out.colourArgb = busGroupColourArgb (BusGroup::Drums);
        return out;
    }
    if (has ({ "snare", "clap", "rim", "sd " }))
    {
        out.matched = true; out.role = 1; out.instrument = 2; out.bus = BusGroup::Drums;
        out.colourArgb = busGroupColourArgb (BusGroup::Drums);
        return out;
    }
    if (has ({ "hat", "hihat", "hh", "cymbal", "crash", "ride", "oh", "overhead" }))
    {
        out.matched = true; out.role = 1; out.instrument = 3; out.bus = BusGroup::Drums;
        out.colourArgb = busGroupColourArgb (BusGroup::Drums);
        return out;
    }
    if (has ({ "perc", "tom", "shaker", "conga", "bongo", "drum", "trong" }))
    {
        out.matched = true; out.role = 1; out.instrument = 4; out.bus = BusGroup::Drums;
        out.colourArgb = busGroupColourArgb (BusGroup::Drums);
        return out;
    }

    // Vietnamese folk & woodwinds
    if (has ({ "sao", "flute", "dizi", "xiao", "tieu", "woodwind", "oboe", "clarinet" }))
    {
        out.matched = true; out.role = 1; out.instrument = 14; out.bus = BusGroup::Music;
        out.colourArgb = busGroupColourArgb (BusGroup::Music);
        return out;
    }
    if (has ({ "nhi", "dan co", "erhu", "tranh", "bau", "nguyet", "ty ba", "dan da", "dan toc", "dan gian", "folk", "guzheng", "pipa", "koto" }))
    {
        out.matched = true; out.role = 1; out.instrument = 15; out.bus = BusGroup::Music;
        out.colourArgb = busGroupColourArgb (BusGroup::Music);
        return out;
    }

    // Western melodic instruments
    if (has ({ "acoustic", "nylon", "guitar moc", "gt moc" }))
    {
        out.matched = true; out.role = 1; out.instrument = 8; out.bus = BusGroup::Music;
        out.colourArgb = busGroupColourArgb (BusGroup::Music);
        return out;
    }
    if (has ({ "guitar", "gtr", "elec gt", "riff" }))
    {
        out.matched = true; out.role = 1; out.instrument = 7; out.bus = BusGroup::Music;
        out.colourArgb = busGroupColourArgb (BusGroup::Music);
        return out;
    }
    if (has ({ "piano", "key", "rhodes", "ep ", "organ", "clav", "chord" }))
    {
        out.matched = true; out.role = 1; out.instrument = 9; out.bus = BusGroup::Music;
        out.colourArgb = busGroupColourArgb (BusGroup::Music);
        return out;
    }
    if (has ({ "pad", "atmo", "ambient", "drone" }))
    {
        out.matched = true; out.role = 1; out.instrument = 11; out.bus = BusGroup::Music;
        out.colourArgb = busGroupColourArgb (BusGroup::Music);
        return out;
    }
    if (has ({ "string", "violin", "cello", "viola", "orch", "dan day" }))
    {
        out.matched = true; out.role = 1; out.instrument = 12; out.bus = BusGroup::Music;
        out.colourArgb = busGroupColourArgb (BusGroup::Music);
        return out;
    }
    if (has ({ "brass", "trumpet", "sax", "horn", "trombone", "ken dong" }))
    {
        out.matched = true; out.role = 1; out.instrument = 13; out.bus = BusGroup::Music;
        out.colourArgb = busGroupColourArgb (BusGroup::Music);
        return out;
    }
    if (has ({ "synth", "lead", "arp", "pluck", "bell", "melody", "beat", "inst", "music", "nhac" }))
    {
        out.matched = true; out.role = 1; out.instrument = 10; out.bus = BusGroup::Music;
        out.colourArgb = busGroupColourArgb (BusGroup::Music);
        return out;
    }

    // FX / SFX
    if (has ({ "fx", "sfx", "riser", "sweep", "impact", "noise", "foley", "reverb", "delay", "sample" }))
    {
        out.matched = true; out.role = 1; out.instrument = 16; out.bus = BusGroup::Fx;
        out.colourArgb = busGroupColourArgb (BusGroup::Fx);
        return out;
    }

    return out;
}
} // namespace ttmix::dsp
