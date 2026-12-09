#include "Parameters.h"
#include "dsp/MixRules.h"

namespace ttmix {
namespace {
using namespace juce;

String utf8(const char *s) { return String::fromUTF8(s); }

float parseNumber(const String &text) {
  return text.retainCharacters("-0123456789.").getFloatValue();
}

float parseHz(const String &text) {
  const float v = parseNumber(text);
  return text.toLowerCase().contains("k") ? v * 1000.0f : v;
}

std::unique_ptr<RangedAudioParameter> makeParam(const dsp::ParamSpec &s) {
  using dsp::Unit;

  if (s.unit == Unit::Toggle)
    return std::make_unique<AudioParameterBool>(ParameterID{s.id, 1}, s.name,
                                                s.def > 0.5f);

  if (s.unit == Unit::Choice) {
    auto items = StringArray::fromTokens(utf8(s.choices), "|", {});
    return std::make_unique<AudioParameterChoice>(
        ParameterID{s.id, 1}, s.name, items,
        jlimit(0, items.size() - 1, roundToInt(s.def)));
  }

  NormalisableRange<float> range(s.min, s.max, s.step);
  if (s.centre > 0.0f)
    range.setSkewForCentre(s.centre);
  else if (s.unit == Unit::Hz && s.min > 0.0f)
    range.setSkewForCentre(std::sqrt(s.min * s.max));

  const auto unit = s.unit;
  return std::make_unique<AudioParameterFloat>(
      ParameterID{s.id, 1}, s.name, range, s.def,
      AudioParameterFloatAttributes()
          .withStringFromValueFunction(
              [unit](float v, int) { return formatValue(unit, v); })
          .withValueFromStringFunction([unit](const String &t) {
            return unit == Unit::Hz ? parseHz(t) : parseNumber(t);
          }));
}
} // namespace

String formatValue(dsp::Unit unit, float v) {
  using dsp::Unit;
  switch (unit) {
  case Unit::Db:
    return String(v, 1) + " dB";
  case Unit::Hz:
    return v >= 1000.0f ? String(v / 1000.0f, v >= 10000.0f ? 1 : 2) + " kHz"
                        : String(roundToInt(v)) + " Hz";
  case Unit::Ms:
    return v < 10.0f ? String(v, 1) + " ms" : String(roundToInt(v)) + " ms";
  case Unit::Seconds:
    return String(v, 2) + " s";
  case Unit::Percent:
    return String(roundToInt(v)) + " %";
  case Unit::Ratio:
    return String(v, 1) + ":1";
  case Unit::Semitones:
    return (v > 0.04f ? "+" : "") + String(v, 1) + " st";
  case Unit::Cents:
    return String(roundToInt(v)) + " ct";
  case Unit::Q:
    return String(v, 2);
  case Unit::Integer:
    return (v > 0.5f ? "+" : "") + String(roundToInt(v));
  case Unit::None:
  case Unit::Choice:
  case Unit::Toggle:
  default:
    return String(v, 2);
  }
}

String moduleName(int index) {
  return isPositiveAndBelow(index, numModules())
             ? utf8(modules()[(size_t)index].name)
             : String();
}

String categoryName(dsp::Category c) {
  using dsp::Category;
  switch (c) {
  case Category::Core:
    return utf8("C\xc6\xa1 b\xe1\xba\xa3n");
  case Category::Vocal:
    return "Vocal";
  case Category::Dynamics:
    return utf8("\xc4\x90\xe1\xbb\x99ng (Dynamics)");
  case Category::Tone:
    return utf8("M\xc3\xa0u ti\xe1\xba\xbfng (Tone)");
  case Category::Space:
    return utf8("Kh\xc3\xb4ng gian (Space)");
  case Category::Creative:
    return utf8("S\xc3\xa1ng t\xe1\xba\xa1o (FX)");
  case Category::Pitch:
    return utf8("Cao \xc4\x91\xe1\xbb\x99 (Pitch)");
  case Category::Master:
    return "Bus / Master";
  case Category::Utility:
    return utf8("Ti\xe1\xbb\x87n \xc3\xad"
                "ch");
  default:
    return {};
  }
}

StringArray roleNames() {
  return {"Vocal",
          utf8("Nh\xe1\xba\xa1"
               "c c\xe1\xbb\xa5"),
          "Bus", "Master"};
}

StringArray instrumentNames() {
  StringArray names;
  for (const auto *n : dsp::rules::instrumentNames())
    names.add(utf8(n));
  return names;
}

StringArray genreNames() {
  StringArray names;
  for (const auto *n : dsp::rules::genreNames())
    names.add(utf8(n));
  return names;
}

AudioProcessorValueTreeState::ParameterLayout createParameterLayout() {
  AudioProcessorValueTreeState::ParameterLayout layout;

  layout.add(std::make_unique<AudioParameterChoice>(ParameterID{ids::role, 1},
                                                    "Role", roleNames(), 0));
  layout.add(std::make_unique<AudioParameterBool>(ParameterID{ids::bypass, 1},
                                                  "Bypass", false));
  // Added after release: older projects simply load with the generic
  // instrument.
  layout.add(std::make_unique<AudioParameterChoice>(
      ParameterID{ids::instrument, 1}, "Instrument", instrumentNames(), 0));
  // Master tonal target for the frequency map; only read by the UI.
  layout.add(std::make_unique<AudioParameterChoice>(ParameterID{ids::genre, 1},
                                                    "Genre", genreNames(), 0));
  layout.add(makeParam(
      dsp::P::db("in_gain", "Input Gain", "Input", -24.0f, 24.0f, 0.0f)));
  layout.add(makeParam(
      dsp::P::db("out_gain", "Output Gain", "Output", -24.0f, 24.0f, 0.0f)));
  layout.add(std::make_unique<AudioParameterBool>(
      ParameterID{ids::phaseInvert, 1}, "Phase Invert", false));
  layout.add(std::make_unique<AudioParameterBool>(ParameterID{ids::mono, 1},
                                                  "Mono", false));

  for (const auto &m : modules()) {
    layout.add(std::make_unique<AudioParameterBool>(
        ParameterID{m.onId, 1}, String(m.hostName) + " On", m.onDefault));
    for (const auto &spec : m.params)
      layout.add(makeParam(spec));
  }

    // 3D Spatial Mixing Stage (added cleanly; old projects load with space_on = false).
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { ids::spaceOn, 1 }, "3D Space On", false));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ids::spaceX, 1 }, "3D Space X",
                                                       NormalisableRange<float> (-1.0f, 1.0f, 0.005f), 0.0f));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ids::spaceY, 1 }, "3D Space Y",
                                                       NormalisableRange<float> (0.06f, 1.0f, 0.005f), 0.22f));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ids::spaceZ, 1 }, "3D Space Z",
                                                       NormalisableRange<float> (-45.0f, 90.0f, 1.0f), 0.0f));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { ids::spaceRoom, 1 }, "3D Space Room",
                                                        StringArray { "Dry", "Studio", "Stage", "Hall" }, 1));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ids::spaceRoomAmt, 1 }, "3D Space Room Amt",
                                                       NormalisableRange<float> (0.0f, 100.0f, 1.0f), 45.0f));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { ids::spaceMode, 1 }, "3D Space Mode",
                                                        StringArray { "Headphone 3D", "Speaker Stereo" }, 0));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ids::spaceMix, 1 }, "3D Space Mix",
                                                       NormalisableRange<float> (0.0f, 100.0f, 1.0f), 100.0f));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ids::spaceOrbit, 1 }, "3D Space Orbit",
                                                       NormalisableRange<float> (0.0f, 100.0f, 1.0f), 0.0f));

  return layout;
}
} // namespace ttmix
