#pragma once

// Scale lock for the keys: notes outside the scale move to the nearest note inside it.

#include <array>
#include <cstdint>

namespace ttmix::sampler
{
enum class Scale : int
{
    Off = 0,
    PentaNorth,    // ngu cung Bac: C D F G A
    PentaMajor,    // C D E G A
    PentaMinor,    // C Eb F G Bb
    Major,
    Minor,
    PentaSouth,    // ngu cung Nam / Ai: C D F G Bb
    PentaOan,      // ngu cung Oan: C Eb F G Bb
    NumScales
};
constexpr int numScales = (int) Scale::NumScales;

// Bit n set = n semitones above the key is in the scale.
inline uint16_t scaleMask (int scale) noexcept
{
    constexpr std::array<uint16_t, numScales> masks {
        0x0fff,                                         // off: every note
        (1 << 0) | (1 << 2) | (1 << 5) | (1 << 7) | (1 << 9),
        (1 << 0) | (1 << 2) | (1 << 4) | (1 << 7) | (1 << 9),
        (1 << 0) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 10),
        (1 << 0) | (1 << 2) | (1 << 4) | (1 << 5) | (1 << 7) | (1 << 9) | (1 << 11),
        (1 << 0) | (1 << 2) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 8) | (1 << 10),
        (1 << 0) | (1 << 2) | (1 << 5) | (1 << 7) | (1 << 10),
        (1 << 0) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 10),
    };
    return scale >= 0 && scale < numScales ? masks[(size_t) scale] : masks[0];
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
} // namespace ttmix::sampler
