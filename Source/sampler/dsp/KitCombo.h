#pragma once

// "Xao kit": a bank of percussion that works as one kit. Each pad has a role (kick, 808, snare...),
// the sounds are drawn several times and the combination that clashes least is kept; levels are set
// by role, the 808 follows the song's key and the kick is tuned to it.
// Offline, on the message thread. Never on the audio thread.

#include "SampleTags.h"
#include "SoundClass.h"

#include <array>
#include <cstdint>
#include <vector>

namespace ttmix::sampler
{
constexpr int comboPads = 16;

// The role of pad 1..16 (pad 1 = bottom left): kicks and 808s at the bottom, then backbeat, hats,
// and the extras at the top. No vocals: those are not part of a percussion kit.
inline const std::array<Tag, comboPads>& comboLayout()
{
    static const std::array<Tag, comboPads> layout {
        Tag::Kick, Tag::Kick, Tag::Bass808, Tag::Bass808,
        Tag::Snare, Tag::Clap, Tag::Snare, Tag::Perc,
        Tag::Hat, Tag::Hat, Tag::OpenHat, Tag::Perc,
        Tag::Cymbal, Tag::Perc, Tag::Fx, Tag::Perc
    };
    return layout;
}

// The tags a percussion kit draws from.
constexpr bool isComboTag (Tag t) noexcept
{
    return isDrum (t) || t == Tag::Bass808 || t == Tag::Fx;
}

struct ComboCandidate
{
    int id = 0;                  // the caller's index of the sound
    Tag tag = Tag::Other;
    int pack = 0;                // folder the sound comes from
    float levelDb = -120.0f;     // -120 = not measured
    float note = -1.0f;          // MIDI note of a pitched sound, -1 = none
    std::array<float, numBands> bands {};

    bool measured() const noexcept { return levelDb > -119.0f; }
};

struct ComboPick
{
    int id = -1;                 // -1 = nothing found for this pad
    float gainDb = 0.0f;         // level of the role (0 when the sound was not measured)
    float tuneSemis = 0.0f;      // kick: moved onto the 808's note
};

struct ComboOptions
{
    int tries = 20;              // combinations drawn, the best kept
    int songKey = -1;            // pitch class of the song, -1 = none
    bool songMinor = false;
    uint32_t seed = 1;
};

// Level a role should have (RMS of its first 300 ms, dB).
float comboTargetDb (Tag role) noexcept;

// How much the sounds clash (lower is better). picks[i] indexes pool, -1 = none.
float comboScore (const std::vector<ComboCandidate>& pool, const std::array<int, comboPads>& picks,
                  const ComboOptions&);

// fixed[i] >= 0: the pad keeps that candidate id (a locked pad). The result is empty (all -1)
// for roles the pool cannot fill, even from a close kind (a clap for a snare).
std::array<ComboPick, comboPads> buildCombo (const std::vector<ComboCandidate>& pool,
                                             const std::array<int, comboPads>& fixed,
                                             const ComboOptions&);

// Auto-Phase Align for Kick + 808: measures low-passed (< 130 Hz) sub-bass correlation over the
// first 35 ms. Returns true when inverting the 808 polarity removes destructive low-end cancellation.
bool detectKick808PhaseConflict (const float* kick, int64_t kickLen, double kickSr,
                                 const float* bass, int64_t bassLen, double bassSr) noexcept;
} // namespace ttmix::sampler
