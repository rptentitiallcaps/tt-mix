#pragma once

// Playing with the computer keyboard: the numeric keypad plays the 16 pads, the letter keys play
// the keys (about 1.5 octaves), the number row 1..5 holds the functions. Letter keys are named by
// the character on a US / Vietnamese layout; the editor turns them into key codes.

#include <array>

namespace ttmix::sampler::keylayout
{
// How the 16 pads of a bank sit on screen (and so under the keys).
// Hardware: pad 1 at the bottom left, like pad controllers (and MIDI C1).
// Computer: pad 1 at the top left, under the keypad 7.
enum class PadLayout : int { Hardware = 0, Computer = 1 };

// Keypad keys (the editor maps them to key codes; Num Lock must be on).
enum class PadKey : int { N0, N1, N2, N3, N4, N5, N6, N7, N8, N9, Add, Subtract, Multiply, Divide, Decimal, Enter };

// Pad keys by screen row (0 = top) and column: the keypad's own shape.
inline constexpr PadKey padKeys[4][4] = { { PadKey::N7, PadKey::N8, PadKey::N9, PadKey::Subtract },
                                          { PadKey::N4, PadKey::N5, PadKey::N6, PadKey::Add },
                                          { PadKey::N1, PadKey::N2, PadKey::N3, PadKey::Enter },
                                          { PadKey::N0, PadKey::Decimal, PadKey::Divide, PadKey::Multiply } };

// Label shown on a pad for its key.
constexpr const char* padKeyLabel (PadKey k) noexcept
{
    switch (k)
    {
        case PadKey::N0: return "0";
        case PadKey::N1: return "1";
        case PadKey::N2: return "2";
        case PadKey::N3: return "3";
        case PadKey::N4: return "4";
        case PadKey::N5: return "5";
        case PadKey::N6: return "6";
        case PadKey::N7: return "7";
        case PadKey::N8: return "8";
        case PadKey::N9: return "9";
        case PadKey::Add: return "+";
        case PadKey::Subtract: return "-";
        case PadKey::Multiply: return "*";
        case PadKey::Divide: return "/";
        case PadKey::Decimal: return ".";
        case PadKey::Enter: return "\xe2\x86\xb5"; // return arrow
    }
    return "";
}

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

// Computer layout: the pads take the keypad's own shape, without Num Lock and Enter (the system
// reads the keypad Enter as the main Enter): 15 pads numbered by rows from /; pad 16 is hidden.
struct NumpadCell
{
    PadKey key;
    int col, row, colSpan, rowSpan;
};
inline constexpr int numpadCols = 4, numpadRows = 5, numpadPads = 15;
inline constexpr std::array<NumpadCell, numpadPads> numpadCells { {
    { PadKey::Divide, 1, 0, 1, 1 }, { PadKey::Multiply, 2, 0, 1, 1 }, { PadKey::Subtract, 3, 0, 1, 1 },
    { PadKey::N7, 0, 1, 1, 1 },     { PadKey::N8, 1, 1, 1, 1 },       { PadKey::N9, 2, 1, 1, 1 },
    { PadKey::Add, 3, 1, 1, 2 },    { PadKey::N4, 0, 2, 1, 1 },       { PadKey::N5, 1, 2, 1, 1 },
    { PadKey::N6, 2, 2, 1, 1 },     { PadKey::N1, 0, 3, 1, 1 },       { PadKey::N2, 1, 3, 1, 1 },
    { PadKey::N3, 2, 3, 1, 1 },     { PadKey::N0, 0, 4, 2, 1 },       { PadKey::Decimal, 2, 4, 1, 1 } } };

// Pads of a bank shown on screen in a layout.
constexpr int padsShown (PadLayout l) noexcept
{
    return l == PadLayout::Computer ? numpadPads : 16;
}

// Pad (0..15) of the bank a keypad key plays; -1: none (Enter in the computer layout).
constexpr int padForKey (PadKey k, PadLayout l) noexcept
{
    if (l == PadLayout::Computer)
    {
        for (int i = 0; i < numpadPads; ++i)
            if (numpadCells[(size_t) i].key == k)
                return i;
        return -1;
    }
    for (int row = 0; row < 4; ++row)
        for (int col = 0; col < 4; ++col)
            if (padKeys[row][col] == k)
                return padAt (row, col, l);
    return -1;
}

// Keypad key that plays pad i (0..15) of the bank, as an int PadKey; -1: none.
constexpr int keyForPad (int i, PadLayout l) noexcept
{
    if (l == PadLayout::Computer)
        return i >= 0 && i < numpadPads ? (int) numpadCells[(size_t) i].key : -1;
    return (int) padKeys[rowOfPad (i, l)][i % 4];
}

// Piano keys: white A S D F G H J K L ; ' = C D E F G A B C D E F, black W E T Y U O P above.
struct PianoKey
{
    char key;
    int semitone;
};
inline constexpr std::array<PianoKey, 18> pianoKeys { { { 'a', 0 }, { 'w', 1 }, { 's', 2 }, { 'e', 3 }, { 'd', 4 },
                                                        { 'f', 5 }, { 't', 6 }, { 'g', 7 }, { 'y', 8 }, { 'h', 9 },
                                                        { 'u', 10 }, { 'j', 11 }, { 'k', 12 }, { 'o', 13 }, { 'l', 14 },
                                                        { 'p', 15 }, { ';', 16 }, { '\'', 17 } } };

// Octave of the A key: C4 = 60 by default, C1..C7.
constexpr int minOctave = 1, maxOctave = 7, defaultOctave = 4;
constexpr int noteFor (int semitone, int octave) noexcept { return (octave + 1) * 12 + semitone; }

// Velocity steps (C softer, V harder).
inline constexpr std::array<int, 4> velocitySteps { 40, 70, 100, 127 };
constexpr int defaultVelocityStep = 2;

// Other keys.
inline constexpr char octaveDown = 'z', octaveUp = 'x', softer = 'c', harder = 'v';
inline constexpr char recordKey = '1', loopKey = '2', keepKey = '3', bankDown = '4', bankUp = '5';
inline constexpr char toggleKey = '`';
// Lap o of the selected pad (on / off, shorter, longer) and the LAP step (slower, faster).
inline constexpr char barLoopKey = '6', barLoopShorter = '7', barLoopLonger = '8';
inline constexpr char repeatSlower = '9', repeatFaster = '0';
// Launch of the selected pad's Lap o: at once, next beat, next bar (each press moves on).
inline constexpr char loopStartKey = '-';
} // namespace ttmix::sampler::keylayout
