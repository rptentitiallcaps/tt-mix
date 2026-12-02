#include "SampleLoader.h"

namespace ttmix::sampler
{
namespace
{
    class ReaderStream : public StreamSource
    {
    public:
        explicit ReaderStream (std::unique_ptr<juce::AudioFormatReader> r) : reader (std::move (r)) {}

        bool read (int64_t startFrame, float* const* dest, int numChannels, int numFrames) override
        {
            return reader->read (dest, numChannels, startFrame, numFrames);
        }

    private:
        std::unique_ptr<juce::AudioFormatReader> reader;
    };

    juce::AudioFormatManager& formats()
    {
        // Formats are stateless once registered; created once per worker thread.
        thread_local juce::AudioFormatManager m;
        thread_local bool registered = false;
        if (! registered)
        {
            m.registerBasicFormats();
            registered = true;
        }
        return m;
    }
}

juce::String audioFileWildcard() { return "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg"; }

bool isAudioFile (const juce::File& f)
{
    return f.hasFileExtension ("wav;aif;aiff;flac;mp3;ogg");
}

std::unique_ptr<SampleData> loadSample (const juce::File& file, juce::String& error, bool whole, bool analyse)
{
    std::unique_ptr<juce::AudioFormatReader> reader (formats().createReaderFor (file));
    if (reader == nullptr)
    {
        error = "unreadable";
        return {};
    }
    if (reader->lengthInSamples < 2 || reader->numChannels < 1 || reader->sampleRate <= 0.0)
    {
        error = "empty";
        return {};
    }

    auto s = std::make_unique<SampleData>();
    s->numChannels = (int) juce::jmin (2u, reader->numChannels);
    s->length = reader->lengthInSamples;
    s->sampleRate = reader->sampleRate;
    s->preloadLength = juce::jmin (s->length, whole ? wholeLimitFrames : preloadFrames);
    s->path = file.getFullPathName().toStdString();

    for (int c = 0; c < s->numChannels; ++c)
        s->preload[c].assign ((size_t) s->preloadLength, 0.0f);
    {
        float* dest[2] = { s->preload[0].data(), s->numChannels > 1 ? s->preload[1].data() : nullptr };
        reader->read (dest, s->numChannels, 0, (int) s->preloadLength);
    }

    // Waveform overview: min/max pairs over the whole file (the long part read in chunks).
    s->peaks.assign ((size_t) numPeakPairs * 2, 0.0f);
    const double framesPerPeak = (double) s->length / numPeakPairs;
    constexpr int chunk = 32768;
    std::vector<float> buf[2] { std::vector<float> ((size_t) chunk), std::vector<float> ((size_t) chunk) };
    std::vector<float> mono;
    const int64_t monoLength = analyse ? juce::jmin<int64_t> (s->length, (int64_t) (60.0 * s->sampleRate)) : 0;
    mono.reserve ((size_t) monoLength);
    for (int64_t pos = 0; pos < s->length; pos += chunk)
    {
        const int n = (int) juce::jmin<int64_t> (chunk, s->length - pos);
        const float* src[2] {};
        if (pos + n <= s->preloadLength)
        {
            src[0] = s->preload[0].data() + pos;
            src[1] = s->numChannels > 1 ? s->preload[1].data() + pos : src[0];
        }
        else
        {
            float* dest[2] = { buf[0].data(), buf[1].data() };
            reader->read (dest, s->numChannels, pos, n);
            src[0] = buf[0].data();
            src[1] = s->numChannels > 1 ? buf[1].data() : src[0];
        }
        for (int i = 0; i < n; ++i)
        {
            const auto p = (size_t) juce::jlimit (0, numPeakPairs - 1, (int) ((double) (pos + i) / framesPerPeak));
            const float v = 0.5f * (src[0][i] + src[1][i]);
            if (pos + i < monoLength)
                mono.push_back (v);
            s->peaks[p * 2] = juce::jmin (s->peaks[p * 2], v);
            s->peaks[p * 2 + 1] = juce::jmax (s->peaks[p * 2 + 1], v);
        }
    }

    if (analyse)
        s->info = analyseSample (mono.data(), (int64_t) mono.size(), s->sampleRate);

    if (! s->fullyLoaded())
        s->stream = std::make_unique<ReaderStream> (std::move (reader));
    return s;
}
} // namespace ttmix::sampler
