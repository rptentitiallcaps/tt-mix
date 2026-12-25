#include "PresetManager.h"
#include "PluginProcessor.h"
#include "dsp/ModulePresets.h"
#include "dsp/MixRules.h"

namespace ttmix
{
namespace
{
const juce::String presetExtension { ".ttpreset" };
const juce::String modulePresetExtension { ".ttmodule" };

juce::String utf8 (const char* s) { return juce::String::fromUTF8 (s); }
} // namespace

PresetManager::PresetManager (TTMixProcessor& p)
    : processor (p), factory (makeFactoryPresets()), currentName (utf8 ("M\xe1\xba\xb7" "c \xc4\x91\xe1\xbb\x8bnh"))
{
}

juce::File PresetManager::userPresetFolder()
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
        .getChildFile ("Bep Anh Trung")
        .getChildFile ("Presets");
}

std::vector<PresetManager::FactoryPreset> PresetManager::makeFactoryPresets()
{
    using namespace ids;
    namespace R = dsp::rules;
    const int vocal = (int) Role::Vocal, instrument = (int) Role::Instrument, bus = (int) Role::Bus, master = (int) Role::Master;

    // Names use plain Vietnamese with diacritics (UTF-8). Values use parameter IDs; any
    // parameter not listed returns to its default. `order` is the module chain.
    return {
        { utf8 ("M\xe1\xba\xb7" "c \xc4\x91\xe1\xbb\x8bnh"), -1, {}, "eq,comp,lim" },

        // ---- Vocal (all upgraded onto the v6 Studio Vocal Chain) ----
        { utf8 ("Vocal - Chu\xe1\xbb\x97i chu\xe1\xba\xa9n v6 (\xc4\x90\xe1\xba\xa7y \xc4\x91\xe1\xbb\xa7)"), vocal,
          { { "denoise_reduction", 10 }, { "denoise_threshold", 6 }, { "denoise_recover_highs", 32 }, { "denoise_highs_freq", 6500 },
            { "deplosive_amount", 55 }, { "deplosive_freq", 220 }, { "deplosive_sub", 1.5f }, { "deplosive_phase_auto", 1 },
            { "tune_flex", 25 }, { "tune_ign_vib", 1 }, { "tune_sib_bypass", 1 },
            { "rider_target", -18 }, { "rider_range", 5 }, { "rider_catch_peaks", 45 },
            { eqBand (0, "on"), 1 }, { eqBand (0, "freq"), 86 }, { "eq_hpf_slope", 1 }, { "eq_auto_hpf", 1 },
            { eqBand (2, "freq"), 280 }, { eqBand (2, "gain"), -1.2f }, { "eq_dyn1", -1.5f },
            { eqBand (4, "freq"), 3200 }, { "eq_dyn2", -1.2f },
            { compThreshold, -18 }, { compRatio, 3.5f }, { compAttack, 12 }, { compRelease, 85 }, { compMakeup, 2.5f }, { "comp_mode", 1 }, { "comp_auto_gain", 1 },
            { "deess_freq", 6500 }, { "deess_sc", 1 }, { "deess_rel", 1 }, { "deess_spectral", 60 },
            { "sat_type", 4 }, { "sat_drive", 3 }, { "sat_mix", 20 }, { "sat_dynamics", 20 },
            { "reverb_engine", 1 }, { "reverb_wet", 14 }, { "reverb_decay", 1.5f }, { "reverb_abbey", 1 }, { "reverb_deess", 1 }, { "reverb_mod", 30 },
            { "doubler_amount", 18 }, { "doubler_mode", 1 },
            { limCeiling, -1 }, { "lim_style", 2 }, { "lim_auto", 1 }, { "lim_trans_link", 40 }, { "lim_rel_link", 95 }, { "lim_dc", 1 } },
          "denoise,deplosive,tune,rider,eq,comp,deess,sat,reverb,doubler,lim" },

        { utf8 ("Vocal - Thu Live (< 2 ms)"), vocal,
          { { "gate_threshold", -48 }, { "gate_range", 18 },
            { eqBand (0, "on"), 1 }, { eqBand (0, "freq"), 90 }, { "eq_hpf_slope", 1 },
            { eqBand (2, "freq"), 280 }, { eqBand (2, "gain"), -1.5f }, { "eq_dyn1", -1.2f },
            { eqBand (4, "freq"), 3200 }, { eqBand (4, "gain"), 1.5f },
            { compThreshold, -18 }, { compRatio, 3.0f }, { compAttack, 8 }, { compRelease, 75 }, { compMakeup, 2.5f }, { "comp_mode", 1 },
            { "deess_freq", 6800 }, { "deess_threshold", -22 }, { "deess_sc", 1 }, { "deess_rel", 1 },
            { "air_band", 3 }, { "air_gain", 1.5f },
            { "sat_type", 0 }, { "sat_drive", 2.0f }, { "sat_mix", 18 },
            { "reverb_wet", 14 }, { "reverb_decay", 1.2f } },
          "gate,eq,comp,deess,air,sat,reverb" },

        { utf8 ("Vocal - Rap s\xe1\xba\xa1" "ch & ch\xe1\xba\xaf" "c"), vocal,
          { { "gate_threshold", -50 }, { "gate_range", 18 },
            { "rider_target", -17 }, { "rider_range", 5 },
            { eqBand (0, "on"), 1 }, { eqBand (0, "freq"), 95 }, { "eq_hpf_slope", 1 },
            { eqBand (2, "freq"), 290 }, { eqBand (2, "gain"), -1.8f }, { "eq_dyn1", -1.8f },
            { eqBand (4, "freq"), 3100 }, { eqBand (4, "gain"), 1.8f }, { "eq_dyn2", -1.0f },
            { compThreshold, -19 }, { compRatio, 4.0f }, { compAttack, 6 }, { compRelease, 70 }, { compMakeup, 3.5f }, { "comp_mode", 1 },
            { "opto_peak", 28 }, { "opto_gain", 2.0f },
            { "deess_freq", 6800 }, { "deess_sc", 1 }, { "deess_rel", 1 },
            { "air_band", 3 }, { "air_gain", 2.2f },
            { "sat_type", 4 }, { "sat_drive", 4.0f }, { "sat_mix", 28 },
            { limCeiling, -1 }, { "lim_auto", 1 } },
          "gate,rider,eq,comp,opto,deess,air,sat,lim" },

        { utf8 ("Vocal - Hook s\xc3\xa1ng & r\xe1\xbb\x99ng"), vocal,
          { { "rider_target", -17 }, { "rider_range", 5 },
            { eqBand (0, "on"), 1 }, { eqBand (0, "freq"), 100 }, { "eq_hpf_slope", 1 },
            { eqBand (2, "freq"), 300 }, { eqBand (2, "gain"), -2.0f }, { "eq_dyn1", -1.5f },
            { eqBand (5, "freq"), 5000 }, { eqBand (5, "gain"), 1.5f },
            { compThreshold, -20 }, { compRatio, 3.5f }, { compAttack, 10 }, { compRelease, 90 }, { compMakeup, 3.5f }, { "comp_mode", 1 },
            { "opto_peak", 34 }, { "opto_gain", 2.5f },
            { "deess_freq", 6500 }, { "deess_sc", 1 }, { "deess_rel", 1 },
            { "air_band", 4 }, { "air_gain", 3.0f },
            { "sat_type", 4 }, { "sat_drive", 3.5f }, { "sat_mix", 22 },
            { "doubler_amount", 32 },
            { "delay_division", 4 }, { "delay_wet", 12 }, { "delay_feedback", 26 }, { "delay_duck", 65 },
            { "reverb_wet", 15 }, { "reverb_decay", 1.6f },
            { limCeiling, -1 }, { "lim_auto", 1 } },
          "tune,rider,eq,comp,opto,deess,air,sat,doubler,lim,delay,reverb" },

        { utf8 ("Vocal - Pop s\xc3\xa1ng hi\xe1\xbb\x87n \xc4\x91\xe1\xba\xa1i"), vocal,
          { { "rider_target", -17 }, { "rider_range", 5 },
            { eqBand (0, "on"), 1 }, { eqBand (0, "freq"), 95 }, { "eq_hpf_slope", 1 },
            { eqBand (2, "freq"), 260 }, { eqBand (2, "gain"), -1.5f }, { "eq_dyn1", -1.4f },
            { eqBand (5, "freq"), 4500 }, { eqBand (5, "gain"), 2.0f },
            { compThreshold, -18 }, { compRatio, 3.2f }, { compAttack, 10 }, { compRelease, 80 }, { compMakeup, 2.5f }, { "comp_mode", 1 },
            { "opto_peak", 30 }, { "opto_gain", 2.0f },
            { "deess_freq", 6800 }, { "deess_sc", 1 }, { "deess_rel", 1 },
            { "air_band", 4 }, { "air_gain", 3.0f },
            { "sat_type", 0 }, { "sat_drive", 2.5f }, { "sat_mix", 18 },
            { "delay_wet", 9 }, { "delay_feedback", 18 }, { "delay_duck", 65 },
            { "reverb_wet", 13 }, { "reverb_decay", 1.5f },
            { limCeiling, -1 }, { "lim_auto", 1 } },
          "tune,rider,eq,comp,opto,deess,air,sat,lim,delay,reverb" },

        { utf8 ("Vocal - Ballad V-Pop \xe1\xba\xa5m m\xc6\xb0\xe1\xbb\xa3t"), vocal,
          { { "breath_threshold", -38 }, { "breath_reduction", 5 },
            { "rider_target", -18 }, { "rider_range", 5 },
            { eqBand (0, "on"), 1 }, { eqBand (0, "freq"), 85 }, { "eq_hpf_slope", 1 },
            { eqBand (2, "freq"), 260 }, { eqBand (2, "gain"), -1.5f }, { "eq_dyn1", -1.2f },
            { eqBand (4, "freq"), 3000 }, { eqBand (4, "gain"), 1.0f },
            { compThreshold, -20 }, { compRatio, 2.6f }, { compAttack, 12 }, { compRelease, 120 }, { compMakeup, 2.5f }, { "comp_mode", 2 },
            { "deess_freq", 6600 }, { "deess_threshold", -26 },
            { "air_band", 3 }, { "air_gain", 2.0f },
            { limCeiling, -1 }, { "lim_style", 0 }, { "lim_auto", 1 },
            { "reverb_engine", 1 }, { "reverb_predelay", 28 }, { "reverb_decay", 1.8f }, { "reverb_wet", 16 },
            { "delay_wet", 8 }, { "delay_feedback", 18 }, { "delay_duck", 65 } },
          "breath,rider,eq,comp,deess,air,lim,reverb,delay" },

        { utf8 ("Vocal - R&B / Soul d\xc3\xa0y ng\xe1\xbb\x8dt"), vocal,
          { { "rider_target", -17 }, { "rider_range", 5 },
            { eqBand (0, "on"), 1 }, { eqBand (0, "freq"), 80 }, { "eq_hpf_slope", 1 },
            { eqBand (2, "freq"), 300 }, { eqBand (2, "gain"), -1.2f },
            { compThreshold, -20 }, { compRatio, 3.0f }, { compAttack, 10 }, { compRelease, 110 }, { compMakeup, 2.5f }, { "comp_mode", 2 },
            { "sat_type", 1 }, { "sat_drive", 5.0f }, { "sat_mix", 28 },
            { "deess_freq", 6500 }, { "deess_threshold", -25 },
            { "doubler_amount", 22 }, { "doubler_width", 75 },
            { limCeiling, -1 }, { "lim_auto", 1 },
            { "reverb_engine", 2 }, { "reverb_predelay", 34 }, { "reverb_decay", 2.2f }, { "reverb_wet", 16 },
            { "throw_wet", 24 }, { "throw_feedback", 32 } },
          "rider,eq,comp,sat,deess,doubler,lim,reverb,throw" },

        { utf8 ("Vocal - Ph\xc3\xb2ng thu t\xe1\xba\xa1i nh\xc3\xa0 (C\xe1\xbb\xa9u gi\xe1\xbb\x8dng)"), vocal,
          { { "denoise_reduction", 14 }, { "denoise_threshold", 8 }, { "denoise_recover_highs", 40 }, { "denoise_highs_freq", 6500 }, { "denoise_declip", 1 },
            { "dereverb_amount", 52 }, { "dereverb_tail", 850 },
            { "deplosive_amount", 65 }, { "deplosive_freq", 230 }, { "deplosive_phase_auto", 1 },
            { "rider_target", -18 }, { "rider_range", 5 }, { "rider_catch_peaks", 50 },
            { eqBand (0, "on"), 1 }, { eqBand (0, "freq"), 95 }, { "eq_hpf_slope", 1 }, { "eq_auto_hpf", 1 },
            { eqBand (3, "freq"), 720 }, { eqBand (3, "gain"), -2.0f },
            { compThreshold, -18 }, { compRatio, 3.5f }, { compAttack, 4 }, { compRelease, 75 }, { compMakeup, 3.0f }, { "comp_mode", 1 },
            { "deess_freq", 6600 }, { "deess_threshold", -26 }, { "deess_spectral", 60 },
            { limCeiling, -1 }, { "lim_auto", 1 }, { "lim_dc", 1 } },
          "denoise,dereverb,deplosive,rider,eq,comp,deess,lim" },

        { utf8 ("Vocal - Bolero / Tr\xe1\xbb\xaf t\xc3\xacnh"), vocal,
          { { "breath_threshold", -40 }, { "breath_reduction", 4 },
            { "rider_target", -18 }, { "rider_range", 4 },
            { eqBand (0, "on"), 1 }, { eqBand (0, "freq"), 80 }, { "eq_hpf_slope", 1 },
            { eqBand (1, "freq"), 180 }, { eqBand (1, "gain"), 1.0f },
            { eqBand (4, "freq"), 2600 }, { eqBand (4, "gain"), 1.2f },
            { compThreshold, -20 }, { compRatio, 2.5f }, { compAttack, 14 }, { compRelease, 140 }, { compMakeup, 2.0f }, { "comp_mode", 2 },
            { "deess_freq", 6400 }, { "deess_threshold", -26 },
            { limCeiling, -1 }, { "lim_style", 0 },
            { "delay_division", 5 }, { "delay_wet", 14 }, { "delay_feedback", 28 }, { "delay_duck", 55 },
            { "reverb_engine", 2 }, { "reverb_predelay", 35 }, { "reverb_decay", 2.4f }, { "reverb_wet", 20 } },
          "breath,rider,eq,comp,deess,lim,delay,reverb" },

        { utf8 ("Vocal - Lo-Fi / Indie m\xe1\xbb\x9d \xe1\xba\xa3o"), vocal,
          { { "rider_target", -18 }, { "rider_range", 5 },
            { eqBand (0, "on"), 1 }, { eqBand (0, "freq"), 120 }, { "eq_hpf_slope", 1 },
            { eqBand (7, "on"), 1 }, { eqBand (7, "freq"), 9500 },
            { compThreshold, -20 }, { compRatio, 3.0f }, { "comp_mode", 2 },
            { "tele_lowcut", 220 }, { "tele_highcut", 6200 }, { "tele_drive", 5 }, { "tele_mix", 45 },
            { "sat_type", 0 }, { "sat_drive", 6 }, { "sat_tone", -35 }, { "sat_mix", 40 },
            { "doubler_amount", 28 }, { "reverb_engine", 1 }, { "reverb_decay", 2.0f }, { "reverb_wet", 22 } },
          "rider,eq,comp,tele,sat,doubler,reverb" },

        { utf8 ("Vocal - Rock / G\xe1\xba\xaft b\xc3\xb9ng n\xe1\xbb\x95"), vocal,
          { { "gate_threshold", -46 }, { "gate_range", 24 },
            { "rider_target", -16 }, { "rider_range", 6 },
            { eqBand (0, "on"), 1 }, { eqBand (0, "freq"), 100 }, { "eq_hpf_slope", 1 },
            { eqBand (4, "freq"), 2800 }, { eqBand (4, "gain"), 2.0f },
            { compThreshold, -18 }, { compRatio, 4.5f }, { compAttack, 2 }, { compRelease, 65 }, { compMakeup, 3.5f }, { "comp_mode", 1 },
            { "sat_type", 2 }, { "sat_drive", 9 }, { "sat_mix", 35 },
            { "deess_freq", 6500 }, { "deess_threshold", -24 },
            { limCeiling, -1 }, { "lim_style", 1 },
            { "delay_division", 10 }, { "delay_wet", 14 }, { "delay_feedback", 12 },
            { "reverb_engine", 3 }, { "reverb_decay", 0.65f }, { "reverb_wet", 12 } },
          "gate,rider,eq,comp,sat,deess,lim,delay,reverb" },

        { utf8 ("Vocal - Podcast / Livestream (-16 LUFS)"), vocal,
          { { "denoise_reduction", 14 }, { "denoise_threshold", 8 },
            { "dereverb_amount", 45 }, { "dereverb_tail", 700 },
            { "gate_threshold", -46 }, { "gate_range", 24 },
            { "rider_target", -16 }, { "rider_range", 6 },
            { eqBand (0, "on"), 1 }, { eqBand (0, "freq"), 90 }, { "eq_hpf_slope", 1 },
            { eqBand (3, "freq"), 650 }, { eqBand (3, "gain"), -1.8f },
            { eqBand (4, "freq"), 3000 }, { eqBand (4, "gain"), 1.5f },
            { compThreshold, -18 }, { compRatio, 3.5f }, { compAttack, 4 }, { compRelease, 75 }, { compMakeup, 3.5f }, { "comp_mode", 1 },
            { "deess_freq", 6500 }, { "deess_threshold", -26 },
            { limInput, 2.0f }, { limCeiling, -1.0f }, { "lim_style", 0 } },
          "denoise,dereverb,gate,rider,eq,comp,deess,lim" },

        // ---- Vocal Be (5 studio backing vocal scenarios) ----
        { utf8 ("Vocal B\xc3\xa8 - R\xe1\xbb\x99ng L/R"), vocal,
          { { eqBand (0, "on"), 1 }, { eqBand (0, "freq"), 150 }, { "eq_hpf_slope", 1 },
            { eqBand (4, "freq"), 2800 }, { eqBand (4, "gain"), -2.5f },
            { compThreshold, -21 }, { compRatio, 4.5f }, { compAttack, 6 }, { compRelease, 65 }, { compMakeup, 3.0f },
            { "deess_freq", 6500 }, { "deess_threshold", -24 },
            { "doubler_amount", 68 }, { "doubler_width", 95 },
            { "reverb_wet", 18 }, { "reverb_decay", 1.5f },
            { limCeiling, -1 }, { "lim_auto", 1 } },
          "tune,eq,comp,deess,doubler,lim,reverb" },

        { utf8 ("Vocal B\xc3\xa8 - H\xc3\xb2" "a \xc3\xa2m"), vocal,
          { { eqBand (0, "on"), 1 }, { eqBand (0, "freq"), 140 }, { "eq_hpf_slope", 1 },
            { eqBand (4, "freq"), 3000 }, { eqBand (4, "gain"), -2.0f },
            { compThreshold, -20 }, { compRatio, 4.0f }, { compAttack, 8 }, { compRelease, 80 }, { compMakeup, 2.5f },
            { "reverb_wet", 22 }, { "reverb_decay", 1.8f },
            { limCeiling, -1 }, { "lim_auto", 1 } },
          "tune,harmony,formant,eq,comp,lim,reverb" },

        { utf8 ("Vocal B\xc3\xa8 - Adlib Radio"), vocal,
          { { eqBand (0, "on"), 1 }, { eqBand (0, "freq"), 220 }, { "eq_hpf_slope", 1 },
            { compThreshold, -20 }, { compRatio, 4.0f }, { compAttack, 6 }, { compRelease, 60 }, { compMakeup, 3.0f },
            { "sat_type", 1 }, { "sat_drive", 5.0f }, { "sat_mix", 35 },
            { "reverb_wet", 20 }, { "reverb_decay", 1.9f } },
          "tune,tele,eq,comp,sat,throw,reverb" },

        { utf8 ("Vocal B\xc3\xa8 - Octave"), vocal,
          { { eqBand (0, "on"), 1 }, { eqBand (0, "freq"), 120 }, { "eq_hpf_slope", 1 },
            { eqBand (4, "freq"), 2600 }, { eqBand (4, "gain"), -2.0f },
            { compThreshold, -20 }, { compRatio, 4.0f }, { compAttack, 10 }, { compRelease, 75 }, { compMakeup, 2.5f },
            { "doubler_amount", 55 }, { "doubler_width", 85 },
            { "reverb_wet", 20 }, { "reverb_decay", 1.6f } },
          "tune,formant,eq,comp,doubler,reverb" },

        { utf8 ("Vocal B\xc3\xa8 - \xc4\x90\xe1\xbb\x93ng ca"), vocal,
          { { eqBand (0, "on"), 1 }, { eqBand (0, "freq"), 170 }, { "eq_hpf_slope", 1 },
            { eqBand (4, "freq"), 3000 }, { eqBand (4, "gain"), -2.5f },
            { compThreshold, -22 }, { compRatio, 4.5f }, { compAttack, 8 }, { compRelease, 85 }, { compMakeup, 3.0f },
            { "doubler_amount", 75 }, { "doubler_width", 100 },
            { "reverb_wet", 28 }, { "reverb_decay", 2.4f },
            { limCeiling, -1 }, { "lim_auto", 1 } },
          "tune,harmony,doubler,eq,comp,reverb,lim" },

        { utf8 ("Master - Chu\xe1\xba\xa9n Qu\xe1\xbb\x91" "c T\xe1\xba\xbf v6 (-12 LUFS)"), master,
          { { eqBand (0, "on"), 1 }, { eqBand (0, "freq"), 28 }, { "eq_hpf_slope", 1 }, { "eq_phase", 1 },
            { "mband_linear", 1 }, { "mband_range", 4.0f }, { "mband_adaptive", 1 }, { "mband_behavior", 1 },
            { "sat_type", 5 }, { "sat_drive", 1.8f }, { "sat_mix", 18 }, { "sat_dynamics", 15 },
            { limCeiling, -1.0f }, { "lim_input", 3.5f }, { "lim_style", 2 }, { "lim_auto", 1 }, { "lim_trans_link", 40 }, { "lim_rel_link", 95 }, { "lim_dc", 1 },
            { "dither_bits", 2 }, { "dither_shaping", 1 }, { "dither_curve", 2 } },
          "eq,mband,sat,imager,lim,dither" },

        { utf8 ("Vocal - Auto-Tune c\xe1\xbb\xa9ng"), vocal,
          { { "tune_mode", 1 }, { "tune_speed", 0 }, { "tune_scale", 2 },
            { "rider_target", -17 }, { "rider_range", 5 },
            { eqBand (0, "on"), 1 }, { eqBand (0, "freq"), 100 }, { "eq_hpf_slope", 1 },
            { eqBand (2, "freq"), 320 }, { eqBand (2, "gain"), -2.0f }, { "eq_dyn1", -1.5f },
            { compThreshold, -20 }, { compRatio, 4.0f }, { compAttack, 6 }, { compRelease, 80 }, { compMakeup, 3.5f }, { "comp_mode", 1 },
            { "opto_peak", 30 }, { "opto_gain", 2.0f },
            { "deess_freq", 6800 }, { "deess_sc", 1 }, { "deess_rel", 1 },
            { "air_band", 4 }, { "air_gain", 2.5f },
            { "sat_drive", 5.5f }, { "sat_type", 1 }, { "sat_mix", 32 },
            { "delay_division", 8 }, { "delay_wet", 14 }, { "delay_feedback", 30 }, { "delay_pingpong", 1 }, { "delay_duck", 60 },
            { "reverb_wet", 17 }, { "reverb_decay", 2.2f }, { "reverb_size", 68 },
            { limCeiling, -1 }, { "lim_auto", 1 } },
          "tune,rider,eq,comp,opto,deess,air,sat,lim,delay,reverb" },

        { utf8 ("Vocal - D\xc3\xa2n gian / C\xe1\xbb\x95 phong"), vocal,
          { { "tune_mode", 2 }, { "tune_scale", 3 }, { "tune_speed", 80 }, { "tune_humanize", 60 },
            { "rider_target", -19 }, { "rider_range", 4 },
            { eqBand (0, "on"), 1 }, { eqBand (0, "freq"), 85 }, { "eq_hpf_slope", 1 },
            { eqBand (2, "freq"), 270 }, { eqBand (2, "gain"), -1.2f }, { "eq_dyn1", -1.0f },
            { "opto_peak", 35 }, { "opto_gain", 3.0f },
            { "deess_freq", 6500 }, { "deess_sc", 1 }, { "deess_rel", 1 },
            { "air_band", 3 }, { "air_gain", 2.0f },
            { "reverb_wet", 20 }, { "reverb_decay", 2.1f }, { "reverb_predelay", 28 },
            { limCeiling, -1 }, { "lim_auto", 1 } },
          "tune,rider,eq,opto,deess,air,reverb,lim" },

        { utf8 ("Vocal - Kh\xe1\xbb\xad \xe1\xbb\x93n ph\xc3\xb2ng thu"), vocal,
          { { "denoise_reduction", 14 },
            { "breath_reduction", 9 },
            { "rider_target", -18 }, { "rider_range", 5 },
            { eqBand (0, "on"), 1 }, { eqBand (0, "freq"), 90 }, { "eq_hpf_slope", 1 },
            { eqBand (2, "freq"), 280 }, { eqBand (2, "gain"), -1.5f }, { "eq_dyn1", -1.5f },
            { compThreshold, -19 }, { compRatio, 3.0f }, { compAttack, 12 }, { compRelease, 85 }, { compMakeup, 2.5f }, { "comp_mode", 1 },
            { "opto_peak", 28 }, { "opto_gain", 2.0f },
            { "deess_freq", 6500 }, { "deess_sc", 1 }, { "deess_rel", 1 },
            { "air_band", 3 }, { "air_gain", 1.8f },
            { limCeiling, -1 }, { "lim_auto", 1 } },
          "denoise,breath,rider,eq,comp,opto,deess,air,lim" },

        { utf8 ("Vocal FX - B\xc3\xa8 4 gi\xe1\xbb\x8dng"), vocal,
          { { "tune_speed", 25 },
            { "rider_target", -18 }, { "rider_range", 4 },
            { eqBand (0, "on"), 1 }, { eqBand (0, "freq"), 115 }, { "eq_hpf_slope", 1 },
            { compThreshold, -20 }, { compRatio, 3.0f }, { compMakeup, 3.0f }, { "comp_mode", 1 },
            { "deess_sc", 1 }, { "deess_rel", 1 },
            { "harm_wet", 58 },
            { "reverb_wet", 18 }, { "reverb_decay", 2.0f },
            { limCeiling, -1 }, { "lim_auto", 1 } },
          "tune,rider,eq,comp,deess,harmony,reverb,lim" },

        { utf8 ("Vocal FX - Adlib m\xe1\xbb\x8fng"), vocal,
          { { eqBand (0, "on"), 1 }, { eqBand (0, "freq"), 240 }, { "eq_hpf_slope", 1 },
            { eqBand (7, "on"), 1 }, { eqBand (7, "freq"), 8000 },
            { eqBand (3, "freq"), 1600 }, { eqBand (3, "gain"), 2.5f },
            { compThreshold, -23 }, { compRatio, 5.0f }, { compAttack, 4 }, { compRelease, 65 }, { compMakeup, 4.5f }, { "comp_mode", 1 },
            { "throw_wet", 48 },
            { limCeiling, -1 }, { "lim_auto", 1 } },
          "eq,comp,throw,lim" },

        { utf8 ("Vocal FX - \xc4\x90i\xe1\xbb\x87n tho\xe1\xba\xa1i"), vocal,
          { { compThreshold, -22 }, { compRatio, 4.0f }, { compMakeup, 4.5f }, { "comp_mode", 1 },
            { "tele_drive", 10 }, { "tele_bits", 10 },
            { limCeiling, -1 }, { "lim_auto", 1 } },
          "eq,comp,tele,lim" },

        { utf8 ("Vocal FX - Robot Vocoder"), vocal,
          { { "vocoder_carrier", 0 }, { "vocoder_chord", 3 }, { "vocoder_bands", 2 }, { "vocoder_mix", 60 },
            { eqBand (0, "on"), 1 }, { eqBand (0, "freq"), 100 }, { "eq_hpf_slope", 1 },
            { compThreshold, -20 }, { compRatio, 4.0f }, { compMakeup, 3.5f }, { "comp_mode", 1 },
            { "delay_division", 7 }, { "delay_wet", 12 }, { "delay_feedback", 25 }, { "delay_duck", 55 },
            { limCeiling, -1 }, { "lim_auto", 1 } },
          "eq,comp,vocoder,delay,lim" },

        { utf8 ("Vocal FX - Gi\xe1\xbb\x8dng d\xc3\xa0y (Formant)"), vocal,
          { { "formant_formant", -3 },
            { "rider_target", -18 }, { "rider_range", 4 },
            { eqBand (0, "on"), 1 }, { eqBand (0, "freq"), 80 }, { "eq_hpf_slope", 1 },
            { compThreshold, -19 }, { compRatio, 3.0f }, { compMakeup, 2.5f }, { "comp_mode", 1 },
            { "opto_peak", 28 }, { "opto_gain", 2.0f },
            { limCeiling, -1 }, { "lim_auto", 1 } },
          "formant,rider,eq,comp,opto,lim" },

        // ---- Instrument ----
        { utf8 ("808 - D\xc3\xa0y (chu\xe1\xba\xa9n)"), instrument,
          { { eqBand (0, "on"), 1 }, { eqBand (0, "freq"), 26 }, { "eq_hpf_slope", 1 },
            { eqBand (1, "freq"), 58 }, { eqBand (1, "gain"), 2.0f },
            { eqBand (2, "freq"), 240 }, { eqBand (2, "gain"), -2.5f },
            { "sat_type", 4 }, { "sat_band", 1 }, { "sat_drive", 6 }, { "sat_mix", 45 },
            { compThreshold, -18 }, { compRatio, 3.5f }, { compAttack, 20 }, { compRelease, 140 }, { compMakeup, 2.5f },
            { "imager_bass_mono", 1 }, { "imager_mono_freq", 140 },
            { "clip_drive", 2.0f }, { "clip_ceiling", -1.0f }, { "clip_soft", 35 },
            { limCeiling, -1 }, { "lim_auto", 1 } },
          "eq,sat,comp,imager,clipper,lim", R::Bass808 },

        { utf8 ("808 - Distortion"), instrument,
          { { "sat_type", 3 }, { "sat_drive", 18 }, { "sat_mix", 70 }, { "sat_tone", -20 },
            { eqBand (0, "on"), 1 }, { eqBand (0, "freq"), 28 },
            { compThreshold, -16 }, { compRatio, 3 }, { compMakeup, 2 },
            { limCeiling, -1 } },
          "sat,eq,comp,lim", R::Bass808 },

        { utf8 ("Beat - G\xe1\xbb\x8dn"), instrument,
          { { eqBand (0, "on"), 1 }, { eqBand (0, "freq"), 30 },
            { eqBand (2, "freq"), 400 }, { eqBand (2, "gain"), -2.0f },
            { eqBand (6, "gain"), 1.5f },
            { compThreshold, -16 }, { compRatio, 2 }, { compAttack, 30 }, { compRelease, 200 }, { compMakeup, 1.5f },
            { limCeiling, -1 } },
          "eq,comp,lim" },

        { utf8 ("Tr\xe1\xbb\x91ng - \xc4\x90\xe1\xba\xadp m\xe1\xba\xa1nh"), instrument,
          { { "trans_attack", 50 }, { "trans_sustain", -20 },
            { "parallel_amount", 45 },
            { limCeiling, -1 } },
          "trans,eq,parallel,lim" },

        { utf8 ("Guitar \xc4\x91i\xe1\xbb\x87n - Rock"), instrument,
          { { "gate_threshold", -55 }, { "gate_range", 40 },
            { "amp_character", 1 }, { "amp_gain", 60 },
            { compThreshold, -18 }, { compRatio, 2 },
            { limCeiling, -1 } },
          "gate,amp,eq,comp,lim", R::ElectricGuitar },

        { utf8 ("Guitar \xc4\x91i\xe1\xbb\x87n - Metal"), instrument,
          { { "gate_threshold", -50 }, { "gate_range", 60 }, { "gate_release", 60 },
            { "amp_character", 3 }, { "amp_gain", 75 }, { "amp_mid", 4 },
            { limCeiling, -1 } },
          "gate,amp,eq,lim", R::ElectricGuitar },

        { utf8 ("Synth - Pump house"), instrument,
          { { "duck_depth", 70 }, { "duck_division", 4 },
            { "rfilter_depth", 25 }, { "rfilter_cutoff", 3000 }, { "rfilter_division", 2 },
            { limCeiling, -1 } },
          "eq,duck,rfilter,lim", R::Pad },

        // ---- Instrument types ----
        { utf8 ("Kick - Ch\xe1\xba\xaf" "c, \xc4\x91\xe1\xba\xadp"), instrument,
          { { "eq1_on", 1 }, { "eq1_freq", 30 }, { "eq2_freq", 60 }, { "eq2_gain", 2.5f }, { "eq3_freq", 350 }, { "eq3_gain", -3.5f }, { "eq3_q", 1.2f },
            { "eq5_freq", 3800 }, { "eq5_gain", 2.5f }, { "eq5_q", 1.5f },
            { "trans_attack", 28 },
            { compThreshold, -18 }, { compRatio, 4 }, { compAttack, 20 }, { compRelease, 80 }, { compMakeup, 2.5f },
            { "clip_drive", 2.0f }, { "clip_ceiling", -1.0f }, { "clip_soft", 35 },
            { limCeiling, -1 }, { "lim_auto", 1 } },
          "eq,trans,comp,clipper,lim", R::Kick },
        { utf8 ("Kick - Trap s\xc3\xa2u"), instrument,
          { { "eq1_on", 1 }, { "eq1_freq", 30 }, { "eq2_freq", 55 }, { "eq2_gain", 4 }, { "eq3_freq", 300 }, { "eq3_gain", -5 },
            { compThreshold, -16 }, { compRatio, 3 }, { compAttack, 25 }, { compRelease, 100 }, { compMakeup, 2 },
            { "sat_drive", 6 }, { "sat_mix", 50 },
            { limCeiling, -1 } },
          "eq,comp,sat,lim", R::Kick },
        { utf8 ("Kick - Rock, live"), instrument,
          { { "gate_threshold", -40 }, { "gate_range", 50 }, { "gate_hold", 30 }, { "gate_release", 80 },
            { "eq1_on", 1 }, { "eq1_freq", 35 }, { "eq2_freq", 70 }, { "eq2_gain", 2 }, { "eq3_freq", 400 }, { "eq3_gain", -5 }, { "eq3_q", 1.5f },
            { "eq5_freq", 3500 }, { "eq5_gain", 4 },
            { compThreshold, -20 }, { compRatio, 4 }, { compAttack, 10 }, { compRelease, 80 }, { compMakeup, 4 },
            { limCeiling, -1 } },
          "gate,eq,comp,lim", R::Kick },

        { utf8 ("Snare - Gi\xc3\xb2n"), instrument,
          { { "eq1_on", 1 }, { "eq1_freq", 90 }, { "eq3_freq", 200 }, { "eq3_gain", 2 }, { "eq3_q", 1.2f },
            { "eq4_freq", 900 }, { "eq4_gain", -2 }, { "eq6_freq", 5000 }, { "eq6_gain", 2.5f },
            { "trans_attack", 30 },
            { compThreshold, -18 }, { compRatio, 4 }, { compAttack, 12 }, { compRelease, 90 }, { compMakeup, 2.5f },
            { "sat_drive", 3 }, { "sat_mix", 25 },
            { "reverb_size", 35 }, { "reverb_decay", 0.9f }, { "reverb_wet", 12 },
            { limCeiling, -1 }, { "lim_auto", 1 } },
          "eq,trans,comp,sat,reverb,lim", R::Snare },
        { utf8 ("Snare - Ph\xc3\xb2ng to"), instrument,
          { { "eq1_on", 1 }, { "eq1_freq", 100 },
            { compThreshold, -20 }, { compRatio, 3 }, { compAttack, 15 }, { compRelease, 120 }, { compMakeup, 3 },
            { "reverb_predelay", 10 }, { "reverb_size", 40 }, { "reverb_decay", 1.0f }, { "reverb_lowcut", 300 }, { "reverb_wet", 25 },
            { limCeiling, -1 } },
          "eq,comp,reverb,lim", R::Snare },
        { utf8 ("Clap - R\xe1\xbb\x99ng"), instrument,
          { { "eq1_on", 1 }, { "eq1_freq", 150 },
            { "doubler_amount", 40 }, { "doubler_width", 100 }, { "doubler_detune", 6 }, { "doubler_delay", 12 },
            { "reverb_decay", 1.2f }, { "reverb_wet", 20 },
            { limCeiling, -1 } },
          "eq,doubler,reverb,lim", R::Snare },

        { utf8 ("Hi-hat - S\xe1\xba\xa1" "ch, m\xc6\xb0\xe1\xbb\xa3t"), instrument,
          { { "eq1_on", 1 }, { "eq1_freq", 300 }, { "eq6_freq", 7000 }, { "eq6_gain", -2 }, { "eq7_freq", 12000 }, { "eq7_gain", 1.5f },
            { "deess_freq", 8000 }, { "deess_threshold", -32 }, { "deess_range", 6 }, { "deess_sc", 1 },
            { "trans_sustain", -15 },
            { limCeiling, -1 } },
          "eq,deess,trans,lim", R::HiHat },
        { utf8 ("Hi-hat - Nh\xc3\xban theo nh\xe1\xbb\x8bp"), instrument,
          { { "eq1_on", 1 }, { "eq1_freq", 400 },
            { "duck_depth", 30 }, { "duck_division", 7 },
            { "imager_width", 120 },
            { limCeiling, -1 } },
          "eq,duck,imager,lim", R::HiHat },

        { utf8 ("Percussion - R\xe1\xbb\x99ng, s\xc3\xa1ng"), instrument,
          { { "eq1_on", 1 }, { "eq1_freq", 200 }, { "eq7_freq", 10000 }, { "eq7_gain", 2 },
            { "imager_width", 130 },
            { "reverb_size", 25 }, { "reverb_decay", 0.6f }, { "reverb_wet", 15 },
            { limCeiling, -1 } },
          "eq,reverb,imager,lim", R::Percussion },
        { utf8 ("Percussion - \xc4\x90\xe1\xba\xadp r\xc3\xb5"), instrument,
          { { "eq1_on", 1 }, { "eq1_freq", 150 },
            { "trans_attack", 30 },
            { compThreshold, -18 }, { compRatio, 3 }, { compAttack, 15 }, { compRelease, 100 }, { compMakeup, 2 },
            { limCeiling, -1 } },
          "eq,comp,trans,lim", R::Percussion },

        { utf8 ("808 - S\xe1\xba\xa1" "ch, mono"), instrument,
          { { "eq1_on", 1 }, { "eq1_freq", 25 }, { "eq3_freq", 300 }, { "eq3_gain", -3 },
            { compThreshold, -18 }, { compRatio, 3 }, { compAttack, 20 }, { compRelease, 150 }, { compMakeup, 2 },
            { "imager_bass_mono", 1 }, { "imager_mono_freq", 200 },
            { limCeiling, -1 } },
          "eq,comp,imager,lim", R::Bass808 },
        { utf8 ("808 - B\xc3\xa1m n\xe1\xbb\x91t"), instrument,
          { { "eq1_on", 1 }, { "eq1_freq", 25 },
            { "trackeq_harmonic", 2 }, { "trackeq_gain", 3 },
            { "sat_drive", 8 }, { "sat_mix", 50 },
            { compThreshold, -18 }, { compRatio, 3 }, { compAttack, 20 }, { compRelease, 150 }, { compMakeup, 2 },
            { limCeiling, -1 } },
          "eq,trackeq,comp,sat,lim", R::Bass808 },

        { utf8 ("Bass - Tr\xc3\xb2n, \xc4\x91\xe1\xbb\x81u"), instrument,
          { { "eq1_on", 1 }, { "eq1_freq", 30 }, { "eq3_freq", 250 }, { "eq3_gain", -2.5f },
            { compThreshold, -20 }, { compRatio, 4 }, { compAttack, 15 }, { compRelease, 120 }, { compMakeup, 2.5f }, { "comp_mode", 1 },
            { "opto_peak", 30 }, { "opto_gain", 2.0f },
            { "sat_band", 1 }, { "sat_drive", 3.5f }, { "sat_mix", 30 },
            { "imager_bass_mono", 1 }, { "imager_mono_freq", 130 },
            { limCeiling, -1 }, { "lim_auto", 1 } },
          "eq,comp,opto,sat,imager,lim", R::Bass },
        { utf8 ("Bass - R\xc3\xb5 n\xe1\xbb\x91t"), instrument,
          { { "eq1_on", 1 }, { "eq1_freq", 35 }, { "eq3_freq", 300 }, { "eq3_gain", -3 }, { "eq4_freq", 900 }, { "eq4_gain", 2.5f },
            { compThreshold, -20 }, { compRatio, 4 }, { compAttack, 10 }, { compRelease, 120 }, { compMakeup, 3 },
            { limCeiling, -1 } },
          "eq,comp,lim", R::Bass },

        { utf8 ("Guitar \xc4\x91i\xe1\xbb\x87n - Clean"), instrument,
          { { "amp_character", 0 }, { "amp_gain", 30 }, { "amp_cabinet", 1 },
            { compThreshold, -18 }, { compRatio, 2.5f }, { compAttack, 15 }, { compRelease, 120 }, { compMakeup, 2 },
            { "delay_division", 7 }, { "delay_wet", 10 }, { "delay_feedback", 25 },
            { "reverb_wet", 12 },
            { limCeiling, -1 } },
          "amp,eq,comp,delay,reverb,lim", R::ElectricGuitar },

        { utf8 ("Guitar m\xe1\xbb\x99" "c - S\xc3\xa1ng, g\xe1\xbb\x8dn"), instrument,
          { { "eq1_on", 1 }, { "eq1_freq", 90 }, { "eq3_freq", 240 }, { "eq3_gain", -2 }, { "eq_dyn1", -1.5f },
            { compThreshold, -20 }, { compRatio, 3 }, { compAttack, 15 }, { compRelease, 120 }, { compMakeup, 2.5f },
            { "air_band", 3 }, { "air_gain", 2.0f },
            { "reverb_size", 35 }, { "reverb_decay", 1.1f }, { "reverb_wet", 12 },
            { limCeiling, -1 } },
          "eq,comp,air,reverb,lim", R::AcousticGuitar },
        { utf8 ("Guitar m\xe1\xbb\x99" "c - R\xe1\xbb\x99ng"), instrument,
          { { "eq1_on", 1 }, { "eq1_freq", 90 }, { "eq3_freq", 250 }, { "eq3_gain", -2 },
            { compThreshold, -20 }, { compRatio, 2.5f }, { compMakeup, 2 },
            { "doubler_amount", 40 }, { "doubler_width", 100 }, { "doubler_detune", 4 }, { "doubler_delay", 14 },
            { "reverb_size", 30 }, { "reverb_decay", 0.8f }, { "reverb_wet", 15 },
            { limCeiling, -1 } },
          "eq,comp,doubler,reverb,lim", R::AcousticGuitar },

        { utf8 ("Piano - S\xe1\xba\xa1" "ch"), instrument,
          { { "eq1_on", 1 }, { "eq1_freq", 60 }, { "eq3_freq", 280 }, { "eq3_gain", -2 },
            { "opto_peak", 25 }, { "opto_gain", 2.0f },
            { "air_band", 2 }, { "air_gain", 1.5f },
            { "sat_drive", 2.0f }, { "sat_mix", 15 },
            { "reverb_wet", 14 },
            { limCeiling, -1 } },
          "eq,opto,air,sat,reverb,lim", R::Keys },
        { utf8 ("Keys - Lo-fi"), instrument,
          { { "eq1_on", 1 }, { "eq1_freq", 80 }, { "eq8_on", 1 }, { "eq8_freq", 8000 },
            { "sat_drive", 8 }, { "sat_tone", -40 },
            { "tele_lowcut", 200 }, { "tele_highcut", 6000 }, { "tele_drive", 4 }, { "tele_bits", 12 }, { "tele_mix", 30 },
            { "reverb_wet", 18 },
            { limCeiling, -1 } },
          "eq,sat,tele,reverb,lim", R::Keys },

        { utf8 ("Synth lead - N\xe1\xbb\x95i"), instrument,
          { { "eq1_on", 1 }, { "eq1_freq", 130 }, { "eq5_freq", 3000 }, { "eq5_gain", 2 },
            { compThreshold, -18 }, { compRatio, 3 }, { compAttack, 10 }, { compRelease, 100 }, { compMakeup, 2 },
            { "sat_type", 1 }, { "sat_drive", 4.5f }, { "sat_mix", 30 },
            { "delay_division", 8 }, { "delay_wet", 12 }, { "delay_feedback", 28 }, { "delay_pingpong", 1 }, { "delay_duck", 50 },
            { "reverb_wet", 14 }, { "reverb_decay", 1.8f },
            { limCeiling, -1 } },
          "eq,comp,sat,delay,reverb,lim", R::SynthLead },
        { utf8 ("Synth lead - R\xe1\xbb\x99ng"), instrument,
          { { "eq1_on", 1 }, { "eq1_freq", 150 },
            { "doubler_amount", 50 }, { "doubler_width", 100 }, { "doubler_detune", 12 },
            { "reverb_size", 85 }, { "reverb_decay", 3.0f }, { "reverb_wet", 18 },
            { limCeiling, -1 } },
          "eq,doubler,reverb,lim", R::SynthLead },

        { utf8 ("Pad - M\xe1\xbb\x9d, r\xe1\xbb\x99ng"), instrument,
          { { "eq1_on", 1 }, { "eq1_freq", 120 }, { "eq3_freq", 300 }, { "eq3_gain", -2 },
            { "imager_width", 135 }, { "imager_bass_mono", 1 },
            { "reverb_size", 80 }, { "reverb_decay", 3.5f }, { "reverb_wet", 22 },
            { "duck_depth", 35 }, { "duck_division", 4 },
            { limCeiling, -1 } },
          "eq,imager,reverb,duck,lim", R::Pad },
        { utf8 ("Pad - Nh\xc6\xb0\xe1\xbb\x9dng vocal"), instrument,
          { { "eq1_on", 1 }, { "eq1_freq", 150 },
            { "unmask_amount", 60 },
            { limCeiling, -1 } },
          "eq,unmask,lim", R::Pad },

        { utf8 ("D\xc3\xa2y - \xe1\xba\xa4m, m\xc6\xb0\xe1\xbb\xa3t"), instrument,
          { { "eq1_on", 1 }, { "eq1_freq", 80 }, { "eq6_freq", 5000 }, { "eq6_gain", -1.5f },
            { "opto_peak", 22 }, { "opto_gain", 1.5f },
            { "air_band", 3 }, { "air_gain", 1.5f },
            { "reverb_size", 80 }, { "reverb_decay", 2.4f }, { "reverb_wet", 20 },
            { limCeiling, -1 } },
          "eq,opto,air,reverb,lim", R::Strings },
        { utf8 ("D\xc3\xa2y - Pizzicato r\xc3\xb5"), instrument,
          { { "eq1_on", 1 }, { "eq1_freq", 100 },
            { "trans_attack", 25 },
            { "reverb_size", 30 }, { "reverb_decay", 0.8f }, { "reverb_wet", 15 },
            { limCeiling, -1 } },
          "eq,trans,reverb,lim", R::Strings },

        { utf8 ("Trumpet - S\xc3\xa1ng, n\xe1\xbb\x95i"), instrument,
          { { "eq1_on", 1 }, { "eq1_freq", 130 }, { "eq3_freq", 400 }, { "eq3_gain", -2 }, { "eq5_freq", 2800 }, { "eq_dyn2", -1.5f },
            { compThreshold, -20 }, { compRatio, 3.5f }, { compAttack, 12 }, { compRelease, 100 }, { compMakeup, 2.5f }, { "comp_mode", 1 },
            { "sat_drive", 3 }, { "sat_mix", 20 },
            { "reverb_decay", 1.5f }, { "reverb_wet", 15 },
            { limCeiling, -1 } },
          "eq,comp,sat,reverb,lim", R::Brass },
        { utf8 ("K\xc3\xa8n \xc4\x91\xe1\xbb\x93ng - \xe1\xba\xa4m (jazz)"), instrument,
          { { "eq1_on", 1 }, { "eq1_freq", 120 }, { "eq7_freq", 10000 }, { "eq7_gain", -2 },
            { compThreshold, -22 }, { compRatio, 2.5f }, { compAttack, 20 }, { compRelease, 150 }, { compMakeup, 2 },
            { "sat_drive", 6 }, { "sat_mix", 50 }, { "sat_tone", -20 },
            { "reverb_size", 30 }, { "reverb_decay", 0.9f }, { "reverb_wet", 18 },
            { limCeiling, -1 } },
          "eq,comp,sat,reverb,lim", R::Brass },
        { utf8 ("Sax - M\xc6\xb0\xe1\xbb\xa3t"), instrument,
          { { "eq1_on", 1 }, { "eq1_freq", 100 }, { "eq3_freq", 300 }, { "eq3_gain", -2 }, { "eq6_freq", 5500 }, { "eq6_gain", -2 },
            { "deess_freq", 6000 },
            { compThreshold, -20 }, { compRatio, 3 }, { compAttack, 15 }, { compRelease, 120 }, { compMakeup, 3 },
            { "reverb_decay", 1.6f }, { "reverb_wet", 18 },
            { limCeiling, -1 } },
          "eq,comp,deess,reverb,lim", R::Brass },

        { utf8 ("S\xc3\xa1o - Tho\xc3\xa1ng"), instrument,
          { { "eq1_on", 1 }, { "eq1_freq", 180 },
            { "deess_freq", 6500 }, { "deess_range", 6 }, { "deess_sc", 1 },
            { "opto_peak", 25 }, { "opto_gain", 2 },
            { "air_band", 3 }, { "air_gain", 1.5f },
            { "reverb_predelay", 25 }, { "reverb_decay", 2.0f }, { "reverb_wet", 20 },
            { limCeiling, -1 } },
          "eq,deess,opto,air,reverb,lim", R::Woodwind },
        { utf8 ("S\xc3\xa1o - Kh\xc3\xb3i, xa"), instrument,
          { { "eq1_on", 1 }, { "eq1_freq", 250 }, { "eq8_on", 1 }, { "eq8_freq", 9000 },
            { "delay_division", 5 }, { "delay_wet", 15 }, { "delay_feedback", 40 }, { "delay_highcut", 4000 },
            { "reverb_size", 90 }, { "reverb_decay", 4.0f }, { "reverb_wet", 30 },
            { limCeiling, -1 } },
          "eq,delay,reverb,lim", R::Woodwind },

        { utf8 ("\xc4\x90\xc3\xa0n tranh - Trong"), instrument,
          { { "eq1_on", 1 }, { "eq1_freq", 110 }, { "eq3_freq", 300 }, { "eq3_gain", -1.5f }, { "eq5_freq", 3200 }, { "eq_dyn2", -1.5f },
            { "opto_peak", 24 }, { "opto_gain", 2 },
            { "air_band", 3 }, { "air_gain", 2.0f },
            { "reverb_decay", 1.8f }, { "reverb_wet", 16 },
            { limCeiling, -1 } },
          "eq,opto,air,reverb,lim", R::Folk },
        { utf8 ("\xc4\x90\xc3\xa0n b\xe1\xba\xa7u - Ng\xc3\xa2n d\xc3\xa0i"), instrument,
          { { "eq1_on", 1 }, { "eq1_freq", 150 },
            { compThreshold, -24 }, { compRatio, 3 }, { compAttack, 20 }, { compRelease, 200 }, { compMakeup, 3 },
            { "delay_division", 4 }, { "delay_wet", 12 }, { "delay_feedback", 30 },
            { "reverb_size", 80 }, { "reverb_decay", 3.0f }, { "reverb_wet", 22 },
            { limCeiling, -1 } },
          "eq,comp,delay,reverb,lim", R::Folk },
        { utf8 ("\xc4\x90\xc3\xa0n nguy\xe1\xbb\x87t, t\xe1\xbb\xb3 b\xc3\xa0 - R\xc3\xb5 ti\xe1\xba\xbfng g\xe1\xba\xa3y"), instrument,
          { { "eq1_on", 1 }, { "eq1_freq", 100 }, { "eq5_freq", 3000 }, { "eq5_gain", 2 },
            { "trans_attack", 25 },
            { "reverb_size", 30 }, { "reverb_decay", 0.8f }, { "reverb_wet", 15 },
            { limCeiling, -1 } },
          "eq,trans,reverb,lim", R::Folk },
        { utf8 ("\xc4\x90\xc3\xa0n nh\xe1\xbb\x8b (C\xc3\xb2) - M\xc6\xb0\xe1\xbb\xa3t, \xe1\xba\xa5m"), instrument,
          { { "eq1_on", 1 }, { "eq1_freq", 160 }, { "eq3_freq", 420 }, { "eq3_gain", 1.2f },
            { "eq5_freq", 2500 }, { "eq5_gain", -2.0f }, { "eq_dyn2", -2.5f },
            { "opto_peak", 26 }, { "opto_gain", 2.0f },
            { "sat_type", 4 }, { "sat_drive", 2.0f }, { "sat_mix", 16 },
            { "reverb_size", 70 }, { "reverb_decay", 2.2f }, { "reverb_wet", 20 },
            { limCeiling, -1 } },
          "eq,opto,sat,reverb,unmask,lim", R::Folk },
        { utf8 ("S\xc3\xa1o tr\xc3\xba" "c VN - Tho\xc3\xa1ng h\xc6\xa1i"), instrument,
          { { "eq1_on", 1 }, { "eq1_freq", 180 }, { "eq5_freq", 2800 }, { "eq5_gain", -1.5f }, { "eq_dyn2", -2.0f },
            { "opto_peak", 22 }, { "opto_gain", 2.0f },
            { "air_band", 3 }, { "air_gain", 2.2f },
            { "reverb_size", 75 }, { "reverb_decay", 2.4f }, { "reverb_wet", 22 },
            { limCeiling, -1 } },
          "eq,opto,air,reverb,unmask,lim", R::Woodwind },

        { utf8 ("FX - R\xe1\xbb\x99ng, xa"), instrument,
          { { "eq1_on", 1 }, { "eq1_freq", 150 },
            { "reverb_size", 90 }, { "reverb_decay", 5.0f }, { "reverb_wet", 35 },
            { "imager_width", 150 },
            { limCeiling, -1 } },
          "eq,reverb,imager,lim", R::SampleFx },
        { utf8 ("Sample - Lo-fi"), instrument,
          { { "sat_drive", 6 },
            { "tele_lowcut", 200 }, { "tele_highcut", 6000 }, { "tele_drive", 6 }, { "tele_bits", 10 }, { "tele_mix", 60 },
            { limCeiling, -1 } },
          "eq,sat,tele,lim", R::SampleFx },

        // ---- Bus ----
        { utf8 ("Bus tr\xe1\xbb\x91ng - Keo & \xc4\x90\xe1\xba\xadp"), bus,
          { { "eq1_on", 1 }, { "eq1_freq", 30 },
            { "glue_threshold", -14 }, { "glue_ratio", 1 }, { "glue_attack", 5 }, { "glue_release", 6 }, { "glue_makeup", 2 }, { "glue_mix", 75 },
            { "parallel_amount", 25 },
            { "clip_drive", 2.0f }, { "clip_ceiling", -0.8f }, { "clip_soft", 35 },
            { limCeiling, -1 }, { "lim_auto", 1 } },
          "eq,glue,parallel,clipper,lim" },

        { utf8 ("Bus tr\xe1\xbb\x91ng - Keo d\xc3\xadnh"), bus,
          { { "glue_threshold", -14 }, { "glue_ratio", 1 }, { "glue_attack", 5 }, { "glue_release", 6 }, { "glue_makeup", 2 }, { "glue_mix", 70 },
            { limCeiling, -1 } },
          "glue,eq,lim" },

        { utf8 ("Bus beat - Nh\xc6\xb0\xe1\xbb\x9dng vocal"), bus,
          { { "unmask_amount", 60 },
            { "glue_threshold", -12 }, { "glue_makeup", 1 },
            { limCeiling, -1 } },
          "unmask,glue,lim" },

        { utf8 ("Bus nh\xe1\xba\xa1" "c c\xe1\xbb\xa5 - OTT nh\xe1\xba\xb9"), bus,
          { { "mband_depth", 25 },
            { "glue_threshold", -12 },
            { limCeiling, -1 } },
          "mband,glue,lim" },

        { utf8 ("Bus Vocal (Lead + B\xc3\xa8)"), bus,
          { { eqBand (0, "on"), 1 }, { eqBand (0, "freq"), 85 }, { "eq_phase", 1 },
            { compThreshold, -16 }, { compRatio, 2.2f }, { compAttack, 15 }, { compRelease, 120 }, { compMakeup, 1.5f }, { "comp_mode", 2 },
            { "deess_freq", 6800 }, { "deess_threshold", -26 }, { "deess_range", 5 },
            { "air_band", 4 }, { "air_gain", 1.5f } },
          "eq,comp,deess,air" },

        { utf8 ("Bus Tr\xe1\xba\xa7m (Kick + 808 Glue)"), bus,
          { { eqBand (0, "on"), 1 }, { eqBand (0, "freq"), 28 }, { "eq_hpf_slope", 1 },
            { "glue_threshold", -14 }, { "glue_ratio", 0 }, { "glue_attack", 5 }, { "glue_release", 6 }, { "glue_sc_hpf", 80 }, { "glue_makeup", 1.5f },
            { "imager_bass_mono", 1 }, { "imager_mono_freq", 110 },
            { "clip_drive", 2.0f }, { "clip_ceiling", -0.8f }, { "clip_soft", 45 } },
          "eq,glue,imager,clipper" },

        { utf8 ("Bus Live Band / D\xc3\xa2n gian"), bus,
          { { eqBand (0, "on"), 1 }, { eqBand (0, "freq"), 32 },
            { compThreshold, -14 }, { compRatio, 2.0f }, { compAttack, 25 }, { compRelease, 180 }, { compMakeup, 1.5f }, { "comp_mode", 3 },
            { "sat_type", 0 }, { "sat_drive", 4.0f }, { "sat_mix", 30 },
            { "reverb_engine", 3 }, { "reverb_decay", 0.85f }, { "reverb_wet", 10 } },
          "eq,comp,sat,reverb" },

        // ---- Master ----
        { utf8 ("Master - Streaming chu\xe1\xba\xa9n"), master,
          { { eqBand (0, "on"), 1 }, { eqBand (0, "freq"), 28 }, { "eq_hpf_slope", 1 },
            { "glue_threshold", -12 }, { "glue_makeup", 1.5f },
            { "air_band", 4 }, { "air_gain", 1.5f },
            { "clip_drive", 2.0f }, { "clip_ceiling", -0.8f }, { "clip_soft", 40 },
            { limInput, 3.0f }, { limCeiling, -1.0f }, { "lim_auto", 1 } },
          "eq,mseq,glue,air,clipper,lim,dither" },

        { utf8 ("Master - Trap to"), master,
          { { eqBand (0, "on"), 1 }, { eqBand (0, "freq"), 30 }, { "eq_hpf_slope", 1 },
            { "air_band", 4 }, { "air_gain", 2.0f },
            { "clip_drive", 4.5f }, { "clip_ceiling", -0.5f }, { "clip_soft", 30 },
            { limInput, 3.0f }, { limCeiling, -0.8f }, { "lim_auto", 1 } },
          "eq,air,clipper,lim" },

        { utf8 ("Master - An to\xc3\xa0n"), master,
          { { "glue_threshold", -10 }, { "glue_makeup", 1 },
            { "imager_bass_mono", 1 },
            { limCeiling, -1 }, { limInput, 3 } },
          "mseq,glue,imager,lim,dither" },

        { utf8 ("Master - L\xe1\xbb\x9bn (streaming)"), master,
          { { "glue_threshold", -12 }, { "glue_makeup", 2 },
            { "mband_depth", 20 },
            { "imager_bass_mono", 1 }, { "imager_width", 110 },
            { limCeiling, -1 }, { limInput, 6 } },
          "mseq,glue,mband,imager,lim,dither" },

        { utf8 ("Master - Theo b\xc3\xa0i tham chi\xe1\xba\xbfu"), master,
          { { "refmatch_amount", 60 },
            { "glue_threshold", -12 }, { "glue_makeup", 1 },
            { limCeiling, -1 }, { limInput, 4 } },
          "refmatch,glue,lim,dither" },

        // Stage and outdoor rigs: mono subs, moderate width, presence that carries, peaks kept.
        { utf8 ("Master - Loa ngo\xc3\xa0i tr\xe1\xbb\x9di, s\xc3\xa2n kh\xe1\xba\xa5u"), master,
          { { "mseq_side_lowcut", 150 }, { "mseq_mid_bell_freq", 3000 }, { "mseq_mid_bell_gain", 1 },
            { "mseq_side_high_freq", 8000 }, { "mseq_side_high_gain", -1 },
            { "glue_threshold", -16 },
            { "imager_bass_mono", 1 }, { "imager_mono_freq", 150 }, { "imager_width", 100 },
            { limCeiling, -1 }, { "lim_release", 80 }, { limInput, 3 } },
          "mseq,glue,imager,lim,dither" },

        { utf8 ("Master - Vinahouse / EDM Club (-8 LUFS)"), master,
          { { eqBand (0, "on"), 1 }, { eqBand (0, "freq"), 30 }, { "eq_hpf_slope", 1 }, { "eq_phase", 1 },
            { "mband_depth", 22 },
            { "glue_threshold", -12 }, { "glue_ratio", 0 }, { "glue_sc_hpf", 100 }, { "glue_makeup", 1.5f },
            { "imager_bass_mono", 1 }, { "imager_mono_freq", 130 }, { "imager_width", 112 },
            { "clip_drive", 4.0f }, { "clip_ceiling", -0.6f }, { "clip_soft", 30 },
            { limInput, 4.5f }, { limCeiling, -1.0f }, { "lim_style", 1 }, { "lim_auto", 1 },
            { "dither_bits", 0 }, { "dither_shaping", 1 } },
          "eq,mband,glue,imager,clipper,lim,dither" },

        { utf8 ("Master - Ballad / V-Pop Acoustic (-12.5 LUFS)"), master,
          { { eqBand (0, "on"), 1 }, { eqBand (0, "freq"), 26 }, { "eq_phase", 1 },
            { compThreshold, -14 }, { compRatio, 1.8f }, { compAttack, 28 }, { compRelease, 200 }, { compMakeup, 1.2f }, { "comp_mode", 3 },
            { "mseq_side_lowcut", 110 }, { "mseq_side_high_gain", 1.2f },
            { limInput, 2.5f }, { limCeiling, -1.0f }, { "lim_style", 0 }, { "lim_auto", 1 },
            { "dither_bits", 0 }, { "dither_shaping", 1 } },
          "eq,comp,mseq,lim,dither" },

        { utf8 ("Master - Hip-Hop / Phonk Analog (-10 LUFS)"), master,
          { { eqBand (0, "on"), 1 }, { eqBand (0, "freq"), 28 }, { "eq_hpf_slope", 1 },
            { compThreshold, -14 }, { compRatio, 2.2f }, { compAttack, 22 }, { compRelease, 160 }, { compMakeup, 1.5f }, { "comp_mode", 3 },
            { "sat_type", 0 }, { "sat_drive", 5.0f }, { "sat_mix", 35 },
            { "clip_drive", 3.5f }, { "clip_ceiling", -0.6f }, { "clip_soft", 40 },
            { limInput, 3.5f }, { limCeiling, -1.0f }, { "lim_style", 2 }, { "lim_auto", 1 },
            { "dither_bits", 0 }, { "dither_shaping", 1 } },
          "eq,comp,sat,clipper,lim,dither" },

        { utf8 ("Master - Bolero / Live Band (-13 LUFS)"), master,
          { { eqBand (0, "on"), 1 }, { eqBand (0, "freq"), 30 }, { "eq_phase", 1 },
            { compThreshold, -13 }, { compRatio, 1.8f }, { compAttack, 30 }, { compRelease, 220 }, { compMakeup, 1.0f }, { "comp_mode", 3 },
            { "sat_type", 0 }, { "sat_drive", 3.0f }, { "sat_mix", 25 },
            { limInput, 2.0f }, { limCeiling, -1.0f }, { "lim_style", 0 }, { "lim_auto", 1 },
            { "dither_bits", 0 }, { "dither_shaping", 1 } },
          "eq,comp,sat,lim,dither" },

        { utf8 ("Master - Cinematic / Trailer (-14 LUFS)"), master,
          { { eqBand (0, "on"), 1 }, { eqBand (0, "freq"), 24 }, { "eq_phase", 1 },
            { "mband_depth", 15 },
            { "imager_bass_mono", 1 }, { "imager_mono_freq", 100 }, { "imager_width", 118 },
            { limInput, 1.8f }, { limCeiling, -1.0f }, { "lim_style", 0 }, { "lim_auto", 1 },
            { "dither_bits", 0 }, { "dither_shaping", 1 } },
          "eq,mband,imager,lim,dither" },

        { utf8 ("Master - TikTok / Loa \xc4\x91i\xe1\xbb\x87n tho\xe1\xba\xa1i"), master,
          { { eqBand (0, "on"), 1 }, { eqBand (0, "freq"), 42 }, { "eq_hpf_slope", 1 },
            { eqBand (1, "freq"), 180 }, { eqBand (1, "gain"), 1.2f },
            { eqBand (4, "freq"), 2200 }, { eqBand (4, "gain"), 1.5f },
            { "clip_drive", 3.5f }, { "clip_ceiling", -0.6f }, { "clip_soft", 35 },
            { limInput, 3.8f }, { limCeiling, -1.0f }, { "lim_style", 2 }, { "lim_auto", 1 },
            { "dither_bits", 0 }, { "dither_shaping", 1 } },
          "eq,clipper,lim,dither" },
    };
}

