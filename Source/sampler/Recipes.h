#pragma once

// "Nau nhanh" (quick cook) recipes: for each style, what goes on the 16 pads of a bank and how each pad is
// set up. Picks come from the user's own pack folders.

#include "dsp/Kit.h"
#include "dsp/Stretch.h"
#include "dsp/SampleTags.h"

#include <array>

namespace ttmix::sampler
{
struct Recipe
{
    const char* name;                 // UTF-8, shown on the card
    int family;                       // ui::Family index for the card colour
    std::array<Tag, padsPerBank> tags; // pad 1..16 (pad 1 = bottom left)
};

inline const std::array<Recipe, 6>& recipes()
{
    using T = Tag;
    static const std::array<Recipe, 6> r { {
        { "TRAP \xc4\x90\xc3\x8aM", 4,
          { T::Kick, T::Bass808, T::Snare, T::Clap, T::Hat, T::OpenHat, T::Perc, T::Perc,
            T::Vox, T::Vox, T::Keys, T::Keys, T::Fx, T::Fx, T::Cymbal, T::Bass808 } },
        { "SOUL CHOP", 1,
          { T::Kick, T::Snare, T::Hat, T::OpenHat, T::Perc, T::Clap, T::Bass, T::Cymbal,
            T::Keys, T::Keys, T::Keys, T::Keys, T::Vox, T::Vox, T::Vox, T::Vox } },
        { "HOUSE", 2,
          { T::Kick, T::Clap, T::Hat, T::OpenHat, T::Snare, T::Perc, T::Perc, T::Cymbal,
            T::Bass, T::Bass, T::Keys, T::Keys, T::Vox, T::Vox, T::Fx, T::Fx } },
        { "ROCK", 0,
          { T::Kick, T::Snare, T::Hat, T::OpenHat, T::Cymbal, T::Cymbal, T::Perc, T::Perc,
            T::Bass, T::Keys, T::Keys, T::Keys, T::Vox, T::Vox, T::Fx, T::Fx } },
        { "D\xc3\x82N GIAN", 3,
          { T::Kick, T::Snare, T::Hat, T::Perc, T::Folk, T::Folk, T::Folk, T::Folk,
            T::Folk, T::Folk, T::Folk, T::Folk, T::Bass808, T::Vox, T::Fx, T::Perc } },
        // A bank of instruments (no drums): for the keys and melodies.
        { "NH\xe1\xba\xa0" "C C\xe1\xbb\xa4", 2,
          { T::Piano, T::Keys, T::Guitar, T::Pluck, T::Strings, T::Wind, T::Synth, T::Atmos,
            T::Bell, T::Folk, T::Bass, T::Bass808, T::Vox, T::Vox, T::Fx, T::Piano } },
    } };
    return r;
}

// How a pad is set up for a kind of sound.
inline PadSettings settingsForTag (Tag t)
{
    PadSettings p;
    if (t == Tag::Bass808 || t == Tag::Bass)
    {
        p.mono = true;
        p.oneShot = false;
        p.releaseMs = 120.0f;
    }
    else if (t == Tag::Hat || t == Tag::OpenHat)
    {
        p.choke = 1; // a closed hat cuts the open one
        p.gainDb = -3.0f;
    }
    else if (isInstrument (t) || t == Tag::Vox)
    {
        p.oneShot = false;
        p.releaseMs = 300.0f;
    }
    else if (t == Tag::Fx || t == Tag::Cymbal)
        p.gainDb = -4.0f;
    return p;
}

// A loop on a pad (Nau nhanh found no one-shot of that kind): held while the key is down, and
// following the song's tempo, so it fits the kit instead of playing at its own tempo.
inline void applyLoopSettings (PadSettings& p)
{
    p.oneShot = false;
    p.releaseMs = 120.0f;
    p.sync = true;
    p.stretch = (int) StretchMode::Tonal;
}
} // namespace ttmix::sampler
