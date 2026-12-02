#pragma once

// Opens a file from the user's pack folder: the start goes to memory (preload), the rest stays
// on disk and is streamed by the disk thread through a ReaderStream. Runs on worker threads.

#include "dsp/SampleData.h"

#include <juce_audio_formats/juce_audio_formats.h>

namespace ttmix::sampler
{
constexpr int64_t preloadFrames = 1 << 17; // ~2.7 s at 48 kHz; shorter files load whole
constexpr int64_t wholeLimitFrames = 1 << 24; // chop sources load whole up to ~6 min at 48 kHz
constexpr int numPeakPairs = 1024;

// whole: the entire file goes to memory (chop slices start anywhere, so nothing may wait on the disk).
// analyse: fills info (tempo, key, note) from the first minute.
std::unique_ptr<SampleData> loadSample (const juce::File& file, juce::String& error, bool whole = false,
                                        bool analyse = true);

bool isAudioFile (const juce::File&);
juce::String audioFileWildcard();
} // namespace ttmix::sampler
