// BepAnhTrungMCP - Native C++ Model Context Protocol (MCP) Server for
// Bep Anh Trung (TTMix) and Bep Anh Trung 2 (Sampler).
// Zero external runtime dependencies; speaks JSON-RPC 2.0 over stdio (MCP 2024-11-05).

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_core/juce_core.h>

#include "mcp/McpBridge.h"
#include "dsp/DspUtil.h"
#include "dsp/LoudnessMeter.h"
#include "dsp/ModuleApi.h"
#include "dsp/ModulePresets.h"
#include "dsp/Modules.h"
#include "dsp/TrackClassifier.h"
#include "dsp/VocalPitchEditor.h"

#include "sampler/dsp/Analysis.h"
#include "sampler/dsp/Slicer.h"
#include "sampler/dsp/SoundClass.h"
#include "sampler/dsp/Stretch.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

namespace
{
using namespace ttmix;

constexpr const char* kServerName = "bep-anh-trung-mcp";
constexpr const char* kServerVersion = "1.0.0";
constexpr const char* kProtocolVersion = "2024-11-05";

juce::var makeObj() { return juce::var (new juce::DynamicObject()); }

void setProp (juce::var& obj, const juce::Identifier& k, const juce::var& v)
{
    if (auto* d = obj.getDynamicObject())
        d->setProperty (k, v);
}

juce::var propDef (const juce::var& obj, const juce::Identifier& k, const juce::var& def = {})
{
    if (auto* d = obj.getDynamicObject())
        if (d->hasProperty (k))
            return d->getProperty (k);
    return def;
}

juce::var makePropSchema (const char* type, const char* desc)
{
    auto p = makeObj();
    setProp (p, "type", type);
    setProp (p, "description", desc);
    return p;
}

juce::var makeToolDef (const char* name, const char* desc, const juce::var& props,
                       const std::vector<const char*>& required = {})
{
    auto schema = makeObj();
    setProp (schema, "type", "object");
    setProp (schema, "properties", props);
    if (! required.empty())
    {
        juce::Array<juce::var> req;
        for (const char* r : required)
            req.add (r);
        setProp (schema, "required", req);
    }
    auto t = makeObj();
    setProp (t, "name", name);
    setProp (t, "description", desc);
    setProp (t, "inputSchema", schema);
    return t;
}

juce::var makeToolResult (const juce::var& payload, bool isError = false)
{
    auto res = makeObj();
    juce::Array<juce::var> content;
    auto item = makeObj();
    setProp (item, "type", "text");
    setProp (item, "text", juce::JSON::toString (payload, true));
    content.add (item);
    setProp (res, "content", content);
    if (isError)
        setProp (res, "isError", true);
    return res;
}

juce::var makeErrorPayload (const juce::String& msg)
{
    auto e = makeObj();
    setProp (e, "ok", false);
    setProp (e, "error", msg);
    return makeToolResult (e, true);
}

const char* keyName (int k)
{
    static constexpr const char* kNames[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return (k >= 0 && k < 12) ? kNames[k] : "Unknown";
}

const char* tagNameStr (sampler::Tag t)
{
    return sampler::tagName (t);
}

bool loadAudioFile (juce::AudioFormatManager& fm, const juce::String& path,
                    std::vector<float>& outL, std::vector<float>& outR, double& outSr, juce::String& err)
{
    juce::File f (path);
    if (! f.existsAsFile())
    {
        err = "Input audio file not found: " + path;
        return false;
    }
    std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (f));
    if (r == nullptr || r->lengthInSamples <= 0)
    {
        err = "Unable to decode audio file: " + path;
        return false;
    }
    const int n = (int) std::min<juce::int64> (r->lengthInSamples, (juce::int64) (r->sampleRate * 600.0));
    juce::AudioBuffer<float> buf ((int) std::max<unsigned int> (2u, r->numChannels), n);
    r->read (&buf, 0, n, 0, true, true);
    outSr = r->sampleRate;
    outL.assign (buf.getReadPointer (0), buf.getReadPointer (0) + n);
    if (r->numChannels >= 2)
        outR.assign (buf.getReadPointer (1), buf.getReadPointer (1) + n);
    else
        outR = outL;
    return true;
}

bool saveWav24 (const juce::String& path, const std::vector<float>& l, const std::vector<float>& r,
                double sr, juce::String& err)
{
    juce::File f (path);
    f.getParentDirectory().createDirectory();
    f.deleteFile();
    std::unique_ptr<juce::OutputStream> stream (f.createOutputStream());
    if (stream == nullptr)
    {
        err = "Cannot open output WAV for writing: " + path;
        return false;
    }
    juce::WavAudioFormat wav;
    auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions()
                                                   .withSampleRate (sr)
                                                   .withNumChannels (2)
                                                   .withBitsPerSample (24));
    if (writer == nullptr)
    {
        err = "Failed to initialize 24-bit WAV writer: " + path;
        return false;
    }
    const int n = (int) std::min (l.size(), r.size());
    const float* ptrs[2] = { l.data(), r.data() };
    if (! writer->writeFromFloatArrays (ptrs, 2, n))
    {
        err = "Failed writing samples to WAV: " + path;
        return false;
    }
    return true;
}

struct AudioStats
{
    double lufs = -100.0;
    double truePeakDb = -100.0;
    double rmsDb = -100.0;
    double peakDb = -100.0;
    double crestDb = 0.0;
};

