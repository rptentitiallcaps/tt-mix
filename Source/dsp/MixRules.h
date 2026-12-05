#pragma once

// Guidance mode: standard mixing rules as plain functions (no UI, no audio thread state).
// The UI uses them for chain order, the frequency map and the Mix Overview hints; a later
// AI assistant can read the same results.

#include <array>
#include <string>
#include <vector>

namespace ttmix::dsp::rules
{
// ---- Chain order -------------------------------------------------------------------

// Position of a module in a standard chain: repair, pitch, EQ, dynamics, colour, rhythm,
// space, master tone, safety. Lower comes first. Unknown keys sit in the middle.
int stageRank (const std::string& key);

// Stable sort of the chain by stage rank (modules of equal rank keep the user's order).
std::vector<std::string> standardOrder (const std::vector<std::string>& keys);

struct ChainWarning
{
    std::string key;     // module the warning is about
    std::string message; // UTF-8, Vietnamese
};

// Only clear mistakes are reported, not every difference from the standard order.
std::vector<ChainWarning> checkChain (const std::vector<std::string>& keys);

// Concise Bus / Sidechain reminder when the user's current role/chain would benefit from routing.
// Returns an empty string when nothing is missing (keeps the UI minimalist).
std::string routingHint (int role, int instrument, const std::vector<std::string>& keys,
                         bool projectHasVocal, bool projectHasBus);

// ---- Instrument type (role Instrument) ----------------------------------------------

// Refines the Instrument role. Index 0 = generic. The list order is saved in projects:
// only append new types at the end.
enum Instrument
{
    General = 0, Kick, Snare, HiHat, Percussion, Bass808, Bass, ElectricGuitar, AcousticGuitar,
    Keys, SynthLead, Pad, Strings, Brass, Woodwind, Folk, SampleFx, numInstruments
};

// UTF-8 display names, in enum order.
const std::array<const char*, numInstruments>& instrumentNames();

// Master target style: finished mixes of different genres sit on different tonal curves.
enum Genre { Pop, Cinematic, HipHop, Edm, Rock, Ballad, numGenres };
const std::array<const char*, numGenres>& genreNames();

// ---- Frequency map -----------------------------------------------------------------

constexpr int numZones = 7;

struct Zone
{
    const char* name; // UTF-8, Vietnamese
    float lo, hi;     // Hz
};

const std::array<Zone, numZones>& zones();

// Typical tonal balance per role (Vocal, Instrument, Bus, Master): level of each zone,
// in dB of power per octave, relative to the other zones. For the Instrument role the
// instrument type picks its own balance (a kick is not a hi-hat).
// For the Master role the genre picks the curve.
const std::array<float, numZones>& zoneTargets (int role, int instrument = General, int genre = Pop);

enum class ZoneState { Low = -1, Ok = 0, High = 1, TooHigh = 2 };

struct ZoneResult
{
    float levelDb = -100.0f; // measured, dB per octave
    float deviation = 0.0f;  // dB above (+) or below (-) the typical balance
    ZoneState state = ZoneState::Ok;
};

struct ZoneAnalysis
{
    bool valid = false; // false when the signal is too quiet to judge
    std::array<ZoneResult, numZones> zone {};
};

// powerSpectrum: bin powers (magnitude squared) of a real FFT, bins = fftSize / 2 + 1.
// Master is judged tighter (3 dB) than single sources, in both directions.
ZoneAnalysis analyseZones (const float* powerSpectrum, int bins, double sampleRate, int fftSize, int role,
                          int instrument = General, int genre = Pop);

struct EqFix
{
    int band = -1; // EQ band index 0..7 (0 = high-pass, 2..5 = peaks)
    float freq = 1000.0f, gainDb = 0.0f, q = 1.0f;
};

// The EQ move that brings a zone back: a cut for a positive deviation, a gentle boost for a
// negative one (only offered on the master). currentFreqs/currentGains: the EQ bands now.
EqFix suggestEqFix (int zoneIndex, float deviationDb, int role,
                    const std::array<float, 8>& currentFreqs, const std::array<float, 8>& currentGains,
                    int instrument = General);

// True when the frequency map offers a click-to-fix for this zone state and role.
bool zoneFixable (ZoneState state, int role);

// ---- Stereo / big-system safety -----------------------------------------------------

// Large and outdoor systems run their subs in mono and are often summed to mono. Inputs:
// side-to-mid power below 120 Hz and over the whole band, in dB.
enum class StereoIssue { None, LowNotMono, TooWide, OutOfPhase };
StereoIssue judgeStereo (float lowSideToMidDb, float sideToMidDb);
const char* stereoAdvice (StereoIssue issue); // UTF-8, Vietnamese; empty for None

// ---- Track balance (Mix Overview) --------------------------------------------------

// Typical short-term loudness of a track relative to the lead vocal, in dB. The track name
// refines it (kick, 808, hat, adlib...); a chosen instrument type wins over the name.
// Returns false for tracks without a typical level.
bool typicalLevelVsVocal (int role, const std::string& trackName, float& offsetDb, int instrument = General);

struct BalanceHint
{
    bool show = false;
    float differenceDb = 0.0f; // measured minus typical: + means louder than usual
    std::string text;          // UTF-8, Vietnamese
};

BalanceHint balanceHint (int role, const std::string& trackName, float trackLufs, float vocalLufs, int instrument = General);

// ---- Input level -------------------------------------------------------------------

enum class InputState { Silent, TooLow, Good, Hot, Clipping };

// peakDb: highest sample peak of the last few seconds after the Input knob.
InputState judgeInput (float peakDb);
} // namespace ttmix::dsp::rules
