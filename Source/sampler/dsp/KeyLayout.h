#pragma once

// Playing with the computer keyboard: the left hand plays the 16 pads, the right hand plays the
// keys (one octave), the number row 6..0 holds the functions. Keys are named by the character on
// a US / Vietnamese layout; the editor turns them into key codes.

#include <array>

namespace ttmix::sampler::keylayout
{
// How the 16 pads of a bank sit on screen (and so under the keys).
// Hardware: pad 1 at the bottom left, like pad controllers (and MIDI C1).
// Computer: pad 1 at the top left, under the "1" key.
enum class PadLayout : int { Hardware = 0, Computer = 1 };

// Pad keys by screen row (0 = top) and column.
inline constexpr char padKeys[4][4] = { { '1', '2', '3', '4' },
                                        { 'q', 'w', 'e', 'r' },
                                        { 'a', 's', 'd', 'f' },
                                        { 'z', 'x', 'c', 'v' } };

// Screen row (0 = top) of pad i (0..15) of the bank.
constexpr int rowOfPad (int i, PadLayout l) noexcept
{
    return l == PadLayout::Computer ? i / 4 : 3 - i / 4;
}

// Pad (0..15) under the key at a screen row and column.
constexpr int padAt (int row, int col, PadLayout l) noexcept
{
    return (l == PadLayout::Computer ? row : 3 - row) * 4 + col;
}

// Piano keys: white H J K L ; ' Enter = C D E F G A B, black U I P [ ] in the gaps above.
struct PianoKey
{
    char key;
    int semitone;
};
inline constexpr char enterKey = '\r';
inline constexpr std::array<PianoKey, 12> pianoKeys { { { 'h', 0 }, { 'u', 1 }, { 'j', 2 }, { 'i', 3 },
                                                        { 'k', 4 }, { 'l', 5 }, { 'p', 6 }, { ';', 7 },
                                                        { '[', 8 }, { '\'', 9 }, { ']', 10 }, { enterKey, 11 } } };

// Octave of the H key: C4 = 60 by default, C1..C7.
constexpr int minOctave = 1, maxOctave = 7, defaultOctave = 4;
constexpr int noteFor (int semitone, int octave) noexcept { return (octave + 1) * 12 + semitone; }

// Velocity steps (N softer, M harder).
inline constexpr std::array<int, 4> velocitySteps { 40, 70, 100, 127 };
constexpr int defaultVelocityStep = 2;

// Other keys.
inline constexpr char octaveDown = ',', octaveUp = '.', softer = 'n', harder = 'm';
inline constexpr char recordKey = '6', loopKey = '7', keepKey = '8', bankDown = '9', bankUp = '0';
inline constexpr char toggleKey = '`';

// Note repeat (LOOP): a held pad plays again every sixteenth note.
constexpr double repeatSeconds (double bpm) noexcept
{
    return 60.0 / (bpm > 0.0 ? bpm : 120.0) / 4.0;
}
} // namespace ttmix::sampler::keylayout