juce::Array<PresetManager::Entry> PresetManager::getPresets (int role, int instrument) const
{
    juce::Array<Entry> list;
    const auto fits = [role, instrument] (int presetRole, int presetInstrument)
    {
        if (presetRole >= 0 && presetRole != role)
            return false;
        return role != (int) Role::Instrument || instrument <= 0 || presetInstrument < 0 || presetInstrument == instrument;
    };

    for (size_t i = 0; i < factory.size(); ++i)
        if (fits (factory[i].role, factory[i].instrument))
            list.add ({ factory[i].name, true, (int) i, {} });

    if (! chainCacheValid)
    {
        userChainCache.clear();
        const auto folder = userPresetFolder();
        if (folder.isDirectory())
        {
            auto files = folder.findChildFiles (juce::File::findFiles, false, "*" + presetExtension);
            files.sort();
            for (const auto& f : files)
            {
                if (auto xml = juce::XmlDocument::parse (f))
                {
                    userChainCache.push_back ({ xml->getStringAttribute ("presetName", f.getFileNameWithoutExtension()),
                                                xml->getIntAttribute ("presetRole", -1),
                                                xml->getIntAttribute ("presetInstrument", -1), f });
                }
            }
        }
        chainCacheValid = true;
    }

    for (const auto& u : userChainCache)
        if (fits (u.role, u.instrument))
            list.add ({ u.name, false, -1, u.file });

    return list;
}

