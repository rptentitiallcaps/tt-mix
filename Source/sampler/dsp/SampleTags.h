#pragma once

// Guesses what a sample is from its path (folder and file names). Phase 1 uses names only;
// sound analysis comes with the full library (phase 5). Input must already be lower-case UTF-8.

#include <array>
#include <string>
#include <string_view>

namespace ttmix::sampler
{
enum class Tag : int { Other, Kick, Bass808, Snare, Clap, Hat, OpenHat, Perc, Cymbal, Vox, Fx, Bass, Keys, Folk, NumTags };

constexpr int numTags = (int) Tag::NumTags;

// Short UI names (UTF-8), indexed by Tag.
inline const char* tagName (Tag t) noexcept
{
    static constexpr std::array<const char*, numTags> names {
        "KH\xc3\x81" "C", "KICK", "808", "SNARE", "CLAP", "HAT", "OPEN HAT", "PERC", "CYMBAL", "VOX", "FX", "BASS", "KEYS",
        "D\xc3\x82" "N GIAN"
    };
    return names[(size_t) t];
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
        if (has (n, "piano") || has (n, "keys") || has (n, "rhodes") || has (n, "organ") || has (n, "bell") || has (n, "pluck")
            || has (n, "synth") || has (n, "chord") || hasWord (n, "pad") || has (n, "lead") || has (n, "guitar")
            || has (n, "string") || has (n, "flute") || has (n, "brass") || has (n, "horn") || has (n, "sax"))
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
