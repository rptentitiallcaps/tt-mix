#include "Parameters.h"

namespace ttmix
{
juce::String moduleName (int moduleId)
{
    switch (moduleId)
    {
        case moduleEq: return "EQ";
        case moduleComp: return "Compressor";
        case moduleLimiter: return "Limiter";
        default: return {};
    }
}

juce::StringArray roleNames()
{
    return { "Vocal", juce::String::fromUTF8 ("Nh\xe1\xba\xa1" "c c\xe1\xbb\xa5"), "Bus", "Master" };
}

namespace
{
using namespace juce;

String formatHz (float v, int)
{
    return v >= 1000.0f ? String (v / 1000.0f, v >= 10000.0f ? 1 : 2) + " kHz" : String (juce::roundToInt (v)) + " Hz";
}

String formatDb (float v, int) { return String (v, 1) + " dB"; }
String formatMs (float v, int) { return v < 10.0f ? String (v, 1) + " ms" : String (juce::roundToInt (v)) + " ms"; }
String formatRatio (float v, int) { return String (v, 1) + ":1"; }
String formatPercent (float v, int) { return String (juce::roundToInt (v)) + " %"; }
String formatQ (float v, int) { return String (v, 2); }

float parseNumber (const String& text) { return text.retainCharacters ("-0123456789.").getFloatValue(); }

float parseHz (const String& text)
{
    const auto lower = text.toLowerCase();
    const float v = parseNumber (text);
    return lower.contains ("k") ? v * 1000.0f : v;
}

NormalisableRange<float> skewedRange (float lo, float hi, float centre)
{
    NormalisableRange<float> r (lo, hi);
    r.setSkewForCentre (centre);
    return r;
}

std::unique_ptr<AudioParameterFloat> makeFloat (const String& id, const String& name, NormalisableRange<float> range,
                                                float def, String (*format) (float, int), float (*parse) (const String&) = parseNumber)
{
    return std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, range, def,
                                                   AudioParameterFloatAttributes()
                                                       .withStringFromValueFunction (format)
                                                       .withValueFromStringFunction (parse));
}

std::unique_ptr<AudioParameterBool> makeBool (const String& id, const String& name, bool def)
{
    return std::make_unique<AudioParameterBool> (ParameterID { id, 1 }, name, def);
}
} // namespace

AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
{
    AudioProcessorValueTreeState::ParameterLayout layout;

    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { ids::role, 1 }, "Role", roleNames(), 0));
    layout.add (makeBool (ids::bypass, "Bypass", false));
    layout.add (makeFloat (ids::inGain, "Input Gain", { -24.0f, 24.0f, 0.1f }, 0.0f, formatDb));
    layout.add (makeFloat (ids::outGain, "Output Gain", { -24.0f, 24.0f, 0.1f }, 0.0f, formatDb));
    layout.add (makeBool (ids::phaseInvert, "Phase Invert", false));
    layout.add (makeBool (ids::mono, "Mono", false));

    layout.add (makeBool (ids::eqOn, "EQ On", true));
    for (int b = 0; b < 8; ++b)
    {
        const auto& d = eqBandDefaults[b];
        const String prefix = "EQ " + String (d.shortName) + " ";
        layout.add (makeBool (ids::eqBand (b, "on"), prefix + "On", d.on));
        layout.add (makeFloat (ids::eqBand (b, "freq"), prefix + "Freq", skewedRange (20.0f, 20000.0f, 632.0f), d.freq, formatHz, parseHz));
        layout.add (makeFloat (ids::eqBand (b, "gain"), prefix + "Gain", { -18.0f, 18.0f, 0.1f }, 0.0f, formatDb));
        layout.add (makeFloat (ids::eqBand (b, "q"), prefix + "Q", skewedRange (0.1f, 10.0f, 1.0f), d.q, formatQ));
    }

    layout.add (makeBool (ids::compOn, "Comp On", true));
    layout.add (makeFloat (ids::compThreshold, "Comp Threshold", { -60.0f, 0.0f, 0.1f }, -18.0f, formatDb));
    layout.add (makeFloat (ids::compRatio, "Comp Ratio", skewedRange (1.0f, 20.0f, 4.0f), 3.0f, formatRatio));
    layout.add (makeFloat (ids::compAttack, "Comp Attack", skewedRange (0.1f, 100.0f, 10.0f), 10.0f, formatMs));
    layout.add (makeFloat (ids::compRelease, "Comp Release", skewedRange (10.0f, 1000.0f, 100.0f), 100.0f, formatMs));
    layout.add (makeFloat (ids::compKnee, "Comp Knee", { 0.0f, 24.0f, 0.1f }, 6.0f, formatDb));
    layout.add (makeFloat (ids::compMakeup, "Comp Makeup", { -12.0f, 24.0f, 0.1f }, 0.0f, formatDb));
    layout.add (makeFloat (ids::compMix, "Comp Mix", { 0.0f, 100.0f, 1.0f }, 100.0f, formatPercent));

    layout.add (makeBool (ids::limOn, "Limiter On", true));
    layout.add (makeFloat (ids::limInput, "Limiter Input", { 0.0f, 24.0f, 0.1f }, 0.0f, formatDb));
    layout.add (makeFloat (ids::limCeiling, "Limiter Ceiling", { -12.0f, 0.0f, 0.1f }, -1.0f, formatDb));
    layout.add (makeFloat (ids::limRelease, "Limiter Release", skewedRange (1.0f, 500.0f, 50.0f), 50.0f, formatMs));

    return layout;
}
} // namespace ttmix