bool PresetManager::loadDefaultForRole (int role, int instrument)
{
    // Pick the first factory preset specifically authored for this (role, instrument) ID.
    for (size_t i = 0; i < factory.size(); ++i)
    {
        const auto& fp = factory[i];
        if (fp.role != role)
            continue;
        if (role == (int) Role::Instrument && instrument > 0 && fp.instrument != instrument)
            continue;
        applyFactory (fp);
        currentName = fp.name;
        return true;
    }
    return false;
}

void PresetManager::applyFactory (const FactoryPreset& preset, bool activateChain)
{
    auto& apvts = processor.getApvts();

    for (auto* p : processor.getParameters())
    {
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p))
        {
            if (ranged->getParameterID() == ids::role || ranged->getParameterID() == ids::instrument
                || ranged->getParameterID() == ids::genre)
                continue;
            ranged->setValueNotifyingHost (ranged->getDefaultValue());
        }
    }

    for (const auto& [id, value] : preset.values)
        if (auto* param = apvts.getParameter (id))
            param->setValueNotifyingHost (param->convertTo0to1 (value));

    const auto chainIds = TTMixProcessor::parseChain (preset.order);

    // Role defaults start OFFLINE (clean blank slate); selecting a named Preset (Method A)
    // auto-activates the preset's core modules (leaving Pitch Tune standby so key isn't forced)
    // so users immediately hear the preset when auditioning.
    const auto& reg = dsp::moduleRegistry();
    for (int idx = 0; idx < (int) reg.size(); ++idx)
    {
        const auto& m = reg[(size_t) idx];
        if (m.onId == nullptr || m.onId[0] == '\0')
            continue;
        const bool inChain = std::find (chainIds.begin(), chainIds.end(), idx) != chainIds.end();
        const bool shouldEnable = activateChain && inChain && std::string (m.key) != "tune";
        if (auto* pOn = apvts.getParameter (m.onId))
            pOn->setValueNotifyingHost (shouldEnable ? 1.0f : 0.0f);
    }

    processor.setChain (chainIds);
}

