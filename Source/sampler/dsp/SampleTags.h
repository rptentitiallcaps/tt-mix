#pragma once

// What a sample is: from its path (folder and file names, input lower-case UTF-8), and from the
// sound itself (SoundClass.h) when the name says nothing or says something the sound is clearly not.
// Tags are stored in kits and caches by number: append new ones, never renumber.

#include <array>
#include <string>
#include <string_view>

namespace ttmix::sampler
{
enum class Tag : int { Other, Kick, Bass808, Snare, Clap, Hat, OpenHat, Perc, Cymbal, Vox, Fx, Bass, Keys, Folk,
                       Piano, Guitar, Strings, Wind, Synth, Atmos, Pluck, Bell, NumTags };

constexpr int numTags = (int) Tag::NumTags;

// Short UI names (UTF-8), indexed by Tag.
inline const char* tagName (Tag t) noexcept
{
    static constexpr std::array<const char*, numTags> names {
        "KH\xc3\x81" "C", "KICK", "808", "SNARE", "CLAP", "HAT", "OPEN HAT", "PERC", "CYMBAL", "VOX", "FX", "BASS", "KEYS",
        "D\xc3\x82" "N GIAN", "PIANO", "GUITAR", "D\xc3\x82Y", "K\xc3\x88N S\xc3\x81O", "SYNTH", "N\xe1\xbb\x80N", "PLUCK",
        "CHU\xc3\x94NG"
    };
    return names[(size_t) t];
}

// Drums: hits without a key.
constexpr bool isDrum (Tag t) noexcept
{
    return t == Tag::Kick || t == Tag::Snare || t == Tag::Clap || t == Tag::Hat || t == Tag::OpenHat || t == Tag::Perc
           || t == Tag::Cymbal;
}

// Instruments played in a key (pads of a NHAC CU bank, the keys).
constexpr bool isInstrument (Tag t) noexcept
{
    return t == Tag::Keys || t == Tag::Folk || t == Tag::Piano || t == Tag::Guitar || t == Tag::Strings || t == Tag::Wind
           || t == Tag::Synth || t == Tag::Atmos || t == Tag::Pluck || t == Tag::Bell;
}

// Sounds with a pitch that follows the song's key.
constexpr bool isPitched (Tag t) noexcept
{
    return isInstrument (t) || t == Tag::Bass808 || t == Tag::Bass || t == Tag::Vox;
}

// Two tags that can stand in for each other when a kit asks for one the packs do not have.
constexpr bool sameGroup (Tag a, Tag b) noexcept
{
    if (a == b)
        return true;
    if (isInstrument (a) && isInstrument (b))
        return true;
    if ((a == Tag::Bass808 || a == Tag::Bass) && (b == Tag::Bass808 || b == Tag::Bass))
        return true;
    if ((a == Tag::Snare || a == Tag::Clap) && (b == Tag::Snare || b == Tag::Clap))
        return true;
    if ((a == Tag::Hat || a == Tag::OpenHat || a == Tag::Cymbal) && (b == Tag::Hat || b == Tag::OpenHat || b == Tag::Cymbal))
        return true;
    return false;
}

namespace detail
{
    inline bool has (std::string_view s, std::string_view word) noexcept { return s.find (word) != std::string_view::npos; }

