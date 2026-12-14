#pragma once

// Genre presets for Bep Anh Trung 2 (9 genres): pad roles, levels, chokes, multi-out routing
// (Out 2..8 matching the 8-track FL Studio template), scale/tonic defaults, pad FX hints,
// tempo/swing/note-repeat defaults, and original starter patterns (16/32 steps).
// Pure DSP/data layer: zero UI headers.

#include "Kit.h"
#include "NoteRepeat.h"
#include "SampleTags.h"
#include "Scales.h"

#include <array>
#include <string_view>
#include <vector>

namespace ttmix::sampler
{
enum class GenreId : int
{
    Trap = 0,
    Rage,
    Cinematic,
    BoomBap,
    LoFi,
    House,
    UkGarage,
    RockIndie,
    DanGian,
    Pop,
    Vinahouse,
    Drill,
    RnBAfrobeat,
    BalladAcoustic,
    Phonk,
    Bolero,
    NumGenres
};

constexpr int numGenres = (int) GenreId::NumGenres;

// Standard 8-track multi-out routing (output index in PadSettings::output: 0 = Main, 1..7 = Out 2..8):
//   0 = Out 1 (BAT2 MAIN)
//   1 = Out 2 (KICK)
//   2 = Out 3 (808 / BASS)
//   3 = Out 4 (SNARE / CLAP)
//   4 = Out 5 (HAT)
//   5 = Out 6 (PERC / CYMBAL / FX)
//   6 = Out 7 (KEYS / INSTRUMENTS)
//   7 = Out 8 (VOX / CHOP)
constexpr int defaultOutputForTag (Tag t) noexcept
{
    if (t == Tag::Kick)
        return 1;
    if (t == Tag::Bass808 || t == Tag::Bass)
        return 2;
    if (t == Tag::Snare || t == Tag::Clap)
        return 3;
    if (t == Tag::Hat || t == Tag::OpenHat)
        return 4;
    if (t == Tag::Perc || t == Tag::Cymbal || t == Tag::Fx)
        return 5;
    if (isInstrument (t))
        return 6;
    if (t == Tag::Vox)
        return 7;
    return 0;
}

struct GenrePadRole
{
    Tag tag = Tag::Other;
    float gainDb = 0.0f;                      // -18..6 dB
    int choke = 0;                            // 0..8
    bool mono = false;
    bool oneShot = true;
    float releaseMs = 80.0f;                  // 5..5000 ms
    int output = 0;                           // 0..7 (Main or Out 2..8)
    std::array<const char*, 2> fxHints { "", "" }; // valid padFxKeys() or ""
    float sendA = 0.0f;                       // 0..1 (reverb)
    float sendB = 0.0f;                       // 0..1 (delay)
};

struct PatternPadHit
{
    int pad = 0;       // 0..15 (bank pad index)
    int step = 0;      // 0..steps-1
    int velocity = 100; // 1..127
};

struct PatternKeyNote
{
    int step = 0;         // 0..steps-1
    int lengthSteps = 2;  // 1..steps
    int degree = 0;       // semitone offset relative to genre tonic (quantized to scale at playback)
    int octave = 4;       // MIDI octave (C4 = 60)
    int velocity = 96;    // 1..127
};

struct GenrePattern
{
    const char* name = ""; // UTF-8 short label
    int steps = 16;        // 16 or 32
    std::vector<PatternPadHit> hits;
    std::vector<PatternKeyNote> keyNotes;
};

struct GenrePreset
{
    GenreId id = GenreId::Trap;
    const char* slug = ""; // stable ASCII identifier
    const char* name = ""; // UTF-8 display name
    int family = 0;        // 0..4 UI colour family

    float bpm = 120.0f;              // 60..200
    float swing = 0.0f;              // 0..0.75
    int repeatStep = NoteRepeat::defaultStep; // 0..NoteRepeat::numSteps-1

    Scale scale = Scale::Minor;
    int defaultTonic = 0;            // 0..11 (C=0 .. B=11)
    bool isMinor = true;

    Tag keysTag = Tag::Keys;         // preferred sound tag for PHIM
    int keysOutput = 6;              // Out 7 (KEYS)

    std::array<GenrePadRole, padsPerBank> pads {};
    std::vector<GenrePattern> patterns;
};

// All 9 genres in canonical display order.
const std::vector<GenrePreset>& genrePresets();

// Direct lookup by enum or stable slug.
const GenrePreset& genrePreset (GenreId id);
const GenrePreset* findGenreBySlug (std::string_view slug) noexcept;

// Builds PadSettings for a pad in the given genre. When splitOutputs is true, assigns Out 2..8
// (pad role output); otherwise leaves output = 0 (Main).
PadSettings padSettingsForGenre (const GenrePreset& g, int padIndex, bool splitOutputs) noexcept;
} // namespace ttmix::sampler