AudioStats measureAudio (const std::vector<float>& l, const std::vector<float>& r, double sr)
{
    AudioStats st;
    const int n = (int) std::min (l.size(), r.size());
    if (n <= 0)
        return st;
    dsp::LoudnessMeter lm;
    lm.prepare (sr, 512, 2);
    for (int off = 0; off < n; off += 512)
    {
        const int bs = std::min (512, n - off);
        const float* ptrs[2] = { l.data() + off, r.data() + off };
        lm.process (ptrs, 2, bs);
    }
    st.lufs = lm.getIntegratedLufs();
    st.truePeakDb = lm.getTruePeakDb();
    double sq = 0.0;
    float pk = 0.0f;
    for (int i = 0; i < n; ++i)
    {
        sq += 0.5 * ((double) l[(size_t) i] * l[(size_t) i] + (double) r[(size_t) i] * r[(size_t) i]);
        pk = std::max (pk, std::max (std::abs (l[(size_t) i]), std::abs (r[(size_t) i])));
    }
    st.rmsDb = sq > 1e-12 ? 10.0 * std::log10 (sq / (double) n) : -120.0;
    st.peakDb = pk > 1e-6f ? 20.0 * std::log10 ((double) pk) : -120.0;
    st.crestDb = st.peakDb - st.rmsDb;
    return st;
}

// ---- Tool List -------------------------------------------------------------------------

