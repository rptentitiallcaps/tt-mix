#include "PresetManager.h"
#include "PluginProcessor.h"

namespace ttmix
{
namespace
{
const juce::String presetExtension { ".ttpreset" };

juce::String utf8 (const char* s) { return juce::String::fromUTF8 (s); }
} // namespace

PresetManager::PresetManager (TTMixProcessor& p)
    : processor (p), factory (makeFactoryPresets()), currentName (utf8 ("M\xe1\xba\xb7" "c \xc4\x91\xe1\xbb\x8b" "nh"))
{
}

juce::File PresetManager::userPresetFolder()
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
        .getChildFile ("TT Mix")
        .getChildFile ("Presets");
}

std::vector<PresetManager::FactoryPreset> PresetManager::makeFactoryPresets()
{
    using namespace ids;
    const int vocal = (int) Role::Vocal, instrument = (int) Role::Instrument, bus = (int) Role::Bus, master = (int) Role::Master;

    // Names use plain Vietnamese with diacritics (UTF-8).
    return {
        { utf8 ("M\xe1\xba\xb7" "c \xc4\x91\xe1\xbb\x8b" "nh"), -1, {}, "eq,comp,lim" },

        { utf8 ("Vocal Rap - C\xc6\xa1 b\xe1\xba\xa3n"), vocal,
          { { eqBand (0, "on"), 1 }, { eqBand (0, "freq"), 90 },
            { eqBand (1, "freq"), 200 }, { eqBand (1, "gain"), -1.5f },
            { eqBand (2, "freq"), 300 }, { eqBand (2, "gain"), -2.0f }, { eqBand (2, "q"), 1.2f },
            { eqBand (4, "freq"), 3000 }, { eqBand (4, "gain"), 2.0f },
            { eqBand (6, "freq"), 10000 }, { eqBand (6, "gain"), 2.5f },
            { compThreshold, -20 }, { compRatio, 4 }, { compAttack, 5 }, { compRelease, 80 },
            { compKnee, 6 }, { compMakeup, 4 },
            { limCeiling, -1 } },
          "eq,comp,lim" },

        { utf8 ("Vocal Hook - S\xc3\xa1ng"), vocal,
          { { eqBand (0, "on"), 1 }, { eqBand (0, "freq"), 100 },
            { eqBand (2, "freq"), 300 }, { eqBand (2, "gain"), -2.5f },
            { eqBand (5, "freq"), 5000 }, { eqBand (5, "gain"), 1.5f },
            { eqBand (6, "freq"), 12000 }, { eqBand (6, "gain"), 4.0f },
            { compThreshold, -24 }, { compRatio, 3 }, { compAttack, 10 }, { compRelease, 120 }, { compMakeup, 5 },
            { limCeiling, -1 } },
          "eq,comp,lim" },

        { utf8 ("Adlib - M\xe1\xbb\x8f" "ng"), vocal,
          { { eqBand (0, "on"), 1 }, { eqBand (0, "freq"), 250 },
            { eqBand (7, "on"), 1 }, { eqBand (7, "freq"), 8000 },
            { eqBand (3, "freq"), 1500 }, { eqBand (3, "gain"), 3.0f },
            { compThreshold, -25 }, { compRatio, 6 }, { compAttack, 3 }, { compRelease, 60 }, { compMakeup, 6 },
            { limCeiling, -1 } },
          "eq,comp,lim" },

        { utf8 ("808 - D\xc3\xa0y"), instrument,
          { { eqBand (0, "on"), 1 }, { eqBand (0, "freq"), 25 },
            { eqBand (1, "freq"), 60 }, { eqBand (1, "gain"), 2.0f },
            { eqBand (2, "freq"), 250 }, { eqBand (2, "gain"), -3.0f },
            { compThreshold, -18 }, { compRatio, 4 }, { compAttack, 20 }, { compRelease, 150 }, { compMakeup, 3 },
            { limCeiling, -1 } },
          "eq,comp,lim" },

        { utf8 ("Beat - G\xe1\xbb\x8dn"), instrument,
          { { eqBand (0, "on"), 1 }, { eqBand (0, "freq"), 30 },
            { eqBand (2, "freq"), 400 }, { eqBand (2, "gain"), -2.0f },
            { eqBand (6, "gain"), 1.5f },
            { compThreshold, -16 }, { compRatio, 2 }, { compAttack, 30 }, { compRelease, 200 }, { compMakeup, 1.5f },
            { limCeiling, -1 } },
          "eq,comp,lim" },

        { utf8 ("Bus Tr\xe1\xbb\x91ng - Keo d\xc3\xadnh"), bus,
          { { compThreshold, -18 }, { compRatio, 2 }, { compAttack, 30 }, { compRelease, 100 },
            { compKnee, 6 }, { compMakeup, 2 }, { compMix, 70 },
            { limCeiling, -1 } },
          "comp,eq,lim" },

        { utf8 ("Master - An to\xc3\xa0n"), master,
          { { compThreshold, -12 }, { compRatio, 1.5f }, { compAttack, 30 }, { compRelease, 200 }, { compMakeup, 1 },
            { limCeiling, -1 }, { limInput, 3 } },
          "eq,comp,lim" },

        { utf8 ("Master - L\xe1\xbb\x9bn (streaming)"), master,
          { { compThreshold, -14 }, { compRatio, 2 }, { compAttack, 30 }, { compRelease, 150 }, { compMakeup, 1 },
            { limCeiling, -1 }, { limInput, 6 } },
          "eq,comp,lim" },
    };
}