bool PresetManager::load (const Entry& entry)
{
    processor.getUndoManager().beginNewTransaction();

    if (entry.factory)
    {
        if (! juce::isPositiveAndBelow (entry.factoryIndex, (int) factory.size()))
            return false;
        applyFactory (factory[(size_t) entry.factoryIndex], true);
    }
    else
    {
        auto xml = juce::XmlDocument::parse (entry.file);
        if (xml == nullptr || ! processor.loadStateFromXml (*xml, true))
            return false;
    }

    currentName = entry.name;
    moduleNames.clear(); // every module took values from the chain preset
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
    if (processor.getRole() == (int) Role::Instrument && processor.getInstrument() > 0)
        xml->setAttribute ("presetInstrument", processor.getInstrument());

    const auto file = folder.getChildFile (juce::File::createLegalFileName (trimmed) + presetExtension);
    if (! xml->writeTo (file))
        return false;

    currentName = trimmed;
    chainCacheValid = false;
    return true;
}

// ---- Module presets ----

juce::File PresetManager::modulePresetFolder (int moduleIndex)
{
    const auto& reg = dsp::moduleRegistry();
    if (! juce::isPositiveAndBelow (moduleIndex, (int) reg.size()))
        return {};
    return userPresetFolder().getChildFile ("Modules").getChildFile (reg[(size_t) moduleIndex].key);
}

