#include "MixRules.h"

#include <algorithm>
#include <cmath>
#include <map>

namespace ttmix::dsp::rules
{
namespace
{
const std::map<std::string, int>& ranks()
{
    static const std::map<std::string, int> r {
        // Repair: clean before anything makes the noise louder.
        { "denoise", 0 }, { "deplosive", 1 }, { "gate", 2 }, { "breath", 3 }, { "dereverb", 4 },
        // Pitch: correct on the dry voice, then build voices from it.
        { "tune", 10 }, { "formant", 11 }, { "harmony", 12 }, { "vocoder", 13 },
        // Auto level ride before EQ & compression.
        { "rider", 15 },
        // Corrective EQ.
        { "eq", 20 }, { "trackeq", 21 }, { "unmask", 22 },
        // Dynamics.
        { "comp", 30 }, { "opto", 31 }, { "trans", 32 }, { "parallel", 33 }, { "deess", 34 }, { "glue", 35 }, { "mband", 36 },
        // Colour.
        { "air", 38 }, { "sat", 40 }, { "amp", 41 }, { "tele", 42 },
        // Rhythm / movement.
        { "rfilter", 50 },
        // Space.
        { "doubler", 60 }, { "delay", 61 }, { "throw", 62 }, { "reverb", 63 },
        // Pumping on everything above, tails included.
        { "duck", 70 },
        // Master tone and width.
        { "refmatch", 80 }, { "mseq", 81 }, { "imager", 82 },
        // Safety.
        { "clipper", 88 }, { "lim", 90 }, { "dither", 99 },
    };
    return r;
}

bool isOneOf (const std::string& key, std::initializer_list<const char*> list)
{
    for (auto* k : list)
        if (key == k)
            return true;
    return false;
}

int indexOf (const std::vector<std::string>& keys, const char* key)
{
    for (size_t i = 0; i < keys.size(); ++i)
        if (keys[i] == key)
            return (int) i;
    return -1;
}

int firstOf (const std::vector<std::string>& keys, std::initializer_list<const char*> list)
{
    for (size_t i = 0; i < keys.size(); ++i)
        if (isOneOf (keys[i], list))
            return (int) i;
    return -1;
}

std::string lower (std::string s)
{
    for (auto& c : s)
        if (c >= 'A' && c <= 'Z')
            c = (char) (c - 'A' + 'a');
    return s;
}

bool contains (const std::string& s, std::initializer_list<const char*> words)
{
    for (auto* w : words)
        if (s.find (w) != std::string::npos)
            return true;
    return false;
}

std::string formatDb (float v)
{
    const int tenths = (int) std::lround (std::abs (v) * 10.0f);
    return std::to_string (tenths / 10) + "." + std::to_string (tenths % 10);
}
} // namespace

int stageRank (const std::string& key)
{
    const auto& r = ranks();
    const auto it = r.find (key);
    return it == r.end() ? 55 : it->second;
}

std::vector<std::string> standardOrder (const std::vector<std::string>& keys)
{
    auto out = keys;
    std::stable_sort (out.begin(), out.end(), [] (const std::string& a, const std::string& b)
                      { return stageRank (a) < stageRank (b); });
    return out;
}

std::vector<ChainWarning> checkChain (const std::vector<std::string>& keys)
{
    std::vector<ChainWarning> out;
    const int n = (int) keys.size();

    const int lim = indexOf (keys, "lim");
    if (lim >= 0)
        for (int i = lim + 1; i < n; ++i)
            if (! isOneOf (keys[(size_t) i], { "dither", "delay", "throw", "reverb" }))
                out.push_back ({ keys[(size_t) i], "\xc4\x90\xe1\xbb\xa9ng sau Limiter n\xc3\xaan c\xc3\xb3 th\xe1\xbb\x83 v\xc6\xb0\xe1\xbb\xa3t tr\xe1\xba\xa7n. Chuy\xe1\xbb\x83n l\xc3\xaan tr\xc6\xb0\xe1\xbb\x9b" "c Limiter." });

    const int dither = indexOf (keys, "dither");
    if (dither >= 0 && dither != n - 1)
        out.push_back ({ "dither", "Dither ph\xe1\xba\xa3i \xe1\xbb\x9f cu\xe1\xbb\x91i chu\xe1\xbb\x97i." });

    const int firstComp = firstOf (keys, { "comp", "glue", "parallel", "mband" });
    if (firstComp >= 0)
    {
        for (int i = 0; i < firstComp; ++i)
            if (isOneOf (keys[(size_t) i], { "delay", "throw", "reverb", "doubler" }))
                out.push_back ({ keys[(size_t) i], "\xc4\x90\xe1\xbb\xa9ng tr\xc6\xb0\xe1\xbb\x9b" "c Comp n\xc3\xaan \xc4\x91u\xc3\xb4i vang b\xe1\xbb\x8b n\xc3\xa9n b\xe1\xba\xb9p. Th\xc6\xb0\xe1\xbb\x9dng \xc4\x91\xe1\xba\xb7t sau Comp." });

        for (int i = firstComp + 1; i < n; ++i)
            if (isOneOf (keys[(size_t) i], { "denoise", "dereverb", "gate", "breath" }))
                out.push_back ({ keys[(size_t) i], "N\xc3\xaan \xc4\x91\xe1\xbb\xa9ng tr\xc6\xb0\xe1\xbb\x9b" "c Comp, v\xc3\xac Comp l\xc3\xa0m ti\xe1\xba\xbfng \xe1\xbb\x93n to l\xc3\xaan." });
    }

    const int tune = indexOf (keys, "tune");
    if (tune >= 0)
    {
        const int first = firstOf (keys, { "harmony", "vocoder", "doubler", "delay", "throw", "reverb" });
        if (first >= 0 && first < tune)
            out.push_back ({ "tune", "N\xc3\xaan \xc4\x91\xe1\xbb\xa9ng tr\xc6\xb0\xe1\xbb\x9b" "c Harmony v\xc3\xa0 hi\xe1\xbb\x87u \xe1\xbb\xa9ng kh\xc3\xb4ng gian \xc4\x91\xe1\xbb\x83 b\xe1\xba\xaft cao \xc4\x91\xe1\xbb\x99 chu\xe1\xba\xa9n." });
    }
    return out;
}

std::string routingHint (int role, int instrument, const std::vector<std::string>& keys,
                         bool projectHasVocal, bool projectHasBus)
{
    auto has = [&] (const char* k) { return indexOf (keys, k) >= 0; };

    // 808 / Bass without Duck or Unmask -> remind Kick sidechain
    if (role == 1 && (instrument == Bass808 || instrument == Bass) && ! has ("duck") && ! has ("unmask"))
        return "G\xe1\xbb\xa3i \xc3\xbd Sidechain: th\xc3\xaam Duck (SC Kick) \xc4\x91\xe1\xbb\x83 808/Bass g\xe1\xbb\x8dn v\xe1\xbb\x9bi Kick";

    // Beat / Pad / Bus when a Vocal exists in the project -> remind Unmask
    if (projectHasVocal && ! has ("unmask")
        && (role == 2 || (role == 1 && (instrument == Pad || instrument == Keys || instrument == SynthLead || instrument == General))))
        return "G\xe1\xbb\xa3i \xc3\xbd Bus/SC: th\xc3\xaam Unmask \xc4\x91\xe1\xbb\x83 nh\xe1\xba\xa1" "c n\xe1\xbb\x81n t\xe1\xbb\xb1 nh\xc6\xb0\xe1\xbb\x9dng Vocal";

    // Instrument / Vocal tracks when no Bus channel exists in project -> remind Bus grouping
    if ((role == 0 || role == 1) && ! projectHasBus && keys.size() >= 3)
        return "G\xe1\xbb\xa3i \xc3\xbd Bus: gom nh\xc3\xb3m qua k\xc3\xaanh Bus (Tr\xe1\xbb\x91ng/Beat) \xc4\x91\xe1\xbb\x83 keo d\xc3\xadnh h\xc6\xa1n";

    return {};
}

const std::array<Zone, numZones>& zones()
{
    static const std::array<Zone, numZones> z { {
        { "Tr\xe1\xba\xa7m", 30.0f, 120.0f },
        { "\xe1\xba\xa4m", 120.0f, 250.0f },
        { "\xc4\x90\xe1\xbb\xa5" "c", 250.0f, 500.0f },
        { "H\xe1\xbb\x99p", 500.0f, 1000.0f },
        { "R\xc3\xb5 l\xe1\xbb\x9di", 1000.0f, 2500.0f },
        { "Ch\xc3\xb3i", 2500.0f, 5000.0f },
        { "X\xc3\xac", 5000.0f, 9000.0f },
        { "S\xc3\xa1ng", 9000.0f, 16000.0f },
    } };
    return z;
}

const std::array<const char*, numInstruments>& instrumentNames()
{
    static const std::array<const char*, numInstruments> n { {
        "Nh\xe1\xba\xa1" "c c\xe1\xbb\xa5 chung", "Kick", "Snare / Clap", "Hi-hat / Cymbal", "Percussion", "808", "Bass",
        "Guitar \xc4\x91i\xe1\xbb\x87n", "Guitar m\xe1\xbb\x99" "c", "Piano / Keys", "Synth lead", "Pad", "D\xc3\xa2y (Strings)",
        "K\xc3\xa8n \xc4\x91\xe1\xbb\x93ng (Trumpet, Sax)", "S\xc3\xa1o / K\xc3\xa8n g\xe1\xbb\x97", "Nh\xe1\xba\xa1" "c c\xe1\xbb\xa5 d\xc3\xa2n gian", "Sample / FX",
    } };
    return n;
}

const std::array<const char*, numGenres>& genreNames()
{
    static const std::array<const char*, numGenres> n { {
        "Pop / Chung", "Cinematic / H\xc3\xa0o h\xc3\xb9ng", "Hip-hop / Trap", "EDM / House", "Rock / Metal", "Ballad / Acoustic",
    } };
    return n;
}

const std::array<float, numZones>& zoneTargets (int role, int instrument, int genre)
{
    // Finished masters, dB per octave. Measured long-term balance of released songs: roughly
    // flat from 120 Hz to 2.5 kHz, then falling about 5 dB per octave; the low end depends on
    // the genre (trap and EDM sit on their subs, rock and ballads keep them back).
    // 8 zones: low 30-120, warmth 120-250, mud 250-500, boxy 500-1k, clarity 1k-2.5k, harsh 2.5k-5k, sss 5k-9k, air 9k-16k.
    static const std::array<std::array<float, numZones>, numGenres> master { {
        { -3.0f, 0.0f, -1.0f, -1.5f, -2.0f, -4.0f, -9.0f, -12.0f },  // pop / general
        { -4.0f, 0.0f, -1.0f, -1.2f, -1.5f, -3.5f, -9.5f, -12.0f },  // cinematic, orchestral hybrid
        { 0.0f, -2.0f, -4.0f, -4.0f, -4.0f, -6.0f, -10.0f, -13.0f }, // hip-hop / trap
        { 0.0f, -2.0f, -3.0f, -3.0f, -3.0f, -5.0f, -8.0f, -11.0f },  // EDM / house
        { -5.0f, -1.0f, 0.0f, -0.5f, -1.0f, -3.0f, -8.0f, -12.0f },  // rock / metal
        { -7.0f, -1.0f, -1.0f, -1.5f, -2.0f, -4.0f, -9.0f, -12.0f }, // ballad / acoustic
    } };
    static const std::array<float, numZones> vocal { -18.0f, 0.0f, -1.0f, -3.5f, -6.0f, -9.0f, -14.0f, -20.0f };
    static const std::array<float, numZones> mix { 0.0f, -2.0f, -4.0f, -6.5f, -9.0f, -12.0f, -15.0f, -20.0f };
    static const std::array<std::array<float, numZones>, numInstruments> inst { {
        { 0.0f, -3.0f, -5.0f, -7.0f, -9.0f, -12.0f, -15.0f, -20.0f },     // general
        { 0.0f, -4.0f, -10.0f, -13.0f, -14.0f, -13.0f, -17.0f, -24.0f },  // kick: body low, scooped mids, click
        { -16.0f, -2.0f, -3.0f, -5.0f, -7.0f, -8.0f, -11.0f, -18.0f },    // snare / clap
        { -30.0f, -26.0f, -20.0f, -16.0f, -12.0f, -6.0f, -3.0f, -5.0f },  // hi-hat / cymbal
        { -8.0f, -5.0f, -6.0f, -7.0f, -8.0f, -9.0f, -10.0f, -13.0f },     // percussion
        { 0.0f, -4.0f, -14.0f, -20.0f, -26.0f, -34.0f, -40.0f, -46.0f },  // 808
        { 0.0f, -3.0f, -12.0f, -17.0f, -22.0f, -30.0f, -38.0f, -44.0f },  // bass
        { -12.0f, -3.0f, -2.0f, -3.0f, -4.0f, -7.0f, -12.0f, -18.0f },    // electric guitar
        { -14.0f, -3.0f, -3.0f, -4.5f, -6.0f, -8.0f, -11.0f, -16.0f },    // acoustic guitar
        { -8.0f, -2.0f, -3.0f, -5.0f, -7.0f, -10.0f, -14.0f, -20.0f },    // piano / keys
        { -18.0f, -6.0f, -3.0f, -3.5f, -4.0f, -6.0f, -10.0f, -16.0f },    // synth lead
        { -6.0f, -2.0f, -2.0f, -4.0f, -6.0f, -10.0f, -14.0f, -18.0f },    // pad
        { -6.0f, -2.0f, -2.0f, -3.5f, -5.0f, -8.0f, -12.0f, -18.0f },     // strings
        { -14.0f, -4.0f, -2.0f, -2.0f, -2.0f, -5.0f, -10.0f, -18.0f },    // brass
        { -16.0f, -8.0f, -4.0f, -3.0f, -2.0f, -5.0f, -9.0f, -15.0f },     // woodwinds
        { -22.0f, -6.0f, -3.0f, -3.0f, -3.0f, -5.0f, -9.0f, -15.0f },     // Vietnamese folk
        { 0.0f, -3.0f, -5.0f, -7.0f, -9.0f, -12.0f, -15.0f, -20.0f },     // sample / fx
    } };
    switch (role)
    {
        case 0: return vocal;
        case 1: return inst[(size_t) std::clamp (instrument, 0, numInstruments - 1)];
        case 3: return master[(size_t) std::clamp (genre, 0, numGenres - 1)];
        default: return mix;
    }
}

ZoneAnalysis analyseZones (const float* p, int bins, double sampleRate, int fftSize, int role, int instrument, int genre)
{
    ZoneAnalysis a;
    if (p == nullptr || bins < 2 || fftSize < 2 || sampleRate <= 0.0)
        return a;

    // Hann-windowed real FFT: a full-scale sine sums to about 1.5 * (N/4)^2 over its lobe.
    const double norm = 16.0 / (1.5 * (double) fftSize * (double) fftSize);
    const double binHz = sampleRate / (double) fftSize;

    double total = 0.0;
    for (int k = 1; k < bins; ++k)
        total += p[k];
    const double totalDb = 10.0 * std::log10 (total * norm * 0.5 + 1.0e-20);
    if (totalDb < -60.0)
        return a;

    const auto& z = zones();
    const auto& target = zoneTargets (role, instrument, genre);
    std::array<float, numZones> dev {};
    for (int i = 0; i < numZones; ++i)
    {
        const int k0 = std::max (1, (int) std::ceil (z[(size_t) i].lo / binHz));
        const int k1 = std::min (bins - 1, (int) std::floor (z[(size_t) i].hi / binHz));
        double sum = 0.0;
        for (int k = k0; k <= k1; ++k)
            sum += p[k];
        const double octaves = std::log2 (z[(size_t) i].hi / z[(size_t) i].lo);
        const float level = (float) (10.0 * std::log10 (sum * norm * 0.5 / octaves + 1.0e-20));
        a.zone[(size_t) i].levelDb = level;
        dev[(size_t) i] = level - target[(size_t) i];
    }

    // Overall level does not matter, only the balance. The reference is the median of the
    // zones where this source normally lives (within 12 dB of its loudest zone): a bass has
    // almost nothing above 2 kHz and must not make its own low end look too loud.
    const float top = *std::max_element (target.begin(), target.end());
    std::array<float, numZones> main {};
    int mainCount = 0;
    for (int i = 0; i < numZones; ++i)
        if (target[(size_t) i] >= top - 12.0f)
            main[(size_t) mainCount++] = dev[(size_t) i];
    for (int i = 1; i < mainCount; ++i) // insertion sort, at most 7 values
        for (int j = i; j > 0 && main[(size_t) j - 1] > main[(size_t) j]; --j)
            std::swap (main[(size_t) j - 1], main[(size_t) j]);
    const float median = mainCount % 2 == 1 ? main[(size_t) (mainCount / 2)]
                                            : 0.5f * (main[(size_t) (mainCount / 2 - 1)] + main[(size_t) (mainCount / 2)]);
    // A master is the finished product: 3 dB off is already audible on a big system.
    const bool master = role == 3;
    const float high = master ? 3.0f : 4.0f, tooHigh = master ? 6.0f : 7.0f, low = master ? -3.0f : -8.0f;
    for (int i = 0; i < numZones; ++i)
    {
        auto& r = a.zone[(size_t) i];
        r.deviation = dev[(size_t) i] - median;
        // Zones far outside the source's range: only a clear excess (bleed, hiss) counts.
        const bool outside = target[(size_t) i] < top - 20.0f;
        r.state = outside                ? (r.deviation >= 10.0f ? ZoneState::High : ZoneState::Ok)
                  : r.deviation >= tooHigh ? ZoneState::TooHigh
                  : r.deviation >= high    ? ZoneState::High
                  : r.deviation <= low     ? ZoneState::Low
                                           : ZoneState::Ok;
    }
    a.valid = true;
    return a;
}

EqFix suggestEqFix (int zoneIndex, float deviationDb, int role,
                    const std::array<float, 8>& freqs, const std::array<float, 8>& gains, int instrument)
{
    EqFix fix;
    if (zoneIndex < 0 || zoneIndex >= numZones)
        return fix;

    const auto& z = zones()[(size_t) zoneIndex];
    const float centre = std::sqrt (z.lo * z.hi);
    // Cuts can be generous; boosts stay gentle (a boost also adds level and limiter work).
    const bool boost = deviationDb < 0.0f;
    const float cut = boost ? std::clamp (-deviationDb * 0.6f, 1.0f, 4.0f) : -std::clamp (deviationDb * 0.6f, 2.0f, 6.0f);

    // Sources with no real low end: remove the rumble with the high-pass rather than a shelf.
    const bool highPassLows = role == 0
        || (role == 1 && (instrument == Snare || instrument == HiHat || instrument == Percussion || instrument == ElectricGuitar
                          || instrument == AcousticGuitar || instrument == SynthLead || instrument == Brass
                          || instrument == Woodwind || instrument == Folk));
    if (zoneIndex == 0 && highPassLows && ! boost)
    {
        fix.band = 0;
        fix.freq = (role == 1 && instrument == HiHat) ? 300.0f : (role == 1 && instrument == Snare) ? 80.0f : 100.0f;
        fix.gainDb = 0.0f;
        fix.q = 0.707f;
        return fix;
    }
    if (zoneIndex == 0)
    {
        fix.band = 1; // low shelf
        fix.freq = z.hi;
        fix.gainDb = cut;
        fix.q = 0.707f;
        return fix;
    }
    if (zoneIndex == numZones - 1)
    {
        fix.band = 6; // high shelf
        fix.freq = z.lo;
        fix.gainDb = cut;
        fix.q = 0.707f;
        return fix;
    }

    // Peak bands 2..5: prefer an unused band near the zone, otherwise the nearest one.
    int best = -1;
    float bestDist = 1.0e9f;
    for (int pass = 0; pass < 2 && best < 0; ++pass)
        for (int b = 2; b <= 5; ++b)
        {
            if (pass == 0 && std::abs (gains[(size_t) b]) > 0.5f)
                continue;
            const float d = std::abs (std::log2 (std::max (1.0f, freqs[(size_t) b]) / centre));
            if (d < bestDist)
            {
                bestDist = d;
                best = b;
            }
        }

    fix.band = best;
    fix.freq = centre;
    fix.gainDb = cut;
    fix.q = std::clamp (1.4f * centre / (z.hi - z.lo), 0.7f, 4.0f);
    return fix;
}

bool zoneFixable (ZoneState state, int role)
{
    return state >= ZoneState::High || (role == 3 && state == ZoneState::Low);
}

StereoIssue judgeStereo (float lowSideToMidDb, float sideToMidDb)
{
    // Side louder than mid: the channels cancel when summed, the mix vanishes in mono.
    if (sideToMidDb > 0.0f)
        return StereoIssue::OutOfPhase;
    // Subs on a PA or club rig are mono: stereo lows lose punch and can cancel.
    if (lowSideToMidDb > -15.0f)
        return StereoIssue::LowNotMono;
    // About -3 dB of side costs more than 1.5 dB when summed to mono.
    if (sideToMidDb > -3.0f)
        return StereoIssue::TooWide;
    return StereoIssue::None;
}

const char* stereoAdvice (StereoIssue issue)
{
    switch (issue)
    {
        case StereoIssue::OutOfPhase: return "L\xe1\xbb\x87" "ch pha: hai k\xc3\xaanh tri\xe1\xbb\x87t nhau, g\xe1\xbb\x99p mono s\xe1\xba\xbd m\xe1\xba\xa5t ti\xe1\xba\xbfng. Ki\xe1\xbb\x83m tra Imager v\xc3\xa0 plug-in l\xc3\xa0m r\xe1\xbb\x99ng.";
        case StereoIssue::LowNotMono: return "Tr\xe1\xba\xa7m ch\xc6\xb0" "a mono: loa sub s\xc3\xa2n kh\xe1\xba\xa5u, club ph\xc3\xa1t mono n\xc3\xaan s\xe1\xba\xbd m\xe1\xba\xa5t l\xe1\xbb\xb1" "c. B\xe1\xba\xadt Bass Mono trong Imager.";
        case StereoIssue::TooWide: return "Qu\xc3\xa1 r\xe1\xbb\x99ng: g\xe1\xbb\x99p mono m\xe1\xba\xa5t tr\xc3\xaan 1.5 dB. Gi\xe1\xba\xa3m Width ho\xe1\xba\xb7" "c thu h\xe1\xba\xb9p side.";
        case StereoIssue::None: break;
    }
    return "";
}

bool typicalLevelVsVocal (int role, const std::string& trackName, float& offsetDb, int instrument)
{
    const auto name = lower (trackName);
    if (role == 3)
        return false;

    if (role == 0)
    {
        offsetDb = contains (name, { "adlib", "ad-lib", "ad lib", "b\xc3\xa8", "harm", "double", "dbl", "backing", "bv", "choir" })
                       ? -6.0f
                       : 0.0f;
        return true;
    }
    if (role == 1 && instrument > General && instrument < numInstruments)
    {
        // Short-term loudness under the lead vocal, per instrument type.
        static const float typical[numInstruments] { -6.0f, -3.0f, -5.0f, -12.0f, -10.0f, -3.0f, -4.0f, -8.0f, -8.0f,
                                                      -8.0f, -7.0f, -12.0f, -10.0f, -8.0f, -9.0f, -7.0f, -10.0f };
        offsetDb = typical[instrument];
        return true;
    }
    if (contains (name, { "kick", "kik" }))
        offsetDb = -3.0f;
    else if (contains (name, { "808", "bass", "sub" }))
        offsetDb = -3.0f;
    else if (contains (name, { "snare", "clap", "snr" }))
        offsetDb = -5.0f;
    else if (contains (name, { "hat", "hh", "perc", "shaker", "ride", "cym" }))
        offsetDb = -12.0f;
    else if (contains (name, { "pad", "synth", "key", "piano", "guitar", "gtr", "pluck", "string", "violin", "cello", "lead", "melody",
                               "trumpet", "brass", "horn", "sax", "flute", "sao", "tranh", "bau", "nguyet", "bamboo" }))
        offsetDb = -8.0f;
    else if (contains (name, { "drum", "beat", "inst", "music", "nhac" }))
        offsetDb = -2.0f;
    else
        offsetDb = role == 2 ? -2.0f : -6.0f;
    return true;
}

BalanceHint balanceHint (int role, const std::string& trackName, float trackLufs, float vocalLufs, int instrument)
{
    BalanceHint h;
    float typical = 0.0f;
    if (trackLufs < -60.0f || vocalLufs < -60.0f || ! typicalLevelVsVocal (role, trackName, typical, instrument))
        return h;

    h.show = true;
    h.differenceDb = (trackLufs - vocalLufs) - typical;
    if (std::abs (h.differenceDb) < 2.5f)
        h.text = "\xe1\xbb\x94n";
    else if (h.differenceDb > 0.0f)
        h.text = "To h\xc6\xa1n m\xe1\xbb\xa9" "c th\xc6\xb0\xe1\xbb\x9dng g\xe1\xba\xb7p " + formatDb (h.differenceDb) + " dB";
    else
        h.text = "Nh\xe1\xbb\x8f h\xc6\xa1n m\xe1\xbb\xa9" "c th\xc6\xb0\xe1\xbb\x9dng g\xe1\xba\xb7p " + formatDb (h.differenceDb) + " dB";
    return h;
}

InputState judgeInput (float peakDb)
{
    if (peakDb < -60.0f)
        return InputState::Silent;
    if (peakDb < -30.0f)
        return InputState::TooLow;
    if (peakDb <= -3.0f)
        return InputState::Good;
    if (peakDb <= -0.3f)
        return InputState::Hot;
    return InputState::Clipping;
}
} // namespace ttmix::dsp::rules
