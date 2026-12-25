#pragma once

// Scale lock & Smart Diatonic Chord Generator (Nhac Ly Co Ban 1 & 2).
// Indices 0..7 are permanent for saved-project compatibility.

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace ttmix::sampler
{
enum class Scale : int
{
    Off = 0,
    PentaNorth,    // 1: ngu cung Bac: C D F G A
    PentaMajor,    // 2: C D E G A
    PentaMinor,    // 3: C Eb F G Bb
    Major,         // 4: C D E F G A B
    Minor,         // 5: C D Eb F G Ab Bb
    PentaSouth,    // 6: ngu cung Nam / Ai: C D F G Bb
    PentaOan,      // 7: ngu cung Oan: C Eb F G Bb
    HarmonicMinor, // 8: C D Eb F G Ab B
    MelodicMinor,  // 9: C D Eb F G A B
    Dorian,        // 10: C D Eb F G A Bb
    Phrygian,      // 11: C Db Eb F G Ab Bb
    Lydian,        // 12: C D E F# G A B
    Mixolydian,    // 13: C D E F G A Bb
    Blues,         // 14: C Eb F F# G Bb
    Diminished,    // 15: C D Eb F F# Ab A B
    NumScales
};
constexpr int numScales = (int) Scale::NumScales;

// Bit n set = n semitones above the key is in the scale.
inline uint16_t scaleMask (int scale) noexcept
{
    constexpr std::array<uint16_t, numScales> masks {
        0x0fff,                                                                       // 0 Off
        (1 << 0) | (1 << 2) | (1 << 5) | (1 << 7) | (1 << 9),                         // 1 PentaNorth
        (1 << 0) | (1 << 2) | (1 << 4) | (1 << 7) | (1 << 9),                         // 2 PentaMajor
        (1 << 0) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 10),                        // 3 PentaMinor
        (1 << 0) | (1 << 2) | (1 << 4) | (1 << 5) | (1 << 7) | (1 << 9) | (1 << 11),  // 4 Major
        (1 << 0) | (1 << 2) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 8) | (1 << 10),  // 5 Minor
        (1 << 0) | (1 << 2) | (1 << 5) | (1 << 7) | (1 << 10),                        // 6 PentaSouth
        (1 << 0) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 10),                        // 7 PentaOan
        (1 << 0) | (1 << 2) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 8) | (1 << 11),  // 8 HarmonicMinor
        (1 << 0) | (1 << 2) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 9) | (1 << 11),  // 9 MelodicMinor
        (1 << 0) | (1 << 2) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 9) | (1 << 10),  // 10 Dorian
        (1 << 0) | (1 << 1) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 8) | (1 << 10),  // 11 Phrygian
        (1 << 0) | (1 << 2) | (1 << 4) | (1 << 6) | (1 << 7) | (1 << 9) | (1 << 11),  // 12 Lydian
        (1 << 0) | (1 << 2) | (1 << 4) | (1 << 5) | (1 << 7) | (1 << 9) | (1 << 10),  // 13 Mixolydian
        (1 << 0) | (1 << 3) | (1 << 5) | (1 << 6) | (1 << 7) | (1 << 10),             // 14 Blues
        (1 << 0) | (1 << 2) | (1 << 3) | (1 << 5) | (1 << 6) | (1 << 8) | (1 << 9) | (1 << 11), // 15 Diminished
    };
    return scale >= 0 && scale < numScales ? masks[(size_t) scale] : masks[0];
}

inline const char* scaleNameVi (int scale) noexcept
{
    static constexpr const char* names[numScales] = {
        "Tu do (Chromatic)", "Ngu cung Bac", "Ngu cung Truong", "Ngu cung Thu",
        "Truong (Major)", "Thu (Minor)", "Ngu cung Nam / Ai", "Ngu cung Oan",
        "Thu hoa am", "Thu giai dieu", "Dorian", "Phrygian",
        "Lydian", "Mixolydian", "Blues", "Diminished"
    };
    return scale >= 0 && scale < numScales ? names[scale] : names[0];
}