juce::Array<PresetManager::Entry> PresetManager::getModulePresets (int moduleIndex) const
{
    juce::Array<Entry> list;
    const auto& reg = dsp::moduleRegistry();
    if (! juce::isPositiveAndBelow (moduleIndex, (int) reg.size()))
        return list;

    const juce::String key (reg[(size_t) moduleIndex].key);
    list.add ({ utf8 ("M\xe1\xba\xb7" "c \xc4\x91\xe1\xbb\x8bnh"), true, -1, {} });

    const auto& pack = dsp::modulePresets();
    for (size_t i = 0; i < pack.size(); ++i)
        if (key == pack[i].moduleKey)
            list.add ({ utf8 (pack[i].name), true, (int) i, {} });

    auto it = userModuleCache.find (moduleIndex);
    if (it == userModuleCache.end())
    {
        juce::Array<Entry> cached;
        const auto folder = modulePresetFolder (moduleIndex);
        if (folder.isDirectory())
        {
            auto files = folder.findChildFiles (juce::File::findFiles, false, "*" + modulePresetExtension);
            files.sort();
            for (const auto& f : files)
                if (auto xml = juce::XmlDocument::parse (f))
                    if (xml->getStringAttribute ("module") == key)
                        cached.add ({ xml->getStringAttribute ("presetName", f.getFileNameWithoutExtension()), false, -1, f });
        }
        it = userModuleCache.emplace (moduleIndex, std::move (cached)).first;
    }
    for (const auto& e : it->second)
        list.add (e);
    return list;
}

