#pragma once

// A sample of the kit as the engine sees it. Created by the loader (message or worker thread),
// immutable afterwards except for the reference counters. The start of the file (preload) is in
// memory so a pad sounds the moment it is hit; the rest is streamed from the file on the user's
// disk by the disk thread (StreamSource), never read on the audio thread.

#include "Analysis.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace ttmix::sampler
{
// Reads frames of one file. Used by the disk thread only (one caller at a time).
class StreamSource
{
public:
    virtual ~StreamSource() = default;

    // Fills dest[0..numChannels) with numFrames frames starting at startFrame. Frames past the
    // end of the file are zero. Returns false on a read error.
    virtual bool read (int64_t startFrame, float* const* dest, int numChannels, int numFrames) = 0;
};

struct SampleData
{
    int numChannels = 1;          // 1 or 2 (files with more channels are folded to stereo)
    int64_t length = 0;           // frames
    double sampleRate = 44100.0;
    int64_t preloadLength = 0;    // frames held in memory from the start of the file
    std::vector<float> preload[2];
    std::unique_ptr<StreamSource> stream; // null when the whole file is in memory

    std::string path;             // UTF-8 path of the file in the user's pack folder
    std::vector<float> peaks;     // min/max pairs across the whole file, for the waveform
    SampleInfo info;              // tempo, key, note (analysed by the loader)

    // Voices currently playing this sample (audio thread adds/removes, the GC reads).
    std::atomic<int> voiceRefs { 0 };

    bool fullyLoaded() const noexcept { return preloadLength >= length; }
    double seconds() const noexcept { return sampleRate > 0.0 ? (double) length / sampleRate : 0.0; }
};
} // namespace ttmix::sampler
