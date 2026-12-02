#pragma once

// Dan duong of Bep Anh Trung 2: checks the pads of a bank and proposes one fix each.
//  - clip: the pad goes over 0 dBFS with its gain
//  - level: much louder or quieter than the bank (per kind of sound)
//  - off key: a pitched one-shot (808, bass, keys...) plays a note outside the song's key
//  - silence: the sample starts with silence (late hits)
//  - choke: a closed hat and an open hat that do not cut each other
// Pure functions on numbers measured by the caller: testable, no files.

#include "SampleTags.h"

#include <array>
#include <vector>

namespace ttmix::sampler
{
struct GuidePad
{
    bool used = false;
    Tag tag = Tag::Other;
    bool loop = false;
    float peak = 0.0f;        // of the sample, linear
    float rmsDb = -100.0f;    // loudest 50 ms of the sample
    float gainDb = 0.0f;
    float tune = 0.0f;        // semitones
    float note = -1.0f;       // detected MIDI note, -1 = none
    bool followKey = false;
    float start = 0.0f;       // fraction of the sample
    float soundStart = 0.0f;  // fraction where the sound begins (first frame above -50 dBFS)
    double seconds = 0.0;
    int choke = 0;
};

enum class GuideKind : int { Clip = 0, Level, OffKey, Silence, Choke };

struct GuideIssue
{
    GuideKind kind = GuideKind::Clip;
    int pad = 0;          // index in the array given
    float amount = 0.0f;  // dB over / louder (+) or quieter (-) / semitones off / seconds of silence
    float fix = 0.0f;     // new gainDb / new tune / new start / new choke group
};

// songKey < 0: no key (off-key is not checked). minor: song in minor.
std::vector<GuideIssue> checkBank (const std::array<GuidePad, 16>& pads, int songKey, bool songMinor);
} // namespace ttmix::sampler