void PresetManager::resetModule (int moduleIndex)
{
    auto& apvts = processor.getApvts();
    for (const auto& spec : dsp::moduleRegistry()[(size_t) moduleIndex].params)
        if (auto* param = apvts.getParameter (spec.id))
            param->setValueNotifyingHost (param->getDefaultValue());
}

bool PresetManager::loadModulePreset (int moduleIndex, const Entry& entry)
{
    const auto& reg = dsp::moduleRegistry();
    if (! juce::isPositiveAndBelow (moduleIndex, (int) reg.size()))
        return false;

    std::unique_ptr<juce::XmlElement> xml;
    if (! entry.factory)
    {
        xml = juce::XmlDocument::parse (entry.file);
        if (xml == nullptr || xml->getStringAttribute ("module") != juce::String (reg[(size_t) moduleIndex].key))
            return false;
    }
    else if (entry.factoryIndex >= (int) dsp::modulePresets().size())
    {
        return false;
    }

    processor.getUndoManager().beginNewTransaction();
    resetModule (moduleIndex);
    auto& apvts = processor.getApvts();

    if (entry.factory)
    {
        if (entry.factoryIndex >= 0)
            for (const auto& [id, value] : dsp::modulePresets()[(size_t) entry.factoryIndex].values)
                if (auto* param = apvts.getParameter (id))
                    param->setValueNotifyingHost (param->convertTo0to1 (value));
    }
    else
    {
        // Only this module's own parameters are taken from the file.
        for (const auto& spec : reg[(size_t) moduleIndex].params)
            if (auto* child = xml->getChildByAttribute ("id", spec.id))
                if (auto* param = apvts.getParameter (spec.id))
                    param->setValueNotifyingHost (param->convertTo0to1 ((float) child->getDoubleAttribute ("value")));
    }

    moduleNames[moduleIndex] = entry.name;
    return true;
}