juce::var buildToolsList()
{
    juce::Array<juce::var> tools;

    // 1. bat_health
    tools.add (makeToolDef ("bat_health",
        "Check Bep Anh Trung MCP server health, engine version, and active DAW/Standalone plugin instances.",
        makeObj()));

    // 2. bat_list_instances
    tools.add (makeToolDef ("bat_list_instances",
        "List all live Bep Anh Trung 1 (TTMix) and Bep Anh Trung 2 (Sampler) instances currently running in DAW or Standalone.",
        makeObj()));

    // 3. bat_set_param
    {
        auto p = makeObj();
        setProp (p, "slot", makePropSchema ("integer", "Target instance slot (-1 = all active instances)"));
        setProp (p, "kind", makePropSchema ("integer", "1 = Bep Anh Trung 1, 2 = Bep Anh Trung 2 (default 1)"));
        setProp (p, "param_id", makePropSchema ("string", "Exact ParameterID (e.g. eq_hp_freq, comp_thresh, tune_key, out_gain)"));
        setProp (p, "value", makePropSchema ("number", "Target real parameter value (clamped safely to parameter range)"));
        tools.add (makeToolDef ("bat_set_param",
            "Set a parameter live on an open Bep Anh Trung 1 or 2 instance in DAW/Standalone.",
            p, { "param_id", "value" }));
    }

    // 4. bat_load_preset
    {
        auto p = makeObj();
        setProp (p, "slot", makePropSchema ("integer", "Target BAT1 slot (-1 = all)"));
        setProp (p, "preset_name", makePropSchema ("string", "Preset name or substring (e.g. 'Vocal - Thu Live')"));
        tools.add (makeToolDef ("bat_load_preset",
            "Load a factory or user preset live on an open Bep Anh Trung 1 instance.",
            p, { "preset_name" }));
    }

    // 5. bat_set_spatial_3d
    {
        auto p = makeObj();
        setProp (p, "slot", makePropSchema ("integer", "Target BAT1 slot (-1 = all)"));
        setProp (p, "on", makePropSchema ("boolean", "Enable 3D spatial stage"));
        setProp (p, "x", makePropSchema ("number", "Left/Right pan position (-1.0 to +1.0)"));
        setProp (p, "y", makePropSchema ("number", "Front/Back depth (0.0 near to 1.0 far)"));
        setProp (p, "z", makePropSchema ("number", "Elevation (-1.0 low to +1.0 high)"));
        setProp (p, "orbit", makePropSchema ("number", "Auto-Orbit 3D speed (0..100%)"));
        tools.add (makeToolDef ("bat_set_spatial_3d",
            "Position a live Bep Anh Trung 1 track in 3D surround space (X/Y/Z + Auto-Orbit).",
            p, { "on", "x", "y", "z" }));
    }

    // 6. bat_set_bus_vca
    {
        auto p = makeObj();
        setProp (p, "slot", makePropSchema ("integer", "Target BAT1 slot (-1 = all)"));
        setProp (p, "bus_group", makePropSchema ("integer", "Bus index: 0=None, 1=VOCAL, 2=DRUMS, 3=BASS, 4=MUSIC, 5=FX"));
        setProp (p, "trim_db", makePropSchema ("number", "Bus VCA trim in dB (-12.0 to +6.0)"));
        tools.add (makeToolDef ("bat_set_bus_vca",
            "Assign a live track to a Virtual Auto-Bus group and set its VCA trim.",
            p, { "bus_group" }));
    }

    // 7. bat_play_notes
    {
        auto p = makeObj();
        setProp (p, "slot", makePropSchema ("integer", "Target instance slot (-1 = all)"));
        setProp (p, "kind", makePropSchema ("integer", "1 = BAT1 (PitchCorrection MIDI / Harmony / Vocoder), 2 = BAT2 (Sampler)"));
        auto arr = makeObj();
        setProp (arr, "type", "array");
        setProp (arr, "description", "MIDI note numbers (0..127), e.g. [60, 64, 67] for C major triad");
        setProp (p, "notes", arr);
        setProp (p, "hold_ms", makePropSchema ("integer", "Auto-release duration in ms (0 = hold until cleared, default 800)"));
        tools.add (makeToolDef ("bat_play_notes",
            "Play live MIDI notes or chords directly into Bep Anh Trung 1 (PitchCorrection/Harmony/Vocoder) or Bep Anh Trung 2.",
            p, { "notes" }));
    }

    // 8. bat2_trigger_pad
    {
        auto p = makeObj();
        setProp (p, "slot", makePropSchema ("integer", "Target BAT2 slot (-1 = all)"));
        setProp (p, "pad", makePropSchema ("integer", "Pad index (0..15)"));
        setProp (p, "velocity", makePropSchema ("number", "Hit velocity (0.05..1.0, default 0.85)"));
        tools.add (makeToolDef ("bat2_trigger_pad",
            "Trigger a sampler pad live on an open Bep Anh Trung 2 instance.",
            p, { "pad" }));
    }

    // 9. bat_compose_midi (AI Composer -> DAW / BAT2 synced pattern + .mid export + DAW bridge JSON)
    {
        auto p = makeObj();
        setProp (p, "name", makePropSchema ("string", "Pattern / track name (e.g. 'Dan Nhi Melody')"));
        setProp (p, "bpm", makePropSchema ("number", "Tempo in BPM (40..240, default 120)"));
        setProp (p, "bars", makePropSchema ("number", "Loop length in bars (4/4, default 4)"));
        auto notesArr = makeObj();
        setProp (notesArr, "type", "array");
        setProp (notesArr, "description", "Array of note objects: {pitch (0-127), start_beat (>=0), dur_beats (>0), velocity (1-127), channel (1-16)}");
        setProp (p, "notes", notesArr);
        setProp (p, "output_midi_path", makePropSchema ("string", "Optional absolute .mid path to export standard 960 PPQ MIDI file"));
        setProp (p, "push_to_bat2_live", makePropSchema ("boolean", "If true, streams pattern live into open Bep Anh Trung 2 synced to DAW BPM/PPQ"));
        setProp (p, "daw_bridge_json", makePropSchema ("string", "Optional path to write DAW Bridge command JSON for REAPER/Ableton/FL auto-insert"));
        tools.add (makeToolDef ("bat_compose_midi",
            "Compose beat-accurate MIDI notes/instruments by AI: exports 960 PPQ .mid, optionally pushes live into DAW-synced Bep Anh Trung 2 pattern sequencer, and writes DAW bridge payload.",
            p, { "bpm", "notes" }));
    }

    // 10. bat2_clear_pattern
    tools.add (makeToolDef ("bat2_clear_pattern",
        "Stop and clear the live AI MIDI pattern currently playing in Bep Anh Trung 2.",
        makeObj()));

    // 11. bat_analyze_audio
    {
        auto p = makeObj();
        setProp (p, "input_path", makePropSchema ("string", "Absolute path to WAV/MP3/AIFF/FLAC file"));
        tools.add (makeToolDef ("bat_analyze_audio",
            "Measure real empirical audio metrics (LUFS, True Peak, RMS, Crest, BPM, Musical Key, SoundClass, suggested Bus/Role).",
            p, { "input_path" }));
    }

    // 12. bat_render_mix
    {
        auto p = makeObj();
        setProp (p, "input_path", makePropSchema ("string", "Absolute path to input WAV/MP3 file"));
        setProp (p, "output_path", makePropSchema ("string", "Absolute path to output 24-bit WAV (must differ from input_path)"));
        setProp (p, "module_key", makePropSchema ("string", "BAT1 module key to run (e.g. eq, comp, lim, sat, deess, tune, air, reverb)"));
        setProp (p, "preset_name", makePropSchema ("string", "Optional module preset name"));
        tools.add (makeToolDef ("bat_render_mix",
            "Process an audio file offline through Bep Anh Trung 1 DSP engine and export a 24-bit WAV with before/after LUFS & True Peak.",
            p, { "input_path", "output_path", "module_key" }));
    }

    // 13. bat_zai_auto_tune
    {
        auto p = makeObj();
        setProp (p, "input_path", makePropSchema ("string", "Absolute path to dry vocal WAV file"));
        setProp (p, "output_path", makePropSchema ("string", "Absolute path to tuned 24-bit WAV (must differ from input_path)"));
        setProp (p, "key", makePropSchema ("integer", "Tonic key 0..11 (0=C, 2=D, 9=A, etc.)"));
        setProp (p, "scale", makePropSchema ("integer", "Scale index: 0=Major, 1=Minor, 2=Pentatonic Major, 3=Pentatonic Minor, 4=Chromatic"));
        setProp (p, "strength", makePropSchema ("number", "Pitch center strength 0.0..1.0 (default 0.85)"));
        setProp (p, "vibrato_scale", makePropSchema ("number", "Vibrato preservation 0.0..1.5 (default 0.75)"));
        tools.add (makeToolDef ("bat_zai_auto_tune",
            "Analyze and auto-tune a vocal WAV offline using ZAI DIEU (VocalPitchEditor) TD-PSOLA engine.",
            p, { "input_path", "output_path", "key", "scale" }));
    }

    // 14. bat2_slice_and_classify
    {
        auto p = makeObj();
        setProp (p, "input_path", makePropSchema ("string", "Absolute path to drum loop or sample WAV"));
        setProp (p, "sensitivity", makePropSchema ("number", "Transient sensitivity 0.0..1.0 (default 0.5)"));
        tools.add (makeToolDef ("bat2_slice_and_classify",
            "Slice an audio loop into zero-crossing transients and auto-classify each slice (Kick/Snare/Hat/Bass/Guitar/Vocal).",
            p, { "input_path" }));
    }

    // 15. bat2_stretch_pitch
    {
        auto p = makeObj();
        setProp (p, "input_path", makePropSchema ("string", "Absolute path to input WAV"));
        setProp (p, "output_path", makePropSchema ("string", "Absolute path to output 24-bit WAV (must differ from input_path)"));
        setProp (p, "mode", makePropSchema ("string", "Stretch mode: beat | tonal | voice | grain (default tonal)"));
        setProp (p, "time_ratio", makePropSchema ("number", "Time stretch ratio (0.5 = 2x faster, 2.0 = 2x slower, default 1.0)"));
        setProp (p, "semitones", makePropSchema ("number", "Pitch shift in semitones (-12..+12, default 0)"));
        tools.add (makeToolDef ("bat2_stretch_pitch",
            "Time-stretch and/or pitch-shift an audio file using Bep Anh Trung 2 Stretch engine.",
            p, { "input_path", "output_path" }));
    }

    // 16. bat2_build_sfz_kit
    {
        auto p = makeObj();
        setProp (p, "samples_dir", makePropSchema ("string", "Folder containing WAV/MP3 instrument or drum samples"));
        setProp (p, "output_sfz_path", makePropSchema ("string", "Output .sfz file path ready for Bep Anh Trung 2"));
        setProp (p, "chromatic", makePropSchema ("boolean", "If true, map by detected musical pitch; if false, map sequentially from C2 (MIDI 36)"));
        tools.add (makeToolDef ("bat2_build_sfz_kit",
            "Scan a sample folder, detect pitch/key & instrument class, and generate a ready-to-load .sfz file for Bep Anh Trung 2.",
            p, { "samples_dir", "output_sfz_path" }));
    }

    auto res = makeObj();
    setProp (res, "tools", tools);
    return res;
}