    // A word that stands on its own (not inside a longer word): "hat" in "hi hat" but not in "what".
    inline bool hasWord (std::string_view s, std::string_view word) noexcept
    {
        auto isAlnum = [] (char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'); };
        for (size_t at = s.find (word); at != std::string_view::npos; at = s.find (word, at + 1))
        {
            const bool leftOk = at == 0 || ! isAlnum (s[at - 1]);
            const size_t end = at + word.size();
            const bool rightOk = end >= s.size() || ! isAlnum (s[end]);
            if (leftOk && rightOk)
                return true;
        }
        return false;
    }

    inline Tag fromName (std::string_view n) noexcept
    {
        if (has (n, "open hat") || has (n, "openhat") || has (n, "open_hat") || has (n, "open-hat") || hasWord (n, "oh")
            || has (n, "ohat"))
            return Tag::OpenHat;
        if (has (n, "808"))
            return Tag::Bass808;
        if (has (n, "kick") || hasWord (n, "kik") || hasWord (n, "bd") || has (n, "bassdrum") || has (n, "bass drum"))
            return Tag::Kick;
        if (has (n, "snare") || hasWord (n, "sd") || hasWord (n, "snr"))
            return Tag::Snare;
        if (has (n, "clap") || hasWord (n, "clp"))
            return Tag::Clap;
        if (has (n, "hihat") || has (n, "hi hat") || has (n, "hi-hat") || has (n, "hi_hat") || hasWord (n, "hat")
            || hasWord (n, "hats") || hasWord (n, "hh") || hasWord (n, "ch"))
            return Tag::Hat;
        if (has (n, "crash") || has (n, "ride") || has (n, "cymbal") || has (n, "splash"))
            return Tag::Cymbal;
        if (has (n, "dan bau") || has (n, "danbau") || has (n, "\xc4\x91\xc3\xa0n b\xe1\xba\xa7u") || has (n, "dan tranh")
            || has (n, "\xc4\x91\xc3\xa0n tranh") || has (n, "sao truc") || has (n, "s\xc3\xa1o tr\xc3\xba" "c")
            || has (n, "dan nguyet") || has (n, "dan nhi") || has (n, "trong com") || has (n, "tr\xe1\xbb\x91ng c\xc6\xa1m")
            || has (n, "k'ni") || has (n, "t'rung") || has (n, "dan da") || has (n, "dan day") || has (n, "vietnam")
            || has (n, "d\xc3\xa2n gian") || has (n, "dan gian") || has (n, "folk"))
            return Tag::Folk;
        if (has (n, "rim") || has (n, "perc") || has (n, "tom") || has (n, "shaker") || has (n, "conga") || has (n, "bongo")
            || has (n, "tamb") || has (n, "cowbell") || has (n, "clave") || has (n, "snap") || has (n, "block"))
            return Tag::Perc;
        if (has (n, "vox") || has (n, "vocal") || has (n, "voice") || has (n, "chant") || has (n, "adlib") || has (n, "choir"))
            return Tag::Vox;
        if (has (n, "riser") || has (n, "impact") || has (n, "sweep") || hasWord (n, "fx") || has (n, "noise")
            || has (n, "uplifter") || has (n, "downlifter") || has (n, "whoosh") || has (n, "texture") || has (n, "foley"))
            return Tag::Fx;
        if (has (n, "bass") || hasWord (n, "sub") || has (n, "reese"))
            return Tag::Bass;
        if (has (n, "piano"))
            return Tag::Piano;
        if (has (n, "guitar") || has (n, "gtr") || has (n, "acoustic") || has (n, "strum"))
            return Tag::Guitar;
        if (has (n, "string") || has (n, "violin") || has (n, "viola") || has (n, "cello") || has (n, "orchestra")
            || has (n, "pizz"))
            return Tag::Strings;
        if (has (n, "flute") || has (n, "brass") || has (n, "horn") || has (n, "sax") || has (n, "trumpet")
            || has (n, "trombone") || has (n, "clarinet") || has (n, "oboe") || has (n, "woodwind"))
            return Tag::Wind;
        if (has (n, "bell") || has (n, "chime") || has (n, "glock") || has (n, "marimba") || has (n, "vibraphone")
            || has (n, "celesta") || has (n, "music box") || has (n, "kalimba"))
            return Tag::Bell;
        if (has (n, "pluck") || hasWord (n, "harp") || has (n, "koto"))
            return Tag::Pluck;
        if (hasWord (n, "pad") || hasWord (n, "pads") || has (n, "atmos") || has (n, "drone") || has (n, "ambient"))
            return Tag::Atmos;
        if (has (n, "synth") || has (n, "lead") || has (n, "saw") || hasWord (n, "arp"))
            return Tag::Synth;
        if (has (n, "keys") || has (n, "rhodes") || has (n, "organ") || has (n, "chord") || hasWord (n, "ep")
            || has (n, "wurli") || has (n, "clav"))
            return Tag::Keys;
        return Tag::Other;
    }
} // namespace detail

// fileName: the file's name without extension. folders: its folder path inside the pack.
// The file name decides first; the folder name is the fallback ("Kicks/001.wav").
inline Tag guessTag (std::string_view fileName, std::string_view folders) noexcept
{
    const Tag t = detail::fromName (fileName);
    return t != Tag::Other ? t : detail::fromName (folders);
}

// A sound the analysis says is a loop: it has a tempo and is at least one bar (4 beats) long.
// A held chord of 2 s has a tempo too, but is a one-shot.
inline bool soundsLikeLoop (double bpm, double seconds) noexcept
{
    return bpm > 0.0 && seconds >= 1.5 && seconds * bpm / 60.0 >= 4.0;
}

// Loops: the name says loop, or carries a tempo ("92 bpm", "140bpm").
inline bool looksLikeLoop (std::string_view fileName, std::string_view folders) noexcept
{
    if (detail::has (fileName, "loop") || detail::has (folders, "loop"))
        return true;
    for (size_t at = fileName.find ("bpm"); at != std::string_view::npos; at = fileName.find ("bpm", at + 1))
    {
        size_t i = at;
        while (i > 0 && fileName[i - 1] == ' ')
            --i;
        int digits = 0;
        while (i > 0 && fileName[i - 1] >= '0' && fileName[i - 1] <= '9')
        {
            --i;
            ++digits;
        }
        if (digits >= 2)
            return true;
    }
    return false;
}
} // namespace ttmix::sampler
