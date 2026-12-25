#pragma once

// Stage 7: Offline Vocal Pitch Editor core (personal Melodyne-style monophonic engine).
// Pure C++20, zero external dependencies, designed to run offline on a captured vocal buffer
// and plug directly into the "CHINH NOT" tab of Bep Anh Trung.
//
// Pipeline:
//   1. YIN pitch detection (65..1100 Hz) + Voiced / Unvoiced / Sibilance (s, x, t, ch) classifier.
//   2. NoteBlob segmentation (pitch jump + RMS dip + voicing boundary).
//   3. Per-blob editing: targetPitchMidi, pitchCenter, pitchDrift, vibratoScale (preserves Vietnamese
//      luyen lay), gainDb, timeScale.
//   4. TD-PSOLA resynthesis on Voiced blobs only; Unvoiced & Sibilant frames stay 100% untouched
//      with smooth Hann crossfades at boundaries.

#include <cstdint>
#include <string>
#include <vector>

namespace ttmix::dsp
{
struct PitchFrame
{
    int sampleCenter = 0;
    float f0Hz = 0.0f;         // 0 when unvoiced
    float midiNote = 0.0f;     // fractional MIDI note when voiced
    float voicingProb = 0.0f;  // 0..1
    float rmsDb = -100.0f;
    float zcr = 0.0f;          // zero-crossing rate (0..1)
    bool voiced = false;
    bool sibilant = false;
};

struct NoteBlob
{
    int id = 0;
    int startSample = 0;
    int endSample = 0;
    int firstFrame = 0;
    int lastFrame = 0;

    float medianMidi = 60.0f;
    float targetMidi = 60.0f;    // editable target note
    float pitchCenter = 1.0f;    // 0..1: how much median moves toward targetMidi
    float pitchDrift = 0.0f;     // 0..1: straighten slow pitch drift
    float vibratoScale = 1.0f;   // 0..2: 1.0 preserves original vibrato / luyen lay
    float gainDb = 0.0f;         // -24..+12 dB
    float timeScale = 1.0f;      // 0.5..2.0
    float formantShift = 0.0f;   // -12..+12 semitones independent vocal-tract formant shift
    float transitionScale = 1.0f;// 0..2: scales adaptive transition curve duration
    int renderStartSample = -1;  // -1 = use startSample; >= 0 = timing-edited start
    int renderEndSample = -1;    // -1 = use endSample; >= 0 = timing-edited end
};

struct SpectralBrushStroke
{
    float startSec = 0.0f;
    float endSec = 0.0f;
    float minHz = 200.0f;
    float maxHz = 2000.0f;
    float gainDb = -18.0f;
    bool heal = false;
};

class VocalPitchEditor
{
public:
    // Indices 0..3 are permanent; 4..13 complete the 14-scale library.
    enum class Scale : int
    {
        Chromatic = 0, Major, Minor, Pentatonic,
        PentatonicMinor, HarmonicMinor, Blues, MelodicMinor,
        Dorian, Phrygian, Lydian, Mixolydian, Diminished, NguCungBac,
        NumScales
    };

    void analyze (const float* monoAudio, int numSamples, double sampleRate);
    void clear() noexcept;

    // Snap every blob's targetMidi to the nearest note in the chosen key/scale.
    void snapAllToScale (int keyTonic, Scale scale) noexcept;

    // Melodyne 5 Leveling Macro: lift quiet voiced notes toward median & tame loud notes.
    void applyLevelingMacro (float liftQuiet01, float tameLoud01) noexcept;

    // VoiceAssist / SpectraLayers Elliptical Spectral Brush (applied offline in render()).
    void addSpectralBrush (const SpectralBrushStroke& stroke);
    void clearSpectralBrushes() noexcept { brushes.clear(); }
    const std::vector<SpectralBrushStroke>& getSpectralBrushes() const noexcept { return brushes; }

    // Quantize blob start/end timing to the nearest 1/subdivision beat grid (never overlapping neighbors).
    void quantizeTimingToGrid (double bpm, int subdivision = 16) noexcept;

    // Compact serialization of per-blob edits for DAW project ExtraState persistence.
    std::string serializeEdits() const;
    void applySerializedEdits (const std::string& data) noexcept;

    // Split one blob at samplePos (>= 20 ms each half) or join blob i with i+1.
    bool splitBlobAt (int blobIndex, int samplePos);
    bool joinBlobs (int firstBlobIndex);

    // Render edited mono vocal into `output` (allocated on message/worker thread, never audio thread).
    void render (std::vector<float>& output) const;

    // Audition ONLY the artifact removed/altered by Spectral Brushes (Delta).
    void renderSpectralBrushDelta (std::vector<float>& output) const;

    // Render a short audition snippet (~0.35 s max) for a single blob (Audition on Drag).
    void renderBlobAudition (int blobIndex, std::vector<float>& output) const;

    const std::vector<PitchFrame>& getFrames() const noexcept { return frames; }
    std::vector<NoteBlob>& getBlobs() noexcept { return blobs; }
    const std::vector<NoteBlob>& getBlobs() const noexcept { return blobs; }
    const std::vector<float>& getSource() const noexcept { return source; }
    double getSampleRate() const noexcept { return sr; }
    int getNumSamples() const noexcept { return (int) source.size(); }

private:
    static float hzToMidi (float hz) noexcept;
    static float midiToHz (float midi) noexcept;
    static float estimateYinF0 (const float* x, int winSize, double sr, float& voicingOut) noexcept;
    static std::vector<int> findPitchMarks (const float* x, int start, int end,
                                            const std::vector<PitchFrame>& frames, int hop, double sr);

    double sr = 48000.0;
    int hopSize = 256;
    int windowSize = 1024;
    std::vector<float> source;
    std::vector<PitchFrame> frames;
    std::vector<NoteBlob> blobs;
    std::vector<SpectralBrushStroke> brushes;
    void applySpectralBrushesToBuffer (std::vector<float>& audio) const;
};
} // namespace ttmix::dsp