// ---- Tool Execution --------------------------------------------------------------------

juce::var handleToolCall (juce::AudioFormatManager& fm, const juce::String& name, const juce::var& args)
{
    auto& bridge = mcp::McpBridge::get();
    const uint64_t now = mcp::McpBridge::nowMs();

    auto collectInstances = [&] () {
        juce::Array<juce::var> list;
        if (const auto* raw = bridge.raw())
        {
            for (int i = 0; i < mcp::kMaxInstances; ++i)
            {
                const auto& s = raw->instances[i];
                const int k = s.kind.load (std::memory_order_acquire);
                const uint64_t hb = s.heartbeatMs.load (std::memory_order_acquire);
                if (k == 0 || (hb > 0 && now > hb + 15000ULL))
                    continue;
                auto item = makeObj();
                setProp (item, "slot", i);
                setProp (item, "plugin", k == 1 ? "Bep Anh Trung 1" : "Bep Anh Trung 2");
                setProp (item, "kind", k);
                setProp (item, "track_name", juce::String (s.trackName));
                setProp (item, "role", s.role.load (std::memory_order_relaxed));
                setProp (item, "bus_group", s.busGroup.load (std::memory_order_relaxed));
                setProp (item, "lufs", (double) s.lufs.load (std::memory_order_relaxed));
                setProp (item, "peak_db", (double) s.peakDb.load (std::memory_order_relaxed));
                setProp (item, "space_on", s.spaceOn.load (std::memory_order_relaxed) != 0);
                setProp (item, "space_x", (double) s.spaceX.load (std::memory_order_relaxed));
                setProp (item, "space_y", (double) s.spaceY.load (std::memory_order_relaxed));
                setProp (item, "space_z", (double) s.spaceZ.load (std::memory_order_relaxed));
                setProp (item, "bpm", (double) s.bpm.load (std::memory_order_relaxed));
                setProp (item, "playing", s.playing.load (std::memory_order_relaxed) != 0);
                list.add (item);
            }
        }
        return list;
    };

    // How many live instances a command will reach, so the caller knows when the
    // plug-in is not open (commands then sit unused in the ring buffer).
    auto annotateTargets = [&] (juce::var& out, int targetKind, int targetSlot) {
        int reach = 0;
        for (const auto& v : collectInstances())
        {
            const int k = (int) propDef (v, "kind", 0);
            const int sl = (int) propDef (v, "slot", -1);
            if ((targetKind == 0 || targetKind == k) && (targetSlot < 0 || targetSlot == sl))
                ++reach;
        }
        setProp (out, "delivered_to", reach);
        if (reach == 0)
            setProp (out, "warning", targetKind == 2
                ? "No live Bep Anh Trung 2 instance found: open the plug-in in the DAW or Standalone first."
                : (targetKind == 1
                    ? "No live Bep Anh Trung instance found: open the plug-in in the DAW or Standalone first."
                    : "No live Bep Anh Trung instance found: open a plug-in in the DAW or Standalone first."));
    };

    if (name == "bat_health")
    {
        auto out = makeObj();
        const auto insts = collectInstances();
        setProp (out, "ok", true);
        setProp (out, "server", kServerName);
        setProp (out, "version", kServerVersion);
        setProp (out, "live_instances", insts.size());
        setProp (out, "bat1_modules", (int) dsp::moduleRegistry().size());
        setProp (out, "capabilities", "live_daw_bridge,offline_mix,zai_dieu,bat2_sampler,ai_midi_composer,sfz_builder");
        return makeToolResult (out);
    }

    if (name == "bat_list_instances")
    {
        auto out = makeObj();
        const auto insts = collectInstances();
        setProp (out, "ok", true);
        setProp (out, "count", insts.size());
        setProp (out, "instances", insts);
        return makeToolResult (out);
    }

    if (name == "bat_set_param")
    {
        const juce::String pid = propDef (args, "param_id", "").toString();
        if (pid.isEmpty())
            return makeErrorPayload ("param_id is required");
        const float val = (float) propDef (args, "value", 0.0);
        mcp::McpCommand c {};
        c.targetSlot = (int) propDef (args, "slot", -1);
        c.targetKind = (int) propDef (args, "kind", 1);
        c.cmd = (int32_t) mcp::CmdKind::SetParam;
        c.f0 = val;
        std::strncpy (c.textA, pid.toRawUTF8(), sizeof (c.textA) - 1);
        const uint32_t seq = bridge.pushCommand (c);
        auto out = makeObj();
        setProp (out, "ok", true);
        setProp (out, "command_seq", (int) seq);
        annotateTargets (out, c.targetKind, c.targetSlot);
        setProp (out, "param_id", pid);
        setProp (out, "value", (double) val);
        return makeToolResult (out);
    }

    if (name == "bat_load_preset")
    {
        const juce::String pname = propDef (args, "preset_name", "").toString();
        if (pname.isEmpty())
            return makeErrorPayload ("preset_name is required");
        mcp::McpCommand c {};
        c.targetSlot = (int) propDef (args, "slot", -1);
        c.targetKind = (int32_t) mcp::InstanceKind::BepAnhTrung1;
        c.cmd = (int32_t) mcp::CmdKind::LoadPreset;
        std::strncpy (c.textA, pname.toRawUTF8(), sizeof (c.textA) - 1);
        const uint32_t seq = bridge.pushCommand (c);
        auto out = makeObj();
        setProp (out, "ok", true);
        setProp (out, "command_seq", (int) seq);
        annotateTargets (out, c.targetKind, c.targetSlot);
        setProp (out, "preset_name", pname);
        return makeToolResult (out);
    }

    if (name == "bat_set_spatial_3d")
    {
        mcp::McpCommand c {};
        c.targetSlot = (int) propDef (args, "slot", -1);
        c.targetKind = (int32_t) mcp::InstanceKind::BepAnhTrung1;
        c.cmd = (int32_t) mcp::CmdKind::SetSpatial3D;
        c.f0 = (bool) propDef (args, "on", true) ? 1.0f : 0.0f;
        c.f1 = juce::jlimit (-1.0f, 1.0f, (float) propDef (args, "x", 0.0));
        c.f2 = juce::jlimit (0.0f, 1.0f, (float) propDef (args, "y", 0.22));
        c.f3 = juce::jlimit (-1.0f, 1.0f, (float) propDef (args, "z", 0.0));
        c.f4 = juce::jlimit (0.0f, 100.0f, (float) propDef (args, "orbit", 0.0));
        const uint32_t seq = bridge.pushCommand (c);
        auto out = makeObj();
        setProp (out, "ok", true);
        setProp (out, "command_seq", (int) seq);
        annotateTargets (out, c.targetKind, c.targetSlot);
        return makeToolResult (out);
    }

    if (name == "bat_set_bus_vca")
    {
        mcp::McpCommand c {};
        c.targetSlot = (int) propDef (args, "slot", -1);
        c.targetKind = (int32_t) mcp::InstanceKind::BepAnhTrung1;
        c.cmd = (int32_t) mcp::CmdKind::SetBusVca;
        c.i0 = juce::jlimit (0, 5, (int) propDef (args, "bus_group", 0));
        c.f0 = juce::jlimit (-12.0f, 6.0f, (float) propDef (args, "trim_db", 0.0));
        const uint32_t seq = bridge.pushCommand (c);
        auto out = makeObj();
        setProp (out, "ok", true);
        setProp (out, "command_seq", (int) seq);
        annotateTargets (out, c.targetKind, c.targetSlot);
        return makeToolResult (out);
    }

    if (name == "bat_play_notes")
    {
        const auto notesVar = propDef (args, "notes");
        if (! notesVar.isArray())
            return makeErrorPayload ("notes must be an array of MIDI note numbers (0..127)");
        const auto* arr = notesVar.getArray();
        mcp::McpCommand c {};
        c.targetSlot = (int) propDef (args, "slot", -1);
        c.targetKind = (int) propDef (args, "kind", 0);
        c.cmd = (int32_t) mcp::CmdKind::PlayNotes;
        c.i0 = std::min (8, arr->size());
        c.i1 = juce::jlimit (0, 10000, (int) propDef (args, "hold_ms", 800));
        for (int i = 0; i < c.i0; ++i)
            c.notes[i] = (uint8_t) juce::jlimit (0, 127, (int) (*arr)[i]);
        const uint32_t seq = bridge.pushCommand (c);
        auto out = makeObj();
        setProp (out, "ok", true);
        setProp (out, "command_seq", (int) seq);
        annotateTargets (out, c.targetKind, c.targetSlot);
        setProp (out, "note_count", c.i0);
        return makeToolResult (out);
    }

    if (name == "bat2_trigger_pad")
    {
        mcp::McpCommand c {};
        c.targetSlot = (int) propDef (args, "slot", -1);
        c.targetKind = (int32_t) mcp::InstanceKind::BepAnhTrung2;
        c.cmd = (int32_t) mcp::CmdKind::TriggerPad;
        c.i0 = juce::jlimit (0, 15, (int) propDef (args, "pad", 0));
        c.f0 = juce::jlimit (0.05f, 1.0f, (float) propDef (args, "velocity", 0.85));
        const uint32_t seq = bridge.pushCommand (c);
        auto out = makeObj();
        setProp (out, "ok", true);
        setProp (out, "command_seq", (int) seq);
        annotateTargets (out, c.targetKind, c.targetSlot);
        setProp (out, "pad", c.i0);
        return makeToolResult (out);
    }

    if (name == "bat_compose_midi")
    {
        const double bpm = juce::jlimit (40.0, 240.0, (double) propDef (args, "bpm", 120.0));
        const double bars = juce::jlimit (0.25, 64.0, (double) propDef (args, "bars", 4.0));
        const juce::String patName = propDef (args, "name", "AI Pattern").toString();
        const auto notesVar = propDef (args, "notes");
        if (! notesVar.isArray() || notesVar.getArray()->isEmpty())
            return makeErrorPayload ("notes array must be non-empty");

        const auto* arr = notesVar.getArray();
        std::vector<mcp::PatternNote> pNotes;
        pNotes.reserve ((size_t) arr->size());

        constexpr int ppq = 960;
        juce::MidiMessageSequence seq;
        seq.addEvent (juce::MidiMessage::tempoMetaEvent ((int) std::lround (60000000.0 / bpm)), 0.0);
        seq.addEvent (juce::MidiMessage::textMetaEvent (3, patName), 0.0);

        for (const auto& nv : *arr)
        {
            const int pitch = juce::jlimit (0, 127, (int) propDef (nv, "pitch", 60));
            const double startBeat = std::max (0.0, (double) propDef (nv, "start_beat", 0.0));
            const double durBeats = juce::jlimit (0.05, 32.0, (double) propDef (nv, "dur_beats", 0.5));
            const int vel = juce::jlimit (1, 127, (int) propDef (nv, "velocity", 100));
            const int ch = juce::jlimit (1, 16, (int) propDef (nv, "channel", 1));

            seq.addEvent (juce::MidiMessage::noteOn (ch, pitch, (juce::uint8) vel), startBeat * ppq);
            seq.addEvent (juce::MidiMessage::noteOff (ch, pitch), (startBeat + durBeats) * ppq);

            if ((int) pNotes.size() < mcp::kMaxPatternNotes)
            {
                mcp::PatternNote pn;
                pn.pitch = (uint8_t) pitch;
                pn.velocity = (uint8_t) vel;
                pn.channel = (uint16_t) ch;
                pn.startBeatX1000 = (int32_t) std::lround (startBeat * 1000.0);
                pn.durBeatX1000 = (int32_t) std::lround (durBeats * 1000.0);
                pNotes.push_back (pn);
            }
        }
        seq.sort();
        seq.updateMatchedPairs();

        auto out = makeObj();
        setProp (out, "ok", true);
        setProp (out, "name", patName);
        setProp (out, "bpm", bpm);
        setProp (out, "bars", bars);
        setProp (out, "note_count", (int) pNotes.size());

        const juce::String midiPath = propDef (args, "output_midi_path", "").toString();
        if (midiPath.isNotEmpty())
        {
            juce::MidiFile mf;
            mf.setTicksPerQuarterNote (ppq);
            mf.addTrack (seq);
            juce::File outFile (midiPath);
            outFile.getParentDirectory().createDirectory();
            outFile.deleteFile();
            if (auto os = outFile.createOutputStream())
            {
                mf.writeTo (*os);
                setProp (out, "midi_file", outFile.getFullPathName());
            }
            else
            {
                return makeErrorPayload ("Failed to write MIDI file: " + midiPath);
            }
        }

        if ((bool) propDef (args, "push_to_bat2_live", false))
        {
            bridge.publishPattern (patName.toRawUTF8(), bpm, bars * 4.0, pNotes.data(), (int) pNotes.size(), -1, true);
            setProp (out, "pushed_to_bat2_live", true);
            annotateTargets (out, 2, -1);
        }

        const juce::String bridgeJsonPath = propDef (args, "daw_bridge_json", "").toString();
        if (bridgeJsonPath.isNotEmpty())
        {
            auto bj = makeObj();
            setProp (bj, "name", patName);
            setProp (bj, "bpm", bpm);
            setProp (bj, "bars", bars);
            setProp (bj, "midi_file", midiPath);
            setProp (bj, "notes", notesVar);
            juce::File bf (bridgeJsonPath);
            bf.getParentDirectory().createDirectory();
            bf.replaceWithText (juce::JSON::toString (bj, true));
            setProp (out, "daw_bridge_json", bf.getFullPathName());
        }
        return makeToolResult (out);
    }

    if (name == "bat2_clear_pattern")
    {
        bridge.clearPattern();
        auto out = makeObj();
        setProp (out, "ok", true);
        setProp (out, "pattern_cleared", true);
        return makeToolResult (out);
    }

    if (name == "bat_analyze_audio")
    {
        const juce::String inPath = propDef (args, "input_path", "").toString();
        std::vector<float> l, r;
        double sr = 48000.0;
        juce::String err;
        if (! loadAudioFile (fm, inPath, l, r, sr, err))
            return makeErrorPayload (err);

        const auto st = measureAudio (l, r, sr);
        std::vector<float> mono (l.size());
        for (size_t i = 0; i < l.size(); ++i)
            mono[i] = 0.5f * (l[i] + r[i]);

        const auto info = sampler::analyseSample (mono.data(), (int) mono.size(), sr);
        const auto feats = sampler::measureSound (mono.data(), (int64_t) mono.size(), sr, info.note);
        const auto scTag = sampler::classifySound (feats, info.note);
        const auto tc = dsp::classifyTrackName (juce::File (inPath).getFileNameWithoutExtension().toStdString());

        auto out = makeObj();
        setProp (out, "ok", true);
        setProp (out, "sample_rate", sr);
        setProp (out, "duration_sec", (double) l.size() / sr);
        setProp (out, "lufs", st.lufs);
        setProp (out, "true_peak_db", st.truePeakDb);
        setProp (out, "rms_db", st.rmsDb);
        setProp (out, "crest_db", st.crestDb);
        setProp (out, "bpm", (double) info.bpm);
        setProp (out, "key", keyName (info.keyTonic));
        setProp (out, "is_minor", info.keyMinor);
        setProp (out, "detected_midi_note", (double) info.note);
        setProp (out, "sound_class", tagNameStr (scTag));
        setProp (out, "suggested_bus", (int) tc.bus);
        return makeToolResult (out);
    }

    if (name == "bat_render_mix")
    {
        const juce::String inPath = propDef (args, "input_path", "").toString();
        const juce::String outPath = propDef (args, "output_path", "").toString();
        const juce::String modKey = propDef (args, "module_key", "eq").toString();
        const juce::String presetName = propDef (args, "preset_name", "").toString();

        // Design-by-Contract: NEVER overwrite input audio file.
        if (juce::File (inPath) == juce::File (outPath))
            return makeErrorPayload ("Refusing to overwrite input_path; specify a distinct output_path.");

        const int modIdx = dsp::moduleIndexForKey (modKey.toRawUTF8());
        if (modIdx < 0)
            return makeErrorPayload ("Unknown BAT1 module_key: " + modKey);

        std::vector<float> l, r;
        double sr = 48000.0;
        juce::String err;
        if (! loadAudioFile (fm, inPath, l, r, sr, err))
            return makeErrorPayload (err);

        const auto before = measureAudio (l, r, sr);
        const auto& info = dsp::moduleRegistry()[(size_t) modIdx];
        auto mod = info.create();
        mod->prepare (sr, 512, 2);

        std::vector<float> vals (info.params.size(), 0.0f);
        for (size_t i = 0; i < info.params.size(); ++i)
            vals[i] = info.params[i].def;

        if (presetName.isNotEmpty())
        {
            for (const auto& pr : dsp::modulePresets())
            {
                if (std::strcmp (pr.moduleKey, info.key) == 0
                    && juce::String::fromUTF8 (pr.name).containsIgnoreCase (presetName))
                {
                    for (const auto& [id, v] : pr.values)
                        for (size_t i = 0; i < info.params.size(); ++i)
                            if (std::strcmp (info.params[i].id, id) == 0)
                                vals[i] = v;
                    break;
                }
            }
        }

        dsp::ProcessContext ctx;
        ctx.playing = true;
        const int n = (int) l.size();
        for (int off = 0; off < n; off += 512)
        {
            const int bs = std::min (512, n - off);
            float* ptrs[2] = { l.data() + off, r.data() + off };
            mod->process (vals.data(), ctx, ptrs, 2, bs);
        }

        const auto after = measureAudio (l, r, sr);
        if (! saveWav24 (outPath, l, r, sr, err))
            return makeErrorPayload (err);

        auto out = makeObj();
        setProp (out, "ok", true);
        setProp (out, "module", modKey);
        setProp (out, "output_path", outPath);
        setProp (out, "before_lufs", before.lufs);
        setProp (out, "after_lufs", after.lufs);
        setProp (out, "before_true_peak_db", before.truePeakDb);
        setProp (out, "after_true_peak_db", after.truePeakDb);
        return makeToolResult (out);
    }

    if (name == "bat_zai_auto_tune")
    {
        const juce::String inPath = propDef (args, "input_path", "").toString();
        const juce::String outPath = propDef (args, "output_path", "").toString();
        if (juce::File (inPath) == juce::File (outPath))
            return makeErrorPayload ("Refusing to overwrite input_path; specify a distinct output_path.");

        const int key = juce::jlimit (0, 11, (int) propDef (args, "key", 0));
        const int scaleIdx = juce::jlimit (0, 6, (int) propDef (args, "scale", 0));
        const float strength = juce::jlimit (0.0f, 1.0f, (float) propDef (args, "strength", 0.85));
        const float vibScale = juce::jlimit (0.0f, 1.5f, (float) propDef (args, "vibrato_scale", 0.75));

        std::vector<float> l, r;
        double sr = 48000.0;
        juce::String err;
        if (! loadAudioFile (fm, inPath, l, r, sr, err))
            return makeErrorPayload (err);

        std::vector<float> mono (l.size());
        for (size_t i = 0; i < l.size(); ++i)
            mono[i] = 0.5f * (l[i] + r[i]);

        dsp::VocalPitchEditor vpe;
        vpe.analyze (mono.data(), (int) mono.size(), sr);
        const int maskBits = dsp::scaleMask (scaleIdx);
        for (auto& b : vpe.getBlobs())
        {
            b.targetMidi = (float) dsp::nearestScaleNote (b.medianMidi, key, maskBits);
            b.pitchCenter = strength;
            b.vibratoScale = vibScale;
        }
        std::vector<float> tuned;
        vpe.render (tuned);
        if (! saveWav24 (outPath, tuned, tuned, sr, err))
            return makeErrorPayload (err);

        auto out = makeObj();
        setProp (out, "ok", true);
        setProp (out, "output_path", outPath);
        setProp (out, "blobs_tuned", (int) vpe.getBlobs().size());
        setProp (out, "key", keyName (key));
        return makeToolResult (out);
    }

    if (name == "bat2_slice_and_classify")
    {
        const juce::String inPath = propDef (args, "input_path", "").toString();
        const float sens = juce::jlimit (0.0f, 1.0f, (float) propDef (args, "sensitivity", 0.5));
        std::vector<float> l, r;
        double sr = 48000.0;
        juce::String err;
        if (! loadAudioFile (fm, inPath, l, r, sr, err))
            return makeErrorPayload (err);

        std::vector<float> mono (l.size());
        for (size_t i = 0; i < l.size(); ++i)
            mono[i] = 0.5f * (l[i] + r[i]);

        const auto cuts = sampler::detectTransients (mono.data(), (int64_t) mono.size(), sr, sens);
        juce::Array<juce::var> slices;
        for (size_t i = 0; i < cuts.size(); ++i)
        {
            const int64_t s0 = cuts[i];
            const int64_t s1 = (i + 1 < cuts.size()) ? cuts[i + 1] : (int64_t) mono.size();
            const int64_t len = std::max<int64_t> (0, s1 - s0);
            sampler::Tag scTag = sampler::Tag::Other;
            if (len > 64)
            {
                const auto f = sampler::measureSound (mono.data() + s0, len, sr, -1.0f);
                scTag = sampler::classifySound (f, -1.0f);
            }
            auto sl = makeObj();
            setProp (sl, "index", (int) i);
            setProp (sl, "start_sample", (int) s0);
            setProp (sl, "end_sample", (int) s1);
            setProp (sl, "start_sec", (double) s0 / sr);
            setProp (sl, "class", tagNameStr (scTag));
            slices.add (sl);
        }
        auto out = makeObj();
        setProp (out, "ok", true);
        setProp (out, "slice_count", slices.size());
        setProp (out, "slices", slices);
        return makeToolResult (out);
    }

    if (name == "bat2_stretch_pitch")
    {
        const juce::String inPath = propDef (args, "input_path", "").toString();
        const juce::String outPath = propDef (args, "output_path", "").toString();
        if (juce::File (inPath) == juce::File (outPath))
            return makeErrorPayload ("Refusing to overwrite input_path; specify a distinct output_path.");

        const juce::String modeStr = propDef (args, "mode", "tonal").toString().toLowerCase();
        sampler::StretchJob job;
        if (modeStr == "beat") job.mode = sampler::StretchMode::Beat;
        else if (modeStr == "voice") job.mode = sampler::StretchMode::Voice;
        else if (modeStr == "grain") job.mode = sampler::StretchMode::Grain;
        else job.mode = sampler::StretchMode::Tonal;
        job.timeRatio = juce::jlimit (0.25, 4.0, (double) propDef (args, "time_ratio", 1.0));
        job.semitones = juce::jlimit (-12.0, 12.0, (double) propDef (args, "semitones", 0.0));

        std::vector<float> l, r;
        double sr = 48000.0;
        juce::String err;
        if (! loadAudioFile (fm, inPath, l, r, sr, err))
            return makeErrorPayload (err);

        std::vector<float> inCh[2] = { l, r };
        std::vector<float> outCh[2];
        if (! sampler::renderStretch (inCh, 2, (int64_t) l.size(), sr, job, outCh))
            return makeErrorPayload ("Stretch engine returned false (input too short or invalid).");
        if (! saveWav24 (outPath, outCh[0], outCh[1], sr, err))
            return makeErrorPayload (err);

        auto out = makeObj();
        setProp (out, "ok", true);
        setProp (out, "output_path", outPath);
        setProp (out, "out_samples", (int) outCh[0].size());
        setProp (out, "out_duration_sec", (double) outCh[0].size() / sr);
        return makeToolResult (out);
    }

    if (name == "bat2_build_sfz_kit")
    {
        const juce::File dir (propDef (args, "samples_dir", "").toString());
        const juce::File outSfz (propDef (args, "output_sfz_path", "").toString());
        const bool chromatic = (bool) propDef (args, "chromatic", false);
        if (! dir.isDirectory())
            return makeErrorPayload ("samples_dir is not a valid folder");

        auto files = dir.findChildFiles (juce::File::findFiles, false, "*.wav;*.mp3;*.aiff;*.flac");
        files.sort();
        if (files.isEmpty())
            return makeErrorPayload ("No audio files found in samples_dir");

        juce::String sfz;
        sfz << "// Generated by BepAnhTrungMCP\n<group>\n";
        int curKey = 36; // C2
        int mapped = 0;
        for (const auto& f : files)
        {
            if (curKey > 120)
                break;
            int root = curKey;
            if (chromatic)
            {
                std::vector<float> l, r;
                double sr = 48000.0;
                juce::String err;
                if (loadAudioFile (fm, f.getFullPathName(), l, r, sr, err))
                {
                    std::vector<float> mono (l.size());
                    for (size_t i = 0; i < l.size(); ++i) mono[i] = 0.5f * (l[i] + r[i]);
                    const auto info = sampler::analyseSample (mono.data(), (int) mono.size(), sr);
                    if (info.note >= 24.0f && info.note <= 108.0f)
                        root = (int) std::lround (info.note);
                }
            }
            const juce::String rel = f.getRelativePathFrom (outSfz.getParentDirectory()).replaceCharacter ('\\', '/');
            sfz << "<region> sample=" << rel << " pitch_keycenter=" << root
                << " lokey=" << root << " hikey=" << root << "\n";
            ++curKey;
            ++mapped;
        }
        outSfz.getParentDirectory().createDirectory();
        if (! outSfz.replaceWithText (sfz))
            return makeErrorPayload ("Failed to write SFZ file: " + outSfz.getFullPathName());

        auto out = makeObj();
        setProp (out, "ok", true);
        setProp (out, "sfz_path", outSfz.getFullPathName());
        setProp (out, "regions", mapped);
        return makeToolResult (out);
    }

    return makeErrorPayload ("Unknown tool: " + name);
}
} // namespace