juce::Array<PresetManager::Entry> PresetManager::getPresets (int role) const
{
    juce::Array<Entry> list;

    for (size_t i = 0; i < factory.size(); ++i)
        if (factory[i].role < 0 || factory[i].role == role)
            list.add ({ factory[i].name, true, (int) i, {} });

    const auto folder = userPresetFolder();
    if (folder.isDirectory())
    {
        auto files = folder.findChildFiles (juce::File::findFiles, false, "*" + presetExtension);
        files.sort();
        for (const auto& f : files)
        {
            if (auto xml = juce::XmlDocument::parse (f))
            {
                const int presetRole = xml->getIntAttribute ("presetRole", -1);
                if (presetRole < 0 || presetRole == role)
                    list.add ({ xml->getStringAttribute ("presetName", f.getFileNameWithoutExtension()), false, -1, f });
            }
        }
    }

    return list;
}

void PresetManager::applyFactory (const FactoryPreset& preset)
{
    auto& apvts = processor.getApvts();

    for (auto* p : processor.getParameters())
    {
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p))
        {
            if (ranged->getParameterID() == ids::role)
                continue;
            ranged->setValueNotifyingHost (ranged->getDefaultValue());
        }
    }

    for (const auto& [id, value] : preset.values)
        if (auto* param = apvts.getParameter (id))
            param->setValueNotifyingHost (param->convertTo0to1 (value));

    processor.setModuleOrder (TTMixProcessor::parseOrder (preset.order));
}

bool PresetManager::load (const Entry& entry)
{
    processor.getUndoManager().beginNewTransaction();

    if (entry.factory)
    {
        if (! juce::isPositiveAndBelow (entry.factoryIndex, (int) factory.size()))
            return false;
        applyFactory (factory[(size_t) entry.factoryIndex]);
    }
    else
    {
        auto xml = juce::XmlDocument::parse (entry.file);
        if (xml == nullptr || ! processor.loadStateFromXml (*xml, true))
            return false;
    }

    currentName = entry.name;
    return true;
}

bool PresetManager::saveUserPreset (const juce::String& name)
{
    const auto trimmed = name.trim();
    if (trimmed.isEmpty())
        return false;

    const auto folder = userPresetFolder();
    if (! folder.createDirectory())
        return false;

    auto xml = processor.createStateXml();
    if (xml == nullptr)
        return false;

    xml->setAttribute ("presetName", trimmed);
    xml->setAttribute ("presetRole", processor.getRole());

    const auto file = folder.getChildFile (juce::File::createLegalFileName (trimmed) + presetExtension);
    if (! xml->writeTo (file))
        return false;

    currentName = trimmed;
    return true;
}
} // namespace ttmix