bool PresetManager::saveModulePreset (int moduleIndex, const juce::String& name)
{
    const auto trimmed = name.trim();
    const auto& reg = dsp::moduleRegistry();
    if (trimmed.isEmpty() || ! juce::isPositiveAndBelow (moduleIndex, (int) reg.size()))
        return false;

    const auto folder = modulePresetFolder (moduleIndex);
    if (! folder.createDirectory())
        return false;

    juce::XmlElement xml ("TTModulePreset");
    xml.setAttribute ("presetName", trimmed);
    xml.setAttribute ("module", reg[(size_t) moduleIndex].key);
    auto& apvts = processor.getApvts();
    for (const auto& spec : reg[(size_t) moduleIndex].params)
    {
        if (auto* param = apvts.getParameter (spec.id))
        {
            auto* child = xml.createNewChildElement ("Param");
            child->setAttribute ("id", spec.id);
            child->setAttribute ("value", (double) param->convertFrom0to1 (param->getValue()));
        }
    }

    const auto file = folder.getChildFile (juce::File::createLegalFileName (trimmed) + modulePresetExtension);
    if (! xml.writeTo (file))
        return false;

    moduleNames[moduleIndex] = trimmed;
    userModuleCache.erase (moduleIndex);
    return true;
}

juce::String PresetManager::getModuleCurrentName (int moduleIndex) const
{
    // A module never set on its own carries the values of the last chain preset.
    if (const auto it = moduleNames.find (moduleIndex); it != moduleNames.end())
        return it->second;
    return currentName;
}
} // namespace ttmix
