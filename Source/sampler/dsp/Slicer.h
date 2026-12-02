#pragma once

// Chop: where to cut a loop into slices, and the notes that play the slices back in time.
// Offline analysis (background thread or UI), never on the audio thread.

#include <cstdint>
#include <vector>

namespace ttmix::sampler
{
// Spectral flux per frame (STFT 1024, hop fluxHop): the onset strength curve.
constexpr int fluxHop = 256;
std::vector<float> spectralFlux (const float* mono, int64_t length);

// Onsets by spectral flux (STFT 1024, hop 256) with an adaptive threshold (moving median x
// sensitivity), at least minGapMs apart, each refined to the attack and moved to the nearest
// zero crossing just before it. Always starts with 0. sensitivity: 0 (few cuts) .. 1 (many).
std::vector<int64_t> detectTransients (const float* mono, int64_t length, double sampleRate,
                                       float sensitivity, double minGapMs = 30.0);

// Cuts every grid step: division = 4 (quarter notes), 8, 16 or 32 at `bpm`.
std::vector<int64_t> gridSlices (int64_t length, double sampleRate, double bpm, int division);

// `count` equal slices.
std::vector<int64_t> equalSlices (int64_t length, int count);

// Nearest upward or downward zero crossing within maxDistance frames (the position itself
// when there is none).
int64_t snapToZeroCrossing (const float* mono, int64_t length, int64_t position, int maxDistance);

// Tempo of a loop from its length: the whole number of beats (2, 4, 8 ... 64) that gives a
// tempo in 70..180. With a host tempo, the candidate closest to it (or to its half/double) wins.
double guessLoopBpm (double lengthSeconds, double hostBpm);

// One note per slice, in beats, so the MIDI file replays the loop as it was.
struct SliceNote
{
    int note = 36;
    double startBeat = 0.0, lengthBeats = 0.0;
};
std::vector<SliceNote> sliceNotes (const std::vector<int64_t>& starts, int64_t length, double sampleRate,
                                   double bpm, int firstNote, int maxSlices = 16);

// Cleans a slice list: sorted, unique, inside [0, length), at least minFrames apart, 0 first.
void tidySlices (std::vector<int64_t>& starts, int64_t length, int64_t minFrames);
} // namespace ttmix::sampler
