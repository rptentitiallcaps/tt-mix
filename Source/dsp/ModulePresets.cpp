#include "ModulePresets.h"

namespace ttmix::dsp
{
const std::vector<ModulePresetSpec>& modulePresets()
{
    // Choice parameters take the item index (0 = first item).
    static const std::vector<ModulePresetSpec> list {
        // ---- EQ ----
        { "eq", "Vocal rap s\xe1\xba\xa1" "ch", { { "eq1_on", 1 }, { "eq1_freq", 90 }, { "eq3_freq", 300 }, { "eq3_gain", -2 }, { "eq3_q", 1.2f },
                                     { "eq5_freq", 3000 }, { "eq5_gain", 2 }, { "eq7_freq", 10000 }, { "eq7_gain", 2.5f } } },
        { "eq", "Vocal s\xc3\xa1ng, tho\xc3\xa1ng", { { "eq1_on", 1 }, { "eq1_freq", 100 }, { "eq3_freq", 300 }, { "eq3_gain", -2.5f },
                                         { "eq6_freq", 5000 }, { "eq6_gain", 1.5f }, { "eq7_freq", 12000 }, { "eq7_gain", 4 } } },
        { "eq", "B\xe1\xbb\x9bt \xc4\x91\xe1\xbb\xa5" "c", { { "eq1_on", 1 }, { "eq1_freq", 80 }, { "eq3_freq", 350 }, { "eq3_gain", -4 }, { "eq3_q", 1.4f } } },
        { "eq", "808 v\xc3\xa0 bass", { { "eq1_on", 1 }, { "eq1_freq", 28 }, { "eq2_freq", 60 }, { "eq2_gain", 2 }, { "eq3_freq", 250 }, { "eq3_gain", -3 } } },
        { "eq", "Tr\xe1\xbb\x91ng ch\xe1\xba\xaf" "c", { { "eq1_on", 1 }, { "eq1_freq", 35 }, { "eq2_freq", 80 }, { "eq2_gain", 2 }, { "eq3_freq", 400 }, { "eq3_gain", -3 },
                                 { "eq6_freq", 5000 }, { "eq6_gain", 2 } } },
        { "eq", "Guitar g\xe1\xbb\x8dn", { { "eq1_on", 1 }, { "eq1_freq", 90 }, { "eq3_freq", 250 }, { "eq3_gain", -2 }, { "eq5_freq", 3000 }, { "eq5_gain", 1.5f },
                                 { "eq8_on", 1 }, { "eq8_freq", 12000 } } },
        { "eq", "Master nh\xe1\xba\xb9", { { "eq1_on", 1 }, { "eq1_freq", 25 }, { "eq2_gain", 0.8f }, { "eq7_freq", 12000 }, { "eq7_gain", 1.5f }, { "eq_phase", 1 } } },
        { "eq", "Master tuy\xe1\xba\xbfn t\xc3\xadnh (Linear)", { { "eq1_on", 1 }, { "eq1_freq", 28 }, { "eq_hpf_slope", 1 }, { "eq7_freq", 11000 }, { "eq7_gain", 1.2f }, { "eq_phase", 1 } } },
        { "eq", "Master M/S m\xe1\xbb\x9f c\xc3\xa1nh", { { "eq1_on", 1 }, { "eq1_freq", 120 }, { "eq7_freq", 10000 }, { "eq7_gain", 1.8f }, { "eq_ms_mode", 2 }, { "eq_phase", 1 } } },

        // ---- Compressor (comp_mode: 0=Classic, 1=FET 1176, 2=Opto LA-2A, 3=Vari-Mu) ----
        { "comp", "Vocal rap ch\xe1\xba\xaf" "c (FET)", { { "comp_mode", 1 }, { "comp_threshold", -20 }, { "comp_ratio", 4 }, { "comp_attack", 2 }, { "comp_release", 65 }, { "comp_knee", 4 }, { "comp_makeup", 4 } } },
        { "comp", "Vocal m\xe1\xbb\x81m (Opto)", { { "comp_mode", 2 }, { "comp_threshold", -22 }, { "comp_ratio", 2.5f }, { "comp_attack", 12 }, { "comp_release", 140 }, { "comp_knee", 10 }, { "comp_makeup", 3 } } },
        { "comp", "Vocal \xc4\x91\xe1\xbb\x81u (n\xc3\xa9n s\xc3\xa2u)", { { "comp_mode", 1 }, { "comp_threshold", -28 }, { "comp_ratio", 6 }, { "comp_attack", 1.5f }, { "comp_release", 60 }, { "comp_knee", 5 }, { "comp_makeup", 7 } } },
        { "comp", "Tr\xe1\xbb\x91ng \xc4\x91\xe1\xba\xadp (FET Punch)", { { "comp_mode", 1 }, { "comp_threshold", -18 }, { "comp_ratio", 4 }, { "comp_attack", 18 }, { "comp_release", 90 }, { "comp_knee", 3 }, { "comp_makeup", 3 } } },
        { "comp", "Bass gi\xe1\xbb\xaf \xc4\x91\xe1\xbb\x81u", { { "comp_mode", 0 }, { "comp_threshold", -20 }, { "comp_ratio", 4 }, { "comp_attack", 18 }, { "comp_release", 140 }, { "comp_makeup", 3 } } },
        { "comp", "N\xc3\xa9n song song (FET)", { { "comp_mode", 1 }, { "comp_threshold", -30 }, { "comp_ratio", 8 }, { "comp_attack", 0.8f }, { "comp_release", 75 }, { "comp_knee", 0 }, { "comp_makeup", 10 }, { "comp_mix", 50 } } },
        { "comp", "Bus / Master \xe1\xba\xa5m (Vari-Mu)", { { "comp_mode", 3 }, { "comp_threshold", -14 }, { "comp_ratio", 2 }, { "comp_attack", 25 }, { "comp_release", 180 }, { "comp_knee", 12 }, { "comp_makeup", 1.5f } } },

        // ---- Limiter (lim_style: 0=Trong, 1=Punchy, 2=Modern Loud) ----
        { "lim", "An to\xc3\xa0n (Trong)", { { "lim_style", 0 }, { "lim_input", 0 }, { "lim_ceiling", -1 }, { "lim_release", 50 } } },
        { "lim", "Streaming (Punchy)", { { "lim_style", 1 }, { "lim_input", 4 }, { "lim_ceiling", -1 }, { "lim_release", 80 } } },
        { "lim", "L\xe1\xbb\x9bn (Club / Modern)", { { "lim_style", 2 }, { "lim_input", 8 }, { "lim_ceiling", -1.0f }, { "lim_release", 30 } } },
        { "lim", "Ch\xe1\xba\xb7n \xc4\x91\xe1\xbb\x89nh vocal", { { "lim_style", 0 }, { "lim_input", 2 }, { "lim_ceiling", -1 }, { "lim_release", 20 } } },

        // ---- Gate ----
        { "gate", "Vocal ph\xc3\xb2ng \xe1\xbb\x93n", { { "gate_threshold", -50 }, { "gate_range", 20 }, { "gate_attack", 1 }, { "gate_hold", 50 }, { "gate_release", 150 } } },
        { "gate", "Tr\xe1\xbb\x91ng g\xe1\xbb\x8dn", { { "gate_threshold", -40 }, { "gate_range", 60 }, { "gate_attack", 0.5f }, { "gate_hold", 30 }, { "gate_release", 80 } } },
        { "gate", "Guitar \xe1\xbb\x93n", { { "gate_threshold", -55 }, { "gate_range", 40 }, { "gate_attack", 1 }, { "gate_hold", 50 }, { "gate_release", 120 } } },
        { "gate", "Metal ch\xe1\xba\xb7t", { { "gate_threshold", -45 }, { "gate_range", 80 }, { "gate_attack", 0.2f }, { "gate_hold", 20 }, { "gate_release", 50 } } },

        // ---- De-esser ----
        { "deess", "Gi\xe1\xbb\x8dng nam", { { "deess_freq", 5500 }, { "deess_threshold", -30 }, { "deess_range", 8 } } },
        { "deess", "Gi\xe1\xbb\x8dng n\xe1\xbb\xaf", { { "deess_freq", 7500 }, { "deess_threshold", -30 }, { "deess_range", 8 } } },
        { "deess", "X\xc3\xac m\xe1\xba\xa1nh", { { "deess_freq", 6500 }, { "deess_threshold", -38 }, { "deess_range", 14 } } },
        { "deess", "Nh\xe1\xba\xb9, t\xe1\xbb\xb1 nhi\xc3\xaan", { { "deess_freq", 6500 }, { "deess_threshold", -24 }, { "deess_range", 6 } } },
        { "deess", "C\xe1\xba\xa3 d\xe1\xba\xa3i (Wide)", { { "deess_freq", 6500 }, { "deess_threshold", -30 }, { "deess_range", 8 }, { "deess_mode", 1 } } },

        // ---- Breath ----
        { "breath", "Nh\xe1\xba\xb9", { { "breath_threshold", -35 }, { "breath_reduction", 6 }, { "breath_sensitivity", 50 } } },
        { "breath", "V\xe1\xbb\xab" "a", { { "breath_threshold", -35 }, { "breath_reduction", 12 }, { "breath_sensitivity", 50 } } },
        { "breath", "Rap nhanh", { { "breath_threshold", -30 }, { "breath_reduction", 18 }, { "breath_sensitivity", 70 } } },
        { "breath", "Ballad gi\xe1\xbb\xaf h\xc6\xa1i", { { "breath_threshold", -40 }, { "breath_reduction", 4 }, { "breath_sensitivity", 30 } } },

        // ---- Saturation ----
        { "sat", "Tape \xe1\xba\xa5m", { { "sat_drive", 6 }, { "sat_type", 0 }, { "sat_tone", -10 }, { "sat_mix", 100 }, { "sat_output", -1 } } },
        { "sat", "Tube vocal", { { "sat_drive", 8 }, { "sat_type", 1 }, { "sat_mix", 50 }, { "sat_output", -2 } } },
        { "sat", "808 b\xe1\xba\xa9n", { { "sat_drive", 18 }, { "sat_type", 3 }, { "sat_tone", -20 }, { "sat_mix", 70 }, { "sat_output", -4 } } },
        { "sat", "Rock g\xe1\xba\xaft", { { "sat_drive", 14 }, { "sat_type", 2 }, { "sat_tone", 10 }, { "sat_mix", 80 }, { "sat_output", -4 } } },
        { "sat", "Lo-fi t\xe1\xbb\x91i", { { "sat_drive", 10 }, { "sat_type", 0 }, { "sat_tone", -60 }, { "sat_output", -2 } } },

        // ---- Doubler ----
        { "doubler", "Nh\xe1\xba\xb9", { { "doubler_amount", 25 }, { "doubler_width", 60 }, { "doubler_detune", 5 }, { "doubler_delay", 15 } } },
        { "doubler", "R\xe1\xbb\x99ng", { { "doubler_amount", 50 }, { "doubler_width", 100 }, { "doubler_detune", 10 }, { "doubler_delay", 22 } } },
        { "doubler", "Hook d\xc3\xa0y", { { "doubler_amount", 70 }, { "doubler_width", 90 }, { "doubler_detune", 14 }, { "doubler_delay", 25 } } },
        { "doubler", "Adlib hai b\xc3\xaan", { { "doubler_amount", 40 }, { "doubler_width", 100 }, { "doubler_detune", 20 }, { "doubler_delay", 30 } } },

        // ---- Delay (division: 1 = 1/2, 2 = 1/2 D, 4 = 1/4, 5 = 1/4 D, 8 = 1/8 D, 10 = 1/16) ----
        { "delay", "Slap ng\xe1\xba\xafn", { { "delay_division", 10 }, { "delay_feedback", 10 }, { "delay_wet", 15 }, { "delay_highcut", 6000 } } },
        { "delay", "Vang 1/4 cho vocal", { { "delay_division", 4 }, { "delay_feedback", 30 }, { "delay_wet", 12 }, { "delay_duck", 60 } } },
        { "delay", "Ping-pong 1/8 ch\xe1\xba\xa5m", { { "delay_division", 8 }, { "delay_feedback", 35 }, { "delay_wet", 15 }, { "delay_pingpong", 1 }, { "delay_duck", 50 } } },
        { "delay", "Vang t\xe1\xbb\x91i, d\xc3\xa0i", { { "delay_division", 5 }, { "delay_feedback", 55 }, { "delay_wet", 20 }, { "delay_pingpong", 1 },
                                      { "delay_lowcut", 300 }, { "delay_highcut", 3000 }, { "delay_duck", 40 } } },
        { "delay", "Tape 1/2 ch\xe1\xba\xa5m", { { "delay_division", 2 }, { "delay_feedback", 65 }, { "delay_wet", 18 }, { "delay_highcut", 4000 } } },

        // ---- Reverb (reverb_engine: 0=FDN, 1=IR Plate, 2=IR Hall, 3=IR Room) ----
        { "reverb", "Ph\xc3\xb2ng nh\xe1\xbb\x8f (IR Room)", { { "reverb_engine", 3 }, { "reverb_predelay", 10 }, { "reverb_size", 28 }, { "reverb_decay", 0.65f }, { "reverb_damping", 8000 },
                                    { "reverb_lowcut", 200 }, { "reverb_width", 85 }, { "reverb_wet", 15 } } },
        { "reverb", "Plate vocal (IR Plate)", { { "reverb_engine", 1 }, { "reverb_predelay", 28 }, { "reverb_size", 52 }, { "reverb_decay", 1.6f }, { "reverb_damping", 9000 },
                                      { "reverb_lowcut", 230 }, { "reverb_wet", 18 } } },
        { "reverb", "Hall Ballad (IR Hall)", { { "reverb_engine", 2 }, { "reverb_predelay", 38 }, { "reverb_size", 82 }, { "reverb_decay", 2.6f }, { "reverb_damping", 6500 },
                                   { "reverb_lowcut", 200 }, { "reverb_wet", 20 } } },
        { "reverb", "Kh\xc3\xb4ng gian m\xe1\xbb\x9d (FDN)", { { "reverb_engine", 0 }, { "reverb_predelay", 60 }, { "reverb_size", 100 }, { "reverb_decay", 8 }, { "reverb_damping", 4000 },
                                        { "reverb_lowcut", 300 }, { "reverb_wet", 30 } } },
        { "reverb", "Ph\xc3\xb2ng tr\xe1\xbb\x91ng (IR Room)", { { "reverb_engine", 3 }, { "reverb_predelay", 0 }, { "reverb_size", 35 }, { "reverb_decay", 0.75f }, { "reverb_damping", 7000 },
                                          { "reverb_lowcut", 150 }, { "reverb_wet", 14 } } },

        // ---- Ducking ----
        { "duck", "Pump 1/4", { { "duck_source", 0 }, { "duck_division", 4 }, { "duck_depth", 70 }, { "duck_release", 60 }, { "duck_curve", 50 } } },
        { "duck", "Pump nh\xe1\xba\xb9", { { "duck_source", 0 }, { "duck_division", 4 }, { "duck_depth", 35 }, { "duck_release", 60 }, { "duck_curve", 40 } } },
        { "duck", "Pump 1/8", { { "duck_source", 0 }, { "duck_division", 7 }, { "duck_depth", 60 }, { "duck_release", 40 }, { "duck_curve", 50 } } },
        { "duck", "Theo kick (sidechain)", { { "duck_source", 1 }, { "duck_depth", 60 }, { "duck_release", 50 } } },

        // ---- Throw (tone: 0 = Clean, 1 = Telephone, 2 = Dark) ----
        { "throw", "Cu\xe1\xbb\x91i c\xc3\xa2u, \xc4\x91i\xe1\xbb\x87n tho\xe1\xba\xa1i", { { "throw_division", 4 }, { "throw_feedback", 45 }, { "throw_tone", 1 }, { "throw_wet", 60 } } },
        { "throw", "Cu\xe1\xbb\x91i c\xc3\xa2u, t\xe1\xbb\x91i", { { "throw_division", 8 }, { "throw_feedback", 55 }, { "throw_tone", 2 }, { "throw_wet", 55 } } },
        { "throw", "Cu\xe1\xbb\x91i c\xc3\xa2u, s\xe1\xba\xa1" "ch 1/2", { { "throw_division", 1 }, { "throw_feedback", 40 }, { "throw_tone", 0 }, { "throw_wet", 50 } } },

        // ---- Telephone ----
        { "tele", "\xc4\x90i\xe1\xbb\x87n tho\xe1\xba\xa1i", { { "tele_lowcut", 400 }, { "tele_highcut", 3200 }, { "tele_drive", 8 }, { "tele_bits", 12 } } },
        { "tele", "Radio c\xc5\xa9", { { "tele_lowcut", 300 }, { "tele_highcut", 4500 }, { "tele_drive", 12 }, { "tele_bits", 10 }, { "tele_downsample", 2 } } },
        { "tele", "Loa r\xc3\xa8", { { "tele_lowcut", 600 }, { "tele_highcut", 2500 }, { "tele_drive", 20 }, { "tele_bits", 8 }, { "tele_downsample", 3 } } },
        { "tele", "Lo-fi nh\xe1\xba\xb9", { { "tele_lowcut", 200 }, { "tele_highcut", 6000 }, { "tele_drive", 4 }, { "tele_bits", 12 }, { "tele_mix", 50 } } },

        // ---- Transient ----
        { "trans", "Tr\xe1\xbb\x91ng \xc4\x91\xe1\xba\xadp m\xe1\xba\xa1nh", { { "trans_attack", 50 }, { "trans_sustain", -20 } } },
        { "trans", "B\xe1\xbb\x9bt ti\xe1\xba\xbfng ph\xc3\xb2ng", { { "trans_sustain", -40 } } },
        { "trans", "M\xe1\xbb\x81m \xc4\x91\xe1\xba\xa7u ti\xe1\xba\xbfng", { { "trans_attack", -40 } } },
        { "trans", "D\xc3\xa0y \xc4\x91u\xc3\xb4i", { { "trans_sustain", 40 }, { "trans_output", -2 } } },

        // ---- Glue (ratio: 0 = 2:1, 1 = 4:1, 2 = 10:1; attack: 2 = 1 ms, 4 = 10 ms, 5 = 30 ms; release: 1 = 0.2 s, 6 = Auto) ----
        { "glue", "Keo bus tr\xe1\xbb\x91ng", { { "glue_threshold", -14 }, { "glue_ratio", 1 }, { "glue_attack", 5 }, { "glue_release", 6 }, { "glue_makeup", 2 }, { "glue_mix", 70 } } },
        { "glue", "Master nh\xe1\xba\xb9", { { "glue_threshold", -10 }, { "glue_ratio", 0 }, { "glue_attack", 5 }, { "glue_release", 6 }, { "glue_makeup", 1 }, { "glue_sc_hpf", 90 } } },
        { "glue", "Bus nh\xe1\xba\xa1" "c c\xe1\xbb\xa5", { { "glue_threshold", -12 }, { "glue_ratio", 0 }, { "glue_attack", 4 }, { "glue_release", 6 }, { "glue_makeup", 1.5f } } },
        { "glue", "\xc3\x89p ch\xe1\xba\xb7t", { { "glue_threshold", -20 }, { "glue_ratio", 2 }, { "glue_attack", 2 }, { "glue_release", 1 }, { "glue_makeup", 4 }, { "glue_mix", 60 } } },

        // ---- Parallel ----
        { "parallel", "Vocal d\xc3\xa0y", { { "parallel_amount", 30 }, { "parallel_crush", -30 }, { "parallel_attack", 1 }, { "parallel_release", 80 },
                                     { "parallel_punch", 2 }, { "parallel_air", 4 } } },
        { "parallel", "Tr\xe1\xbb\x91ng n\xc3\xa9n song song", { { "parallel_amount", 50 }, { "parallel_crush", -40 }, { "parallel_attack", 0.5f }, { "parallel_release", 60 },
                                               { "parallel_punch", 5 }, { "parallel_air", 2 } } },
        { "parallel", "Nh\xe1\xba\xb9", { { "parallel_amount", 20 }, { "parallel_crush", -25 }, { "parallel_attack", 3 }, { "parallel_release", 120 },
                               { "parallel_punch", 2 }, { "parallel_air", 2 } } },

        // ---- Rhythmic filter (type: 0 LP, 1 HP, 2 BP; shape: 0 Sine, 1 Triangle, 2 Saw Up, 5 Random) ----
        { "rfilter", "Wah 1/8", { { "rfilter_type", 2 }, { "rfilter_cutoff", 1200 }, { "rfilter_resonance", 50 }, { "rfilter_division", 7 }, { "rfilter_depth", 60 } } },
        { "rfilter", "M\xe1\xbb\x9f d\xe1\xba\xa7n m\xe1\xbb\x97i \xc3\xb4 nh\xe1\xbb\x8bp", { { "rfilter_type", 0 }, { "rfilter_cutoff", 800 }, { "rfilter_division", 0 }, { "rfilter_depth", 70 }, { "rfilter_shape", 2 } } },
        { "rfilter", "Pump house", { { "rfilter_type", 0 }, { "rfilter_cutoff", 3000 }, { "rfilter_resonance", 20 }, { "rfilter_division", 4 }, { "rfilter_depth", 25 } } },
        { "rfilter", "Ng\xe1\xba\xabu nhi\xc3\xaan lo-fi", { { "rfilter_type", 0 }, { "rfilter_cutoff", 2000 }, { "rfilter_resonance", 40 }, { "rfilter_division", 10 },
                                           { "rfilter_depth", 50 }, { "rfilter_shape", 5 } } },
        { "rfilter", "L\xe1\xbb\x8d" "c tr\xe1\xba\xa7m l\xe1\xba\xaf" "c", { { "rfilter_type", 1 }, { "rfilter_cutoff", 400 }, { "rfilter_division", 4 }, { "rfilter_depth", 50 }, { "rfilter_shape", 1 } } },

        // ---- Amp (character: 0 Clean, 1 Crunch, 2 Lead, 3 Metal; cabinet: 1 Combo, 2 Stack) ----
        { "amp", "Clean s\xe1\xba\xa1" "ch", { { "amp_gain", 30 }, { "amp_treble", 6 }, { "amp_character", 0 }, { "amp_cabinet", 1 } } },
        { "amp", "Crunch", { { "amp_gain", 55 }, { "amp_mid", 6 }, { "amp_treble", 6 }, { "amp_presence", 6 }, { "amp_character", 1 }, { "amp_cabinet", 2 } } },
        { "amp", "Lead", { { "amp_gain", 70 }, { "amp_bass", 6 }, { "amp_mid", 7 }, { "amp_treble", 6 }, { "amp_presence", 6 }, { "amp_character", 2 }, { "amp_cabinet", 2 } } },
        { "amp", "Metal", { { "amp_gain", 75 }, { "amp_bass", 6 }, { "amp_mid", 4 }, { "amp_treble", 6 }, { "amp_presence", 7 }, { "amp_character", 3 }, { "amp_cabinet", 2 } } },
        { "amp", "Vocal b\xe1\xba\xa9n", { { "amp_gain", 45 }, { "amp_bass", 4 }, { "amp_mid", 7 }, { "amp_presence", 6 }, { "amp_character", 1 }, { "amp_cabinet", 1 }, { "amp_mix", 50 } } },

        // ---- Tune (mode: 0 Natural, 1 Hard, 2 Ornament; scale 3 = Pentatonic Major) ----
        { "tune", "T\xe1\xbb\xb1 nhi\xc3\xaan", { { "tune_mode", 0 }, { "tune_speed", 60 }, { "tune_humanize", 30 } } },
        { "tune", "Robot c\xe1\xbb\xa9ng", { { "tune_mode", 1 }, { "tune_speed", 0 }, { "tune_humanize", 0 } } },
        { "tune", "Pop nhanh", { { "tune_mode", 0 }, { "tune_speed", 20 }, { "tune_humanize", 20 } } },
        { "tune", "Luy\xe1\xba\xbfn l\xc3\xa1y d\xc3\xa2n gian", { { "tune_mode", 2 }, { "tune_scale", 3 }, { "tune_speed", 80 }, { "tune_humanize", 50 } } },
        { "tune", "Theo n\xe1\xbb\x91t MIDI", { { "tune_midi", 1 }, { "tune_speed", 10 } } },

        // ---- Formant ----
        { "formant", "Gi\xe1\xbb\x8dng d\xc3\xa0y", { { "formant_pitch", 0 }, { "formant_formant", -3 } } },
        { "formant", "Formant xu\xe1\xbb\x91ng s\xc3\xa2u", { { "formant_pitch", 0 }, { "formant_formant", -6 } } },
        { "formant", "Gi\xe1\xbb\x8dng qu\xe1\xbb\xb7", { { "formant_pitch", -12 }, { "formant_formant", -4 } } },
        { "formant", "Gi\xe1\xbb\x8dng nh\xe1\xbb\x8f, cao", { { "formant_pitch", 0 }, { "formant_formant", 4 } } },
        { "formant", "Gi\xe1\xbb\x8dng tr\xe1\xba\xbb con", { { "formant_pitch", 5 }, { "formant_formant", 5 } } },

        // ---- Harmony (mode: 0 Scale, 1 Semitones, 2 MIDI) ----
        { "harmony", "B\xc3\xa8 4 gi\xe1\xbb\x8dng", { { "harm_wet", 60 } } },
        { "harmony", "B\xc3\xa8 tr\xc3\xaan nh\xe1\xba\xb9", { { "harm_wet", 50 }, { "harm_v2_on", 0 }, { "harm_v3_on", 0 }, { "harm_v4_on", 0 }, { "harm_v1_pan", 0 } } },
        { "harmony", "Qu\xc3\xa3ng 8 tr\xc3\xaan d\xc6\xb0\xe1\xbb\x9bi", { { "harm_mode", 1 }, { "harm_v1_interval", 12 }, { "harm_v2_interval", -12 }, { "harm_v3_on", 0 }, { "harm_v4_on", 0 } } },
        { "harmony", "Hook d\xc3\xa0y 8 gi\xe1\xbb\x8dng", { { "harm_wet", 65 }, { "harm_v5_on", 1 }, { "harm_v6_on", 1 }, { "harm_v7_on", 1 }, { "harm_v8_on", 1 },
                                           { "harm_v5_level", -10 }, { "harm_v6_level", -10 }, { "harm_v7_level", -10 }, { "harm_v8_level", -10 } } },
        { "harmony", "Theo n\xe1\xbb\x91t MIDI", { { "harm_mode", 2 } } },

        // ---- Tracking EQ ----
        { "trackeq", "L\xc3\xa0m \xe1\xba\xa5m n\xe1\xbb\x91t g\xe1\xbb\x91" "c", { { "trackeq_harmonic", 1 }, { "trackeq_gain", 3 }, { "trackeq_q", 4 } } },
        { "trackeq", "S\xc3\xa1ng b\xe1\xbb\x99i \xc3\xa2m 2", { { "trackeq_harmonic", 2 }, { "trackeq_gain", 3 }, { "trackeq_q", 6 } } },
        { "trackeq", "H\xe1\xba\xa1 c\xe1\xbb\x99ng h\xc6\xb0\xe1\xbb\x9fng", { { "trackeq_harmonic", 1 }, { "trackeq_gain", -4 }, { "trackeq_q", 8 } } },

        // ---- Imager ----
        { "imager", "Bass mono", { { "imager_width", 100 }, { "imager_bass_mono", 1 }, { "imager_mono_freq", 120 } } },
        { "imager", "R\xe1\xbb\x99ng", { { "imager_width", 130 }, { "imager_bass_mono", 1 }, { "imager_mono_freq", 150 } } },
        { "imager", "R\xe1\xba\xa5t r\xe1\xbb\x99ng", { { "imager_width", 170 }, { "imager_bass_mono", 1 }, { "imager_mono_freq", 200 } } },
        { "imager", "H\xe1\xba\xb9p", { { "imager_width", 40 } } },

        // ---- Unmask ----
        { "unmask", "Nh\xe1\xba\xb9", { { "unmask_amount", 30 } } },
        { "unmask", "V\xe1\xbb\xab" "a", { { "unmask_amount", 50 } } },
        { "unmask", "M\xe1\xba\xa1nh, v\xc3\xb9ng r\xc3\xb5 l\xe1\xbb\x9di", { { "unmask_amount", 75 }, { "unmask_sensitivity", 60 }, { "unmask_focus", 1 } } },

        // ---- Multiband ----
        { "mband", "OTT nh\xe1\xba\xb9", { { "mband_depth", 25 } } },
        { "mband", "OTT v\xe1\xbb\xab" "a", { { "mband_depth", 50 } } },
        { "mband", "OTT m\xe1\xba\xa1nh", { { "mband_depth", 90 }, { "mband_output", -3 } } },
        { "mband", "Ch\xe1\xbb\x89 n\xc3\xa9n xu\xe1\xbb\x91ng", { { "mband_depth", 50 }, { "mband_upward", 0 }, { "mband_downward", 60 } } },
        { "mband", "K\xc3\xa9o chi ti\xe1\xba\xbft l\xc3\xaan", { { "mband_depth", 50 }, { "mband_upward", 70 }, { "mband_downward", 10 } } },

        // ---- M/S EQ ----
        { "mseq", "Master s\xc3\xa1ng", { { "mseq_mid_high_gain", 1.5f }, { "mseq_side_high_gain", 2 } } },
        { "mseq", "Tr\xe1\xba\xa7m g\xe1\xbb\x8dn \xe1\xbb\x9f gi\xe1\xbb\xaf" "a", { { "mseq_side_lowcut", 150 } } },
        { "mseq", "Vocal r\xc3\xb5 h\xc6\xa1n", { { "mseq_mid_bell_freq", 2500 }, { "mseq_mid_bell_gain", 1.5f } } },
        { "mseq", "R\xe1\xbb\x99ng nh\xe1\xba\xb9", { { "mseq_side_lowcut", 120 }, { "mseq_side_bell_gain", 1.5f } } },

        // ---- Dither (bits: 0 = 24, 2 = 16, 3 = 12, 4 = 8) ----
        { "dither", "CD 16-bit", { { "dither_bits", 2 }, { "dither_shaping", 1 } } },
        { "dither", "24-bit", { { "dither_bits", 0 }, { "dither_shaping", 0 } } },
        { "dither", "Lo-fi 12-bit", { { "dither_bits", 3 }, { "dither_shaping", 0 } } },
        { "dither", "8-bit", { { "dither_bits", 4 }, { "dither_shaping", 0 } } },

        // ---- Reference match ----
        { "refmatch", "Nh\xe1\xba\xb9", { { "refmatch_amount", 30 } } },
        { "refmatch", "V\xe1\xbb\xab" "a", { { "refmatch_amount", 50 } } },
        { "refmatch", "S\xc3\xa1t b\xc3\xa0i tham chi\xe1\xba\xbfu", { { "refmatch_amount", 85 }, { "refmatch_speed", 30 } } },

        // ---- Denoise ----
        { "denoise", "Nh\xe1\xba\xb9", { { "denoise_reduction", 6 } } },
        { "denoise", "V\xe1\xbb\xab" "a", { { "denoise_reduction", 12 } } },
        { "denoise", "Ph\xc3\xb2ng \xe1\xbb\x93n", { { "denoise_reduction", 18 }, { "denoise_threshold", 10 }, { "denoise_smoothing", 60 } } },
        { "denoise", "M\xe1\xba\xa1nh", { { "denoise_reduction", 25 }, { "denoise_threshold", 8 }, { "denoise_smoothing", 70 } } },

        // ---- Vocoder (carrier: 0 Pitch, 1 MIDI, 3 Noise; chord: 1 Octave, 3 Major, 4 Minor) ----
        { "vocoder", "Robot \xc4\x91\xc6\xa1n", { { "vocoder_bands", 2 } } },
        { "vocoder", "H\xe1\xbb\xa3p \xc3\xa2m tr\xc6\xb0\xe1\xbb\x9fng", { { "vocoder_chord", 3 }, { "vocoder_bands", 2 }, { "vocoder_mix", 65 } } },
        { "vocoder", "H\xe1\xbb\xa3p \xc3\xa2m th\xe1\xbb\xa9, t\xe1\xbb\x91i", { { "vocoder_chord", 4 }, { "vocoder_formant", -3 }, { "vocoder_bands", 2 }, { "vocoder_mix", 65 } } },
        { "vocoder", "Qu\xc3\xa3ng 8", { { "vocoder_chord", 1 }, { "vocoder_bands", 2 } } },
        { "vocoder", "Theo n\xe1\xbb\x91t MIDI", { { "vocoder_carrier", 1 }, { "vocoder_bands", 3 }, { "vocoder_mix", 80 } } },
        { "vocoder", "Th\xc3\xac th\xe1\xba\xa7m", { { "vocoder_carrier", 3 }, { "vocoder_sibilance", 60 }, { "vocoder_mix", 60 } } },

        // ---- Vocal Rider ----
        { "rider", "Vocal nh\xe1\xba\xb9", { { "rider_target", -18 }, { "rider_range", 4 }, { "rider_speed", 0 } } },
        { "rider", "Rap nhanh", { { "rider_target", -14 }, { "rider_range", 8 }, { "rider_speed", 1 } } },
        { "rider", "Theo nh\xe1\xba\xa1" "c (Ext SC)", { { "rider_target", -16 }, { "rider_range", 10 }, { "rider_ext", 1 } } },

        // ---- Opto Comp ----
        { "opto", "Vocal m\xc6\xb0\xe1\xbb\xa3t", { { "opto_peak", 35 }, { "opto_gain", 3 }, { "opto_mode", 0 }, { "opto_emph", 20 } } },
        { "opto", "Gh\xc3\xacm ch\xe1\xba\xb7t", { { "opto_peak", 60 }, { "opto_gain", 6 }, { "opto_mode", 1 }, { "opto_emph", 35 } } },
        { "opto", "Bass tr\xc3\xb2n", { { "opto_peak", 45 }, { "opto_gain", 4 }, { "opto_mode", 0 }, { "opto_emph", 0 } } },

        // ---- Air EQ ----
        { "air", "Tho\xc3\xa1ng vocal 20k", { { "air_band", 3 }, { "air_gain", 3.5f }, { "air_sub", 0.0f } } },
        { "air", "S\xc3\xa1ng m\xe1\xbb\x8bn 40k", { { "air_band", 4 }, { "air_gain", 5.0f }, { "air_sub", 1.0f } } },
        { "air", "R\xc3\xb5 l\xe1\xbb\x9di 10k", { { "air_band", 2 }, { "air_gain", 2.5f }, { "air_sub", 0.5f } } },

        // ---- Clipper ----
        { "clipper", "Master s\xe1\xba\xa1" "ch", { { "clip_drive", 2.5f }, { "clip_ceiling", -0.5f }, { "clip_soft", 40 } } },
        { "clipper", "Trap to", { { "clip_drive", 6.0f }, { "clip_ceiling", -0.3f }, { "clip_soft", 20 } } },
        { "clipper", "Tr\xe1\xbb\x91ng \xc4\x91\xe1\xba\xadp", { { "clip_drive", 4.5f }, { "clip_ceiling", -1.0f }, { "clip_soft", 55 } } },

        // ---- De-Reverb ----
        { "dereverb", "Ph\xc3\xb2ng nh\xe1\xbb\x8f nh\xe1\xba\xb9", { { "dereverb_amount", 30 }, { "dereverb_tail", 500 }, { "dereverb_smooth", 60 } } },
        { "dereverb", "Kh\xe1\xbb\xad vang vocal", { { "dereverb_amount", 55 }, { "dereverb_tail", 900 }, { "dereverb_smooth", 50 } } },
        { "dereverb", "C\xe1\xba\xaft \xc4\x91u\xc3\xb4i m\xe1\xba\xa1nh", { { "dereverb_amount", 80 }, { "dereverb_tail", 1400 }, { "dereverb_smooth", 40 } } },

        // ---- De-Plosive & Phase ----
        { "deplosive", "Vocal Pop/Ballad nh\xe1\xba\xb9", { { "deplosive_amount", 45 }, { "deplosive_freq", 200 }, { "deplosive_sub", 1.5f }, { "deplosive_phase_auto", 1 } } },
        { "deplosive", "Rap / Podcast g\xe1\xba\xa7n mic", { { "deplosive_amount", 75 }, { "deplosive_freq", 240 }, { "deplosive_sub", 2.2f }, { "deplosive_phase_auto", 1 } } },
        { "deplosive", "Ch\xe1\xbb\x89 c\xc3\xa2n pha headroom", { { "deplosive_amount", 0 }, { "deplosive_phase_auto", 1 } } },
    };
    return list;
}
} // namespace ttmix::dsp