int main()
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();

    std::ios::sync_with_stdio (false);
    std::cin.tie (nullptr);

    std::string line;
    while (std::getline (std::cin, line))
    {
        if (! line.empty() && line.back() == '\r')
            line.pop_back();
        if (line.empty())
            continue;

        const juce::var req = juce::JSON::parse (juce::String::fromUTF8 (line.c_str()));
        if (! req.isObject())
            continue;

        const juce::var id = propDef (req, "id");
        const juce::String method = propDef (req, "method", "").toString();
        const juce::var params = propDef (req, "params");

        // Notifications have no "id" -> do not reply.
        if (id.isVoid() || id.isUndefined())
            continue;

        auto resp = makeObj();
        setProp (resp, "jsonrpc", "2.0");
        setProp (resp, "id", id);

        if (method == "initialize")
        {
            auto res = makeObj();
            setProp (res, "protocolVersion", kProtocolVersion);
            auto caps = makeObj();
            setProp (caps, "tools", makeObj());
            setProp (res, "capabilities", caps);
            auto si = makeObj();
            setProp (si, "name", kServerName);
            setProp (si, "version", kServerVersion);
            setProp (res, "serverInfo", si);
            setProp (resp, "result", res);
        }
        else if (method == "ping")
        {
            setProp (resp, "result", makeObj());
        }
        else if (method == "tools/list")
        {
            setProp (resp, "result", buildToolsList());
        }
        else if (method == "tools/call")
        {
            const juce::String toolName = propDef (params, "name", "").toString();
            const juce::var toolArgs = propDef (params, "arguments");
            setProp (resp, "result", handleToolCall (fm, toolName, toolArgs));
        }
        else
        {
            auto errObj = makeObj();
            setProp (errObj, "code", -32601);
            setProp (errObj, "message", "Method not found: " + method);
            setProp (resp, "error", errObj);
        }

        const juce::String compact = juce::JSON::toString (resp, true);
        std::cout << compact.toRawUTF8() << "\n" << std::flush;
    }
    return 0;
}