inline const char* noteNameShort (int pc) noexcept
{
    static constexpr const char* names[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return names[((pc % 12) + 12) % 12];
}

inline bool inScale (int note, int scale, int key) noexcept
{
    const int degree = ((note - key) % 12 + 12) % 12;
    return (scaleMask (scale) >> degree) & 1;
}

// Nearest note in the scale (ties go down), kept inside 0..127.
inline int quantizeToScale (int note, int scale, int key) noexcept
{
    for (int d = 0; d < 12; ++d)
    {
        if (note - d >= 0 && inScale (note - d, scale, key))
            return note - d;
        if (note + d <= 127 && inScale (note + d, scale, key))
            return note + d;
    }
    return note;
}

// Relative Major <-> Minor lookup (Nhac Ly Co Ban Ban 2, section 24).
inline bool relativeKeyScale (int key, int scale, int& outKey, int& outScale) noexcept
{
    key = ((key % 12) + 12) % 12;
    if (scale == (int) Scale::Major || scale == (int) Scale::PentaMajor)
    {
        outKey = (key + 9) % 12;
        outScale = (scale == (int) Scale::Major) ? (int) Scale::Minor : (int) Scale::PentaMinor;
        return true;
    }
    if (scale == (int) Scale::Minor || scale == (int) Scale::PentaMinor
        || scale == (int) Scale::HarmonicMinor || scale == (int) Scale::MelodicMinor
        || scale == (int) Scale::Blues || scale == (int) Scale::PentaOan)
    {
        outKey = (key + 3) % 12;
        outScale = (scale == (int) Scale::PentaMinor || scale == (int) Scale::PentaOan)
                       ? (int) Scale::PentaMajor : (int) Scale::Major;
        return true;
    }
    return false;
}

// Smart Diatonic Chord Generator (Triad / 7th / 9th + Root / 1st / 2nd Inversion).
struct DiatonicChord
{
    std::string roman;
    std::string name;
    std::array<int, 5> midiNotes {};
    int noteCount = 0;
};

inline DiatonicChord buildDiatonicChord (int key, int scale, int degreeIndex,
                                         int chordType = 3, int inversion = 0, int baseOctave = 4) noexcept
{
    DiatonicChord out;
    key = ((key % 12) + 12) % 12;
    // Extract ordered scale pitch-class offsets [0..11]; fallback to Minor if Off.
    const int effScale = (scale == (int) Scale::Off) ? (int) Scale::Minor : scale;
    const uint16_t mask = scaleMask (effScale);
    int pcs[12] {};
    int nPcs = 0;
    for (int s = 0; s < 12; ++s)
        if ((mask >> s) & 1)
            pcs[nPcs++] = s;
    if (nPcs < 3)
        return out;

    const int d = ((degreeIndex % nPcs) + nPcs) % nPcs;
    auto degSemi = [&] (int step) noexcept -> int
    {
        const int idx = d + step;
        return pcs[idx % nPcs] + 12 * (idx / nPcs);
    };

    const int r0 = degSemi (0);
    const int r1 = degSemi (2);
    const int r2 = degSemi (4);
    int semis[5] = { r0, r1, r2, 0, 0 };
    int count = 3;
    if (chordType >= 7)
    {
        semis[count++] = degSemi (6);
        if (chordType >= 9)
            semis[count++] = degSemi (1) + 12;
    }

    const int i3 = r1 - r0;
    const int i5 = r2 - r0;
    std::string qual;
    bool isMin = false, isDim = false, isAug = false;
    if (i3 == 4 && i5 == 7)       { qual = ""; }
    else if (i3 == 3 && i5 == 7)  { qual = "m"; isMin = true; }
    else if (i3 == 3 && i5 == 6)  { qual = "dim"; isDim = true; }
    else if (i3 == 4 && i5 == 8)  { qual = "aug"; isAug = true; }
    else                          { qual = "sus"; }

    if (chordType == 7 && count >= 4)
    {
        const int i7 = semis[3] - r0;
        if (qual.empty() && i7 == 11)      qual = "maj7";
        else if (qual.empty() && i7 == 10) qual = "7";
        else if (isMin && i7 == 10)        qual = "m7";
        else if (isMin && i7 == 11)        qual = "mMaj7";
        else if (isDim && i7 == 10)        qual = "m7b5";
        else if (isDim && i7 == 9)         qual = "dim7";
        else                               qual += "7";
    }
    else if (chordType >= 9 && count >= 5)
    {
        if (qual.empty())      qual = "maj9";
        else if (isMin)        qual = "m9";
        else                   qual += "9";
    }

    static constexpr const char* romanUp[7] = { "I", "II", "III", "IV", "V", "VI", "VII" };
    static constexpr const char* romanLo[7] = { "i", "ii", "iii", "iv", "v", "vi", "vii" };
    const int rIdx = std::clamp (d, 0, 6);
    out.roman = (isMin || isDim) ? std::string (romanLo[rIdx]) : std::string (romanUp[rIdx]);
    if (isDim) out.roman += "o";
    else if (isAug) out.roman += "+";

    out.name = std::string (noteNameShort (key + r0)) + qual;

    // Apply voicing inversion (0 = Root, 1 = 1st inversion, 2 = 2nd inversion).
    const int inv = std::clamp (inversion, 0, std::max (0, count - 1));
    for (int k = 0; k < inv; ++k)
    {
        const int bottom = semis[0] + 12;
        for (int j = 0; j < count - 1; ++j)
            semis[j] = semis[j + 1];
        semis[count - 1] = bottom;
    }

    const int baseMidi = (baseOctave + 1) * 12 + key;
    out.noteCount = count;
    for (int k = 0; k < count; ++k)
        out.midiNotes[(size_t) k] = std::clamp (baseMidi + semis[k], 0, 127);

    return out;
}
} // namespace ttmix::sampler
