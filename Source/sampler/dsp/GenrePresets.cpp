#include "GenrePresets.h"

#include <algorithm>

namespace ttmix::sampler
{
namespace
{
GenrePadRole role (Tag t, float gainDb = 0.0f, int choke = 0, bool mono = false, bool oneShot = true,
                   float releaseMs = 80.0f, const char* fx0 = "", const char* fx1 = "",
                   float sendA = 0.0f, float sendB = 0.0f, int outOverride = -1)
{
    GenrePadRole r;
    r.tag = t;
    r.gainDb = gainDb;
    r.choke = choke;
    r.mono = mono;
    r.oneShot = oneShot;
    r.releaseMs = releaseMs;
    r.output = outOverride >= 0 ? outOverride : defaultOutputForTag (t);
    r.fxHints = { fx0, fx1 };
    r.sendA = sendA;
    r.sendB = sendB;
    return r;
}

// Helper to build a compact list of hits for one pad across steps.
void addHits (std::vector<PatternPadHit>& out, int pad, std::initializer_list<int> steps, int vel = 104)
{
    for (int s : steps)
        out.push_back ({ pad, s, vel });
}

GenrePreset makeTrap()
{
    GenrePreset g;
    g.id = GenreId::Trap;
    g.slug = "trap";
    g.name = "TRAP";
    g.family = 4;
    g.bpm = 140.0f;
    g.swing = 0.0f;
    g.repeatStep = 3; // 1/16
    g.scale = Scale::Minor;
    g.defaultTonic = 0; // C minor
    g.isMinor = true;
    g.keysTag = Tag::Bell;
    g.keysOutput = 6;

    // Pad 0..15 (bottom-left to top-right):
    // 0:Kick 1:808 2:Snare 3:Clap | 4:Hat 5:OpenHat 6:Perc 7:Perc
    // 8:Vox 9:Vox 10:Bell 11:Keys | 12:Fx 13:Fx 14:Cymbal 15:808(slide/alt)
    g.pads = {
        role (Tag::Kick,    0.0f,  0, true,  true,  60.0f,  "trans", "eq",    0.0f,  0.0f),
        role (Tag::Bass808, -1.0f, 2, true,  false, 130.0f, "sat",   "eq",    0.0f,  0.0f),
        role (Tag::Snare,   -0.5f, 0, false, true,  90.0f,  "comp",  "eq",    0.12f, 0.0f),
        role (Tag::Clap,    -1.0f, 0, false, true,  90.0f,  "eq",    "trans", 0.18f, 0.05f),
        role (Tag::Hat,     -3.5f, 1, false, true,  45.0f,  "eq",    "",      0.04f, 0.0f),
        role (Tag::OpenHat, -4.0f, 1, false, true,  90.0f,  "eq",    "",      0.10f, 0.0f),
        role (Tag::Perc,    -3.0f, 0, false, true,  80.0f,  "eq",    "",      0.14f, 0.08f),
        role (Tag::Perc,    -3.5f, 0, false, true,  80.0f,  "eq",    "",      0.12f, 0.10f),
        role (Tag::Vox,     -2.5f, 0, false, false, 240.0f, "eq",    "comp",  0.26f, 0.18f),
        role (Tag::Vox,     -3.0f, 0, false, false, 240.0f, "tele",  "eq",    0.28f, 0.22f),
        role (Tag::Bell,    -3.0f, 0, false, false, 320.0f, "eq",    "",      0.24f, 0.16f),
        role (Tag::Keys,    -3.0f, 0, false, false, 300.0f, "eq",    "",      0.22f, 0.12f),
        role (Tag::Fx,      -5.0f, 0, false, true,  180.0f, "eq",    "",      0.25f, 0.20f),
        role (Tag::Fx,      -5.0f, 0, false, true,  180.0f, "eq",    "",      0.20f, 0.25f),
        role (Tag::Cymbal,  -5.5f, 0, false, true,  220.0f, "eq",    "",      0.20f, 0.0f),
        role (Tag::Bass808, -1.5f, 2, true,  false, 130.0f, "sat",   "eq",    0.0f,  0.0f),
    };

    // Pattern 1: Core half-time trap bounce (16 steps)
    {
        GenrePattern p;
        p.name = "C\xc6\xa0 B\xe1\xba\xa2N";
        p.steps = 16;
        addHits (p.hits, 0, { 0, 7, 10 }, 118);
        addHits (p.hits, 1, { 0, 10, 14 }, 112);
        addHits (p.hits, 3, { 8 }, 116);
        addHits (p.hits, 4, { 0, 2, 4, 6, 8, 10, 12, 14 }, 92);
        addHits (p.hits, 4, { 11, 15 }, 68);
        addHits (p.hits, 5, { 6 }, 86);
        addHits (p.hits, 6, { 13 }, 80);
        p.keyNotes = { { 0, 4, 0, 4, 92 }, { 6, 4, 3, 4, 86 }, { 10, 4, 7, 4, 90 }, { 14, 2, 8, 4, 82 } };
        g.patterns.push_back (std::move (p));
    }
    // Pattern 2: Rolling hi-hat bounce (16 steps)
    {
        GenrePattern p;
        p.name = "HAT CU\xe1\xbb\x98N";
        p.steps = 16;
        addHits (p.hits, 0, { 0, 6, 10 }, 116);
        addHits (p.hits, 1, { 0, 6, 12 }, 110);
        addHits (p.hits, 2, { 8 }, 118);
        addHits (p.hits, 3, { 8 }, 94);
        addHits (p.hits, 4, { 0, 2, 4, 5, 6, 8, 10, 11, 12, 13, 14, 15 }, 88);
        addHits (p.hits, 5, { 14 }, 82);
        addHits (p.hits, 7, { 3, 11 }, 74);
        p.keyNotes = { { 0, 3, 0, 4, 90 }, { 4, 3, 7, 4, 84 }, { 8, 4, 3, 4, 92 }, { 12, 4, 2, 4, 82 } };
        g.patterns.push_back (std::move (p));
    }
    // Pattern 3: 32-step dark drop
    {
        GenrePattern p;
        p.name = "CAO TR\xc3\x80O 32";
        p.steps = 32;
        addHits (p.hits, 0, { 0, 10, 16, 22, 26 }, 120);
        addHits (p.hits, 1, { 0, 10, 14, 16, 26, 30 }, 114);
        addHits (p.hits, 2, { 8, 24 }, 118);
        addHits (p.hits, 3, { 8, 24, 31 }, 102);
        addHits (p.hits, 4, { 0, 2, 4, 6, 8, 10, 12, 14, 16, 18, 20, 22, 24, 26, 27, 28, 29, 30 }, 90);
        addHits (p.hits, 5, { 6, 22 }, 88);
        addHits (p.hits, 14, { 0 }, 94);
        p.keyNotes = { { 0, 6, 0, 4, 96 }, { 8, 6, 7, 4, 88 }, { 16, 6, 8, 4, 92 }, { 24, 6, 7, 4, 90 } };
        g.patterns.push_back (std::move (p));
    }
    return g;
}

GenrePreset makeRage()
{
    GenrePreset g;
    g.id = GenreId::Rage;
    g.slug = "rage";
    g.name = "RAGE";
    g.family = 0;
    g.bpm = 152.0f;
    g.swing = 0.0f;
    g.repeatStep = 4; // 1/16T
    g.scale = Scale::Minor;
    g.defaultTonic = 5; // F minor
    g.isMinor = true;
    g.keysTag = Tag::Synth;
    g.keysOutput = 6;

    g.pads = {
        role (Tag::Kick,    0.5f,  0, true,  true,  55.0f,  "sat",   "trans", 0.0f,  0.0f),
        role (Tag::Bass808, 0.5f,  2, true,  false, 110.0f, "sat",   "comp",  0.0f,  0.0f),
        role (Tag::Snare,   0.0f,  0, false, true,  85.0f,  "trans", "sat",   0.10f, 0.0f),
        role (Tag::Clap,    -0.5f, 0, false, true,  85.0f,  "sat",   "eq",    0.14f, 0.0f),
        role (Tag::Hat,     -3.0f, 1, false, true,  40.0f,  "eq",    "",      0.04f, 0.0f),
        role (Tag::OpenHat, -3.5f, 1, false, true,  80.0f,  "eq",    "sat",   0.08f, 0.0f),
        role (Tag::Perc,    -2.5f, 0, false, true,  75.0f,  "sat",   "",      0.10f, 0.08f),
        role (Tag::Cymbal,  -4.5f, 0, false, true,  200.0f, "eq",    "",      0.18f, 0.0f),
        role (Tag::Synth,   -2.0f, 0, false, false, 220.0f, "sat",   "imager", 0.20f, 0.14f),
        role (Tag::Synth,   -2.5f, 0, false, false, 220.0f, "eq",    "doubler", 0.22f, 0.16f),
        role (Tag::Pluck,   -2.5f, 0, false, false, 180.0f, "eq",    "",      0.18f, 0.18f),
        role (Tag::Bell,    -3.0f, 0, false, false, 260.0f, "eq",    "",      0.22f, 0.16f),
        role (Tag::Vox,     -2.5f, 0, false, false, 200.0f, "sat",   "eq",    0.24f, 0.20f),
        role (Tag::Fx,      -4.5f, 0, false, true,  160.0f, "eq",    "",      0.22f, 0.18f),
        role (Tag::Fx,      -4.5f, 0, false, true,  160.0f, "sat",   "",      0.18f, 0.22f),
        role (Tag::Bass808, 0.0f,  2, true,  false, 110.0f, "sat",   "eq",    0.0f,  0.0f),
    };

    // Pattern 1: Heavy distorted 808 + saw lead pulse (16 steps)
    {
        GenrePattern p;
        p.name = "SYNTH RAGE";
        p.steps = 16;
        addHits (p.hits, 0, { 0, 3, 10 }, 122);
        addHits (p.hits, 1, { 0, 3, 6, 10, 14 }, 120);
        addHits (p.hits, 3, { 8 }, 120);
        addHits (p.hits, 4, { 0, 2, 4, 6, 8, 10, 12, 14 }, 96);
        addHits (p.hits, 5, { 4, 12 }, 90);
        p.keyNotes = { { 0, 3, 0, 4, 108 }, { 3, 3, 0, 4, 100 }, { 6, 4, 7, 4, 106 }, { 10, 3, 8, 4, 104 }, { 13, 3, 7, 4, 100 } };
        g.patterns.push_back (std::move (p));
    }
    // Pattern 2: Aggressive stutter bounce (16 steps)
    {
        GenrePattern p;
        p.name = "B\xc3\x99NG N\xe1\xbb\x94";
        p.steps = 16;
        addHits (p.hits, 0, { 0, 2, 10, 12 }, 122);
        addHits (p.hits, 1, { 0, 2, 6, 10, 12, 15 }, 120);
        addHits (p.hits, 2, { 8 }, 122);
        addHits (p.hits, 3, { 8, 14 }, 104);
        addHits (p.hits, 4, { 0, 1, 2, 4, 6, 8, 9, 10, 12, 14, 15 }, 92);
        addHits (p.hits, 7, { 0 }, 96);
        p.keyNotes = { { 0, 2, 0, 4, 110 }, { 4, 2, 3, 4, 104 }, { 8, 4, 5, 4, 108 }, { 12, 4, 7, 4, 106 } };
        g.patterns.push_back (std::move (p));
    }
    return g;
}

GenrePreset makeCinematic()
{
    GenrePreset g;
    g.id = GenreId::Cinematic;
    g.slug = "cinematic";
    g.name = "CINEMATIC";
    g.family = 2;
    g.bpm = 96.0f;
    g.swing = 0.0f;
    g.repeatStep = 1; // 1/8
    g.scale = Scale::Minor;
    g.defaultTonic = 2; // D minor
    g.isMinor = true;
    g.keysTag = Tag::Strings;
    g.keysOutput = 6;

    g.pads = {
        role (Tag::Kick,    0.0f,  0, true,  true,  180.0f, "eq",    "comp",  0.22f, 0.0f),
        role (Tag::Bass,    -1.0f, 2, true,  false, 350.0f, "eq",    "sat",   0.14f, 0.0f),
        role (Tag::Perc,    -1.0f, 0, false, true,  160.0f, "comp",  "eq",    0.28f, 0.08f),
        role (Tag::Snare,   -1.5f, 0, false, true,  140.0f, "eq",    "trans", 0.30f, 0.08f),
        role (Tag::Perc,    -2.5f, 0, false, true,  120.0f, "eq",    "",      0.26f, 0.12f),
        role (Tag::Cymbal,  -4.0f, 0, false, true,  450.0f, "eq",    "imager", 0.36f, 0.10f),
        role (Tag::Fx,      -3.0f, 0, false, true,  400.0f, "eq",    "",      0.34f, 0.22f),
        role (Tag::Fx,      -3.5f, 0, false, true,  400.0f, "eq",    "",      0.38f, 0.26f),
        role (Tag::Strings, -2.0f, 0, false, false, 600.0f, "eq",    "imager", 0.42f, 0.12f),
        role (Tag::Strings, -2.5f, 0, false, false, 600.0f, "eq",    "",      0.44f, 0.14f),
        role (Tag::Piano,   -2.5f, 0, false, false, 480.0f, "eq",    "comp",  0.36f, 0.16f),
        role (Tag::Atmos,   -4.0f, 0, false, false, 900.0f, "eq",    "imager", 0.48f, 0.24f),
        role (Tag::Wind,    -3.0f, 0, false, false, 520.0f, "eq",    "",      0.40f, 0.18f),
        role (Tag::Bell,    -3.5f, 0, false, false, 500.0f, "eq",    "",      0.42f, 0.24f),
        role (Tag::Vox,     -3.0f, 0, false, false, 550.0f, "eq",    "comp",  0.46f, 0.22f),
        role (Tag::Atmos,   -4.0f, 0, false, false, 900.0f, "eq",    "",      0.50f, 0.20f),
    };

    // Pattern 1: Epic trailer pulse (16 steps)
    {
        GenrePattern p;
        p.name = "NH\xe1\xbb\x8aP PHIM";
        p.steps = 16;
        addHits (p.hits, 0, { 0, 6, 12 }, 118);
        addHits (p.hits, 2, { 0, 4, 8, 12, 14 }, 102);
        addHits (p.hits, 3, { 8 }, 110);
        addHits (p.hits, 4, { 2, 6, 10, 14, 15 }, 82);
        addHits (p.hits, 5, { 0 }, 92);
        p.keyNotes = { { 0, 8, 0, 3, 94 }, { 8, 4, 8, 3, 90 }, { 12, 4, 10, 3, 96 } };
        g.patterns.push_back (std::move (p));
    }
    // Pattern 2: Rising tension ostinato (32 steps)
    {
        GenrePattern p;
        p.name = "D\xe1\xbb\x92N N\xc3\x89N 32";
        p.steps = 32;
        addHits (p.hits, 0, { 0, 12, 16, 24, 28, 30 }, 118);
        addHits (p.hits, 2, { 0, 4, 8, 12, 16, 20, 24, 26, 28, 30 }, 100);
        addHits (p.hits, 4, { 2, 6, 10, 14, 18, 22, 25, 27, 29, 31 }, 84);
        addHits (p.hits, 6, { 0, 16 }, 96);
        p.keyNotes = { { 0, 8, 0, 4, 88 }, { 8, 8, 3, 4, 92 }, { 16, 8, 5, 4, 96 }, { 24, 8, 7, 4, 104 } };
        g.patterns.push_back (std::move (p));
    }
    return g;
}

GenrePreset makeBoomBap()
{
    GenrePreset g;
    g.id = GenreId::BoomBap;
    g.slug = "boombap";
    g.name = "BOOM BAP";
    g.family = 1;
    g.bpm = 90.0f;
    g.swing = 0.34f;
    g.repeatStep = 3; // 1/16
    g.scale = Scale::PentaMinor;
    g.defaultTonic = 9; // A minor pentatonic
    g.isMinor = true;
    g.keysTag = Tag::Keys;
    g.keysOutput = 6;

    g.pads = {
        role (Tag::Kick,    0.0f,  0, true,  true,  70.0f,  "comp",  "sat",   0.0f,  0.0f),
        role (Tag::Snare,   0.0f,  0, false, true,  95.0f,  "comp",  "sat",   0.14f, 0.0f),
        role (Tag::Hat,     -3.5f, 1, false, true,  50.0f,  "eq",    "",      0.06f, 0.0f),
        role (Tag::OpenHat, -4.0f, 1, false, true,  95.0f,  "eq",    "",      0.10f, 0.0f),
        role (Tag::Kick,    -1.0f, 0, true,  true,  70.0f,  "eq",    "sat",   0.0f,  0.0f),
        role (Tag::Clap,    -2.0f, 0, false, true,  90.0f,  "eq",    "",      0.14f, 0.0f),
        role (Tag::Bass,    -1.0f, 2, true,  false, 150.0f, "sat",   "eq",    0.0f,  0.0f),
        role (Tag::Cymbal,  -5.0f, 0, false, true,  240.0f, "eq",    "",      0.18f, 0.0f),
        role (Tag::Keys,    -2.5f, 3, false, false, 260.0f, "sat",   "eq",    0.18f, 0.10f),
        role (Tag::Keys,    -2.5f, 3, false, false, 260.0f, "sat",   "eq",    0.18f, 0.10f),
        role (Tag::Piano,   -2.5f, 3, false, false, 280.0f, "eq",    "sat",   0.20f, 0.12f),
        role (Tag::Guitar,  -3.0f, 3, false, false, 240.0f, "eq",    "",      0.18f, 0.10f),
        role (Tag::Vox,     -2.5f, 4, false, false, 220.0f, "tele",  "eq",    0.20f, 0.16f),
        role (Tag::Vox,     -3.0f, 4, false, false, 220.0f, "eq",    "",      0.22f, 0.16f),
        role (Tag::Perc,    -3.5f, 0, false, true,  85.0f,  "eq",    "",      0.12f, 0.06f),
        role (Tag::Fx,      -5.0f, 0, false, true,  160.0f, "tele",  "",      0.18f, 0.14f),
    };

    // Pattern 1: Classic 90s head-nod (16 steps)
    {
        GenrePattern p;
        p.name = "C\xe1\xbb\x94 \xc4\x90I\xe1\xbb\x82N";
        p.steps = 16;
        addHits (p.hits, 0, { 0, 7, 10 }, 118);
        addHits (p.hits, 1, { 4, 12 }, 116);
        addHits (p.hits, 2, { 0, 2, 4, 6, 8, 10, 12, 14 }, 88);
        addHits (p.hits, 3, { 14 }, 84);
        addHits (p.hits, 8, { 0, 6 }, 94);
        addHits (p.hits, 9, { 8, 14 }, 90);
        p.keyNotes = { { 0, 4, 0, 3, 92 }, { 6, 2, 3, 3, 86 }, { 8, 4, 5, 3, 90 }, { 14, 2, 7, 3, 84 } };
        g.patterns.push_back (std::move (p));
    }
    // Pattern 2: Dusty ghost-snare groove (16 steps)
    {
        GenrePattern p;
        p.name = "GHOST SNARE";
        p.steps = 16;
        addHits (p.hits, 0, { 0, 2, 10 }, 116);
        addHits (p.hits, 1, { 4, 12 }, 116);
        addHits (p.hits, 1, { 7, 15 }, 54);
        addHits (p.hits, 2, { 0, 2, 4, 6, 8, 10, 12, 14 }, 84);
        addHits (p.hits, 14, { 9 }, 72);
        p.keyNotes = { { 0, 6, 0, 3, 90 }, { 8, 4, 7, 3, 86 }, { 12, 4, 10, 3, 88 } };
        g.patterns.push_back (std::move (p));
    }
    return g;
}

GenrePreset makeLoFi()
{
    GenrePreset g;
    g.id = GenreId::LoFi;
    g.slug = "lofi";
    g.name = "LO-FI";
    g.family = 3;
    g.bpm = 78.0f;
    g.swing = 0.42f;
    g.repeatStep = 1; // 1/8
    g.scale = Scale::Major;
    g.defaultTonic = 5; // F major
    g.isMinor = false;
    g.keysTag = Tag::Piano;
    g.keysOutput = 6;

    g.pads = {
        role (Tag::Kick,    -1.0f, 0, true,  true,  90.0f,  "rfilter", "sat", 0.04f, 0.0f),
        role (Tag::Snare,   -1.5f, 0, false, true,  110.0f, "rfilter", "sat", 0.18f, 0.04f),
        role (Tag::Hat,     -5.0f, 1, false, true,  60.0f,  "rfilter", "",    0.08f, 0.0f),
        role (Tag::OpenHat, -5.5f, 1, false, true,  100.0f, "rfilter", "",    0.12f, 0.0f),
        role (Tag::Perc,    -4.0f, 0, false, true,  95.0f,  "eq",      "",    0.16f, 0.08f),
        role (Tag::Perc,    -4.5f, 0, false, true,  95.0f,  "rfilter", "",    0.18f, 0.10f),
        role (Tag::Bass,    -2.0f, 2, true,  false, 200.0f, "rfilter", "sat", 0.0f,  0.0f),
        role (Tag::Atmos,   -6.0f, 0, false, false, 600.0f, "rfilter", "",    0.26f, 0.10f),
        role (Tag::Piano,   -2.5f, 0, false, false, 420.0f, "rfilter", "sat", 0.28f, 0.14f),
        role (Tag::Keys,    -2.5f, 0, false, false, 420.0f, "sat",     "eq",  0.30f, 0.16f),
        role (Tag::Guitar,  -3.0f, 0, false, false, 360.0f, "rfilter", "",    0.26f, 0.16f),
        role (Tag::Bell,    -4.0f, 0, false, false, 380.0f, "rfilter", "",    0.32f, 0.20f),
        role (Tag::Vox,     -4.0f, 0, false, false, 320.0f, "tele",    "eq",  0.30f, 0.22f),
        role (Tag::Fx,      -6.0f, 0, false, true,  240.0f, "rfilter", "",    0.24f, 0.16f),
        role (Tag::Cymbal,  -6.5f, 0, false, true,  260.0f, "rfilter", "",    0.22f, 0.0f),
        role (Tag::Atmos,   -6.5f, 0, false, false, 600.0f, "eq",      "",    0.28f, 0.12f),
    };

    // Pattern 1: Lazy chill beats (16 steps)
    {
        GenrePattern p;
        p.name = "M\xc6\xaf" "A \xc4\x90\xc3\x8aM";
        p.steps = 16;
        addHits (p.hits, 0, { 0, 10 }, 104);
        addHits (p.hits, 1, { 4, 12 }, 98);
        addHits (p.hits, 2, { 0, 2, 4, 6, 8, 10, 12, 14 }, 72);
        addHits (p.hits, 4, { 6, 15 }, 64);
        p.keyNotes = { { 0, 6, 0, 4, 78 }, { 6, 2, 4, 4, 72 }, { 8, 6, 9, 3, 76 }, { 14, 2, 7, 4, 70 } };
        g.patterns.push_back (std::move (p));
    }
    // Pattern 2: Dusty jazz swing (16 steps)
    {
        GenrePattern p;
        p.name = "PH\xc3\x92NG TR\xc3\x80";
        p.steps = 16;
        addHits (p.hits, 0, { 0, 6, 10 }, 102);
        addHits (p.hits, 1, { 4, 12 }, 96);
        addHits (p.hits, 1, { 15 }, 48);
        addHits (p.hits, 2, { 0, 2, 4, 6, 8, 10, 12, 14 }, 68);
        addHits (p.hits, 3, { 14 }, 70);
        p.keyNotes = { { 0, 4, 2, 4, 76 }, { 4, 4, 7, 4, 74 }, { 8, 4, 0, 4, 78 }, { 12, 4, 4, 4, 72 } };
        g.patterns.push_back (std::move (p));
    }
    return g;
}

GenrePreset makeHouse()
{
    GenrePreset g;
    g.id = GenreId::House;
    g.slug = "house";
    g.name = "HOUSE";
    g.family = 2;
    g.bpm = 124.0f;
    g.swing = 0.14f;
    g.repeatStep = 3; // 1/16
    g.scale = Scale::Minor;
    g.defaultTonic = 9; // A minor
    g.isMinor = true;
    g.keysTag = Tag::Keys;
    g.keysOutput = 6;

    g.pads = {
        role (Tag::Kick,    0.0f,  0, true,  true,  65.0f,  "comp",  "eq",    0.0f,  0.0f),
        role (Tag::Clap,    -0.5f, 0, false, true,  90.0f,  "eq",    "trans", 0.16f, 0.04f),
        role (Tag::Hat,     -3.5f, 1, false, true,  45.0f,  "eq",    "",      0.06f, 0.0f),
        role (Tag::OpenHat, -3.0f, 1, false, true,  85.0f,  "eq",    "",      0.10f, 0.0f),
        role (Tag::Snare,   -1.5f, 0, false, true,  85.0f,  "eq",    "",      0.14f, 0.04f),
        role (Tag::Perc,    -3.0f, 0, false, true,  80.0f,  "eq",    "",      0.16f, 0.08f),
        role (Tag::Perc,    -3.5f, 0, false, true,  80.0f,  "eq",    "",      0.14f, 0.10f),
        role (Tag::Cymbal,  -5.0f, 0, false, true,  220.0f, "eq",    "",      0.22f, 0.0f),
        role (Tag::Bass,    -1.0f, 2, true,  false, 120.0f, "comp",  "eq",    0.0f,  0.0f),
        role (Tag::Bass,    -1.5f, 2, true,  false, 120.0f, "sat",   "eq",    0.0f,  0.0f),
        role (Tag::Keys,    -2.5f, 0, false, false, 240.0f, "eq",    "imager", 0.22f, 0.14f),
        role (Tag::Synth,   -2.5f, 0, false, false, 220.0f, "eq",    "",      0.22f, 0.16f),
        role (Tag::Vox,     -2.5f, 0, false, false, 240.0f, "eq",    "comp",  0.26f, 0.18f),
        role (Tag::Vox,     -3.0f, 0, false, false, 240.0f, "eq",    "",      0.24f, 0.22f),
        role (Tag::Fx,      -4.5f, 0, false, true,  200.0f, "eq",    "",      0.26f, 0.20f),
        role (Tag::Fx,      -4.5f, 0, false, true,  200.0f, "eq",    "",      0.24f, 0.22f),
    };

    // Pattern 1: Four-on-the-floor club groove (16 steps)
    {
        GenrePattern p;
        p.name = "4/4 S\xc3\x80N";
        p.steps = 16;
        addHits (p.hits, 0, { 0, 4, 8, 12 }, 120);
        addHits (p.hits, 1, { 4, 12 }, 112);
        addHits (p.hits, 2, { 0, 3, 4, 7, 8, 11, 12, 15 }, 80);
        addHits (p.hits, 3, { 2, 6, 10, 14 }, 96);
        addHits (p.hits, 5, { 14 }, 82);
        p.keyNotes = { { 0, 3, 0, 3, 98 }, { 3, 2, 0, 3, 88 }, { 6, 2, 3, 3, 94 }, { 10, 3, 5, 3, 96 }, { 14, 2, 7, 3, 92 } };
        g.patterns.push_back (std::move (p));
    }
    // Pattern 2: Deep percussive roller (16 steps)
    {
        GenrePattern p;
        p.name = "DEEP GROOVE";
        p.steps = 16;
        addHits (p.hits, 0, { 0, 4, 8, 12 }, 118);
        addHits (p.hits, 1, { 4, 12 }, 108);
        addHits (p.hits, 3, { 2, 6, 10, 14 }, 92);
        addHits (p.hits, 5, { 3, 9, 15 }, 84);
        addHits (p.hits, 6, { 6, 11 }, 78);
        p.keyNotes = { { 0, 2, 0, 4, 90 }, { 6, 2, 7, 4, 88 }, { 12, 3, 3, 4, 92 } };
        g.patterns.push_back (std::move (p));
    }
    return g;
}

GenrePreset makeUkGarage()
{
    GenrePreset g;
    g.id = GenreId::UkGarage;
    g.slug = "ukg";
    g.name = "UK GARAGE / STUTTER";
    g.family = 4;
    g.bpm = 132.0f;
    g.swing = 0.54f;
    g.repeatStep = 3; // 1/16
    g.scale = Scale::Minor;
    g.defaultTonic = 7; // G minor
    g.isMinor = true;
    g.keysTag = Tag::Keys;
    g.keysOutput = 6;

    g.pads = {
        role (Tag::Kick,    0.0f,  0, true,  true,  60.0f,  "trans", "eq",    0.0f,  0.0f),
        role (Tag::Snare,   -0.5f, 0, false, true,  75.0f,  "trans", "eq",    0.12f, 0.04f),
        role (Tag::Hat,     -3.0f, 1, false, true,  40.0f,  "eq",    "",      0.06f, 0.0f),
        role (Tag::OpenHat, -3.5f, 1, false, true,  75.0f,  "eq",    "",      0.10f, 0.0f),
        role (Tag::Clap,    -1.5f, 0, false, true,  80.0f,  "eq",    "",      0.14f, 0.06f),
        role (Tag::Perc,    -2.5f, 0, false, true,  70.0f,  "trans", "",      0.14f, 0.08f),
        role (Tag::Perc,    -3.0f, 0, false, true,  70.0f,  "eq",    "",      0.12f, 0.10f),
        role (Tag::Bass808, -1.0f, 2, true,  false, 110.0f, "sat",   "comp",  0.0f,  0.0f),
        role (Tag::Vox,     -2.0f, 3, false, false, 150.0f, "gate",  "eq",    0.20f, 0.18f),
        role (Tag::Vox,     -2.0f, 3, false, false, 150.0f, "gate",  "eq",    0.22f, 0.20f),
        role (Tag::Keys,    -2.5f, 0, false, false, 200.0f, "eq",    "imager", 0.20f, 0.14f),
        role (Tag::Pluck,   -2.5f, 0, false, false, 160.0f, "eq",    "",      0.18f, 0.16f),
        role (Tag::Synth,   -2.5f, 0, false, false, 180.0f, "eq",    "",      0.20f, 0.14f),
        role (Tag::Fx,      -4.5f, 0, false, true,  160.0f, "eq",    "",      0.24f, 0.20f),
        role (Tag::Cymbal,  -5.0f, 0, false, true,  200.0f, "eq",    "",      0.20f, 0.0f),
        role (Tag::Bass,    -1.5f, 2, true,  false, 110.0f, "eq",    "sat",   0.0f,  0.0f),
    };

    // Pattern 1: 2-step skippy UKG (16 steps)
    {
        GenrePattern p;
        p.name = "2-STEP SKIP";
        p.steps = 16;
        addHits (p.hits, 0, { 0, 10 }, 118);
        addHits (p.hits, 1, { 4, 12 }, 114);
        addHits (p.hits, 1, { 7, 15 }, 64);
        addHits (p.hits, 2, { 2, 3, 6, 9, 10, 14 }, 88);
        addHits (p.hits, 3, { 2, 10 }, 84);
        addHits (p.hits, 5, { 5, 13 }, 78);
        p.keyNotes = { { 0, 2, 0, 3, 98 }, { 3, 2, 3, 3, 92 }, { 6, 2, 5, 3, 94 }, { 10, 3, 7, 3, 96 }, { 14, 2, 10, 3, 90 } };
        g.patterns.push_back (std::move (p));
    }
    // Pattern 2: Stutter house-garage chop (16 steps)
    {
        GenrePattern p;
        p.name = "STUTTER CHOP";
        p.steps = 16;
        addHits (p.hits, 0, { 0, 4, 8, 12 }, 116);
        addHits (p.hits, 1, { 4, 12 }, 108);
        addHits (p.hits, 2, { 2, 3, 6, 7, 10, 11, 14, 15 }, 86);
        addHits (p.hits, 8, { 0, 2, 3, 6, 8, 10, 11, 14 }, 96);
        p.keyNotes = { { 0, 2, 0, 4, 94 }, { 3, 1, 0, 4, 86 }, { 6, 2, 7, 4, 92 }, { 11, 2, 5, 4, 90 }, { 14, 2, 3, 4, 88 } };
        g.patterns.push_back (std::move (p));
    }
    return g;
}

GenrePreset makeRockIndie()
{
    GenrePreset g;
    g.id = GenreId::RockIndie;
    g.slug = "rock";
    g.name = "ROCK / INDIE";
    g.family = 0;
    g.bpm = 118.0f;
    g.swing = 0.06f;
    g.repeatStep = 1; // 1/8
    g.scale = Scale::Major;
    g.defaultTonic = 4; // E major
    g.isMinor = false;
    g.keysTag = Tag::Guitar;
    g.keysOutput = 6;

    g.pads = {
        role (Tag::Kick,    0.0f,  0, true,  true,  80.0f,  "comp",  "eq",    0.04f, 0.0f),
        role (Tag::Snare,   0.0f,  0, false, true,  105.0f, "comp",  "sat",   0.18f, 0.0f),
        role (Tag::Hat,     -3.0f, 1, false, true,  55.0f,  "eq",    "",      0.08f, 0.0f),
        role (Tag::OpenHat, -3.5f, 1, false, true,  110.0f, "eq",    "",      0.12f, 0.0f),
        role (Tag::Cymbal,  -4.0f, 0, false, true,  280.0f, "eq",    "",      0.22f, 0.0f),
        role (Tag::Cymbal,  -4.5f, 0, false, true,  280.0f, "eq",    "",      0.24f, 0.0f),
        role (Tag::Perc,    -2.5f, 0, false, true,  95.0f,  "eq",    "comp",  0.16f, 0.0f),
        role (Tag::Perc,    -3.0f, 0, false, true,  95.0f,  "eq",    "",      0.16f, 0.0f),
        role (Tag::Bass,    -1.0f, 2, true,  false, 160.0f, "amp",   "comp",  0.0f,  0.0f),
        role (Tag::Guitar,  -2.0f, 0, false, false, 280.0f, "amp",   "eq",    0.20f, 0.10f),
        role (Tag::Guitar,  -2.5f, 0, false, false, 280.0f, "amp",   "imager", 0.24f, 0.14f),
        role (Tag::Keys,    -3.0f, 0, false, false, 300.0f, "eq",    "",      0.20f, 0.10f),
        role (Tag::Vox,     -2.5f, 0, false, false, 260.0f, "comp",  "eq",    0.22f, 0.14f),
        role (Tag::Vox,     -3.0f, 0, false, false, 260.0f, "sat",   "eq",    0.24f, 0.16f),
        role (Tag::Fx,      -4.5f, 0, false, true,  200.0f, "eq",    "",      0.20f, 0.14f),
        role (Tag::Fx,      -4.5f, 0, false, true,  200.0f, "eq",    "",      0.20f, 0.14f),
    };

    // Pattern 1: Driving indie 8th groove (16 steps)
    {
        GenrePattern p;
        p.name = "INDIE DRIVE";
        p.steps = 16;
        addHits (p.hits, 0, { 0, 6, 8, 14 }, 116);
        addHits (p.hits, 1, { 4, 12 }, 118);
        addHits (p.hits, 2, { 0, 2, 4, 6, 8, 10, 12, 14 }, 94);
        addHits (p.hits, 4, { 0 }, 96);
        p.keyNotes = { { 0, 4, 0, 3, 98 }, { 4, 4, 7, 3, 94 }, { 8, 4, 9, 3, 96 }, { 12, 4, 5, 3, 94 } };
        g.patterns.push_back (std::move (p));
    }
    // Pattern 2: Open-hat chorus push (16 steps)
    {
        GenrePattern p;
        p.name = "\xc4\x90I\xe1\xbb\x86P KH\xc3\x9a" "C";
        p.steps = 16;
        addHits (p.hits, 0, { 0, 2, 8, 10, 14 }, 118);
        addHits (p.hits, 1, { 4, 12 }, 120);
        addHits (p.hits, 3, { 0, 2, 4, 6, 8, 10, 12, 14 }, 92);
        addHits (p.hits, 4, { 0, 8 }, 100);
        addHits (p.hits, 6, { 15 }, 88);
        p.keyNotes = { { 0, 2, 0, 4, 102 }, { 2, 2, 4, 4, 96 }, { 4, 4, 7, 4, 100 }, { 8, 4, 9, 4, 102 }, { 12, 4, 11, 4, 98 } };
        g.patterns.push_back (std::move (p));
    }
    return g;
}

GenrePreset makeDanGian()
{
    GenrePreset g;
    g.id = GenreId::DanGian;
    g.slug = "dangian";
    g.name = "D\xc3\x82N GIAN";
    g.family = 3;
    g.bpm = 104.0f;
    g.swing = 0.12f;
    g.repeatStep = 1; // 1/8
    g.scale = Scale::PentaNorth;
    g.defaultTonic = 0; // C ngu cung Bac (C D F G A)
    g.isMinor = false;
    g.keysTag = Tag::Folk;
    g.keysOutput = 6;

    g.pads = {
        role (Tag::Kick,    0.0f,  0, true,  true,  90.0f,  "eq",    "comp",  0.10f, 0.0f),
        role (Tag::Snare,   -1.0f, 0, false, true,  100.0f, "eq",    "trans", 0.16f, 0.04f),
        role (Tag::Hat,     -3.5f, 1, false, true,  55.0f,  "eq",    "",      0.08f, 0.0f),
        role (Tag::Perc,    -2.0f, 0, false, true,  95.0f,  "eq",    "trans", 0.18f, 0.06f),
        role (Tag::Folk,    -2.0f, 0, false, false, 360.0f, "eq",    "",      0.28f, 0.14f),
        role (Tag::Folk,    -2.0f, 0, false, false, 360.0f, "eq",    "",      0.28f, 0.14f),
        role (Tag::Folk,    -2.5f, 0, false, false, 380.0f, "eq",    "",      0.30f, 0.16f),
        role (Tag::Folk,    -2.5f, 0, false, false, 380.0f, "eq",    "",      0.30f, 0.16f),
        role (Tag::Wind,    -2.5f, 0, false, false, 440.0f, "eq",    "",      0.34f, 0.18f),
        role (Tag::Strings, -2.5f, 0, false, false, 440.0f, "eq",    "imager", 0.34f, 0.14f),
        role (Tag::Pluck,   -2.0f, 0, false, false, 320.0f, "eq",    "",      0.26f, 0.14f),
        role (Tag::Bell,    -3.5f, 0, false, false, 420.0f, "eq",    "",      0.32f, 0.18f),
        role (Tag::Bass808, -1.5f, 2, true,  false, 160.0f, "sat",   "eq",    0.0f,  0.0f),
        role (Tag::Vox,     -2.5f, 0, false, false, 340.0f, "eq",    "comp",  0.30f, 0.18f),
        role (Tag::Fx,      -4.5f, 0, false, true,  240.0f, "eq",    "",      0.28f, 0.20f),
        role (Tag::Perc,    -2.5f, 0, false, true,  95.0f,  "eq",    "",      0.20f, 0.08f),
    };

    // Pattern 1: Folk-modern bounce (16 steps, ngu cung Bac)
    {
        GenrePattern p;
        p.name = "NG\xc5\xa8 CUNG";
        p.steps = 16;
        addHits (p.hits, 0, { 0, 6, 10 }, 114);
        addHits (p.hits, 1, { 4, 12 }, 108);
        addHits (p.hits, 2, { 0, 2, 4, 6, 8, 10, 12, 14 }, 82);
        addHits (p.hits, 3, { 2, 7, 14 }, 90);
        addHits (p.hits, 15, { 11, 15 }, 80);
        p.keyNotes = { { 0, 3, 0, 4, 92 }, { 3, 3, 2, 4, 86 }, { 6, 2, 5, 4, 90 }, { 8, 4, 7, 4, 96 }, { 12, 4, 9, 4, 90 } };
        g.patterns.push_back (std::move (p));
    }
    // Pattern 2: Festival drum drive (16 steps)
    {
        GenrePattern p;
        p.name = "TR\xe1\xbb\x90NG H\xe1\xbb\x98I";
        p.steps = 16;
        addHits (p.hits, 0, { 0, 3, 8, 11, 14 }, 118);
        addHits (p.hits, 1, { 4, 12 }, 112);
        addHits (p.hits, 3, { 0, 2, 4, 6, 8, 10, 12, 14, 15 }, 92);
        addHits (p.hits, 15, { 6, 10, 14 }, 88);
        p.keyNotes = { { 0, 2, 7, 4, 96 }, { 2, 2, 5, 4, 90 }, { 4, 4, 2, 4, 92 }, { 8, 4, 0, 4, 98 }, { 12, 4, 5, 4, 94 } };
        g.patterns.push_back (std::move (p));
    }
    return g;
}

GenrePreset makePop()
{
    GenrePreset g;
    g.id = GenreId::Pop;
    g.slug = "pop";
    g.name = "POP";
    g.family = 2;
    g.bpm = 118.0f;
    g.swing = 0.08f;
    g.repeatStep = 3; // 1/16
    g.scale = Scale::Major;
    g.defaultTonic = 0; // C major
    g.isMinor = false;
    g.keysTag = Tag::Piano;
    g.keysOutput = 6;

    g.pads = {
        role (Tag::Kick,    0.0f,  0, true,  true,  65.0f,  "comp",  "eq",    0.0f,  0.0f),
        role (Tag::Bass,    -1.0f, 2, true,  false, 130.0f, "comp",  "eq",    0.0f,  0.0f),
        role (Tag::Snare,   -0.5f, 0, false, true,  95.0f,  "comp",  "eq",    0.16f, 0.04f),
        role (Tag::Clap,    -1.0f, 0, false, true,  90.0f,  "eq",    "trans", 0.18f, 0.06f),
        role (Tag::Hat,     -3.5f, 1, false, true,  45.0f,  "eq",    "",      0.06f, 0.0f),
        role (Tag::OpenHat, -4.0f, 1, false, true,  90.0f,  "eq",    "",      0.10f, 0.0f),
        role (Tag::Perc,    -3.0f, 0, false, true,  80.0f,  "eq",    "",      0.14f, 0.08f),
        role (Tag::Cymbal,  -5.0f, 0, false, true,  220.0f, "eq",    "",      0.22f, 0.0f),
        role (Tag::Piano,   -2.0f, 0, false, false, 320.0f, "eq",    "comp",  0.24f, 0.12f),
        role (Tag::Keys,    -2.5f, 0, false, false, 300.0f, "eq",    "imager", 0.24f, 0.14f),
        role (Tag::Guitar,  -2.5f, 0, false, false, 260.0f, "eq",    "",      0.22f, 0.12f),
        role (Tag::Pluck,   -2.5f, 0, false, false, 200.0f, "eq",    "",      0.22f, 0.16f),
        role (Tag::Vox,     -2.0f, 0, false, false, 260.0f, "comp",  "eq",    0.26f, 0.18f),
        role (Tag::Vox,     -2.5f, 0, false, false, 260.0f, "doubler", "eq",  0.28f, 0.20f),
        role (Tag::Fx,      -4.5f, 0, false, true,  180.0f, "eq",    "",      0.26f, 0.20f),
        role (Tag::Synth,   -2.5f, 0, false, false, 260.0f, "eq",    "imager", 0.24f, 0.14f),
    };

    // Pattern 1: Modern pop radio bounce (16 steps)
    {
        GenrePattern p;
        p.name = "POP S\xc3\x81NG";
        p.steps = 16;
        addHits (p.hits, 0, { 0, 3, 8, 10 }, 118);
        addHits (p.hits, 2, { 4, 12 }, 114);
        addHits (p.hits, 3, { 4, 12 }, 96);
        addHits (p.hits, 4, { 0, 2, 4, 6, 8, 10, 12, 14 }, 86);
        addHits (p.hits, 5, { 14 }, 84);
        p.keyNotes = { { 0, 4, 0, 4, 96 }, { 4, 4, 7, 4, 92 }, { 8, 4, 9, 4, 94 }, { 12, 4, 5, 4, 92 } };
        g.patterns.push_back (std::move (p));
    }
    // Pattern 2: Dance-pop chorus lift (16 steps)
    {
        GenrePattern p;
        p.name = "CHORUS POP";
        p.steps = 16;
        addHits (p.hits, 0, { 0, 4, 8, 12 }, 120);
        addHits (p.hits, 2, { 4, 12 }, 116);
        addHits (p.hits, 3, { 4, 12 }, 106);
        addHits (p.hits, 4, { 0, 2, 4, 6, 8, 10, 12, 14 }, 90);
        addHits (p.hits, 5, { 2, 6, 10, 14 }, 84);
        addHits (p.hits, 7, { 0 }, 94);
        p.keyNotes = { { 0, 3, 0, 4, 100 }, { 4, 3, 4, 4, 96 }, { 8, 4, 7, 4, 98 }, { 12, 4, 9, 4, 96 } };
        g.patterns.push_back (std::move (p));
    }
    return g;
}

GenrePreset makeVinahouse()
{
    GenrePreset g = makePop();
    g.id = GenreId::Vinahouse;
    g.slug = "vinahouse";
    g.name = "VINAHOUSE / EDM";
    g.bpm = 138;
    g.swing = 0.0f;
    g.defaultTonic = 9; // Am
    g.isMinor = true;
    g.scale = Scale::Minor;
    g.pads[0].fxHints = { "eq", "comp" };
    g.pads[1].fxHints = { "sat", "eq" };
    g.patterns.clear();
    {
        GenrePattern p;
        p.name = "DROP 4/4 CLUB";
        p.steps = 16;
        addHits (p.hits, 0, { 0, 4, 8, 12 }, 125);
        addHits (p.hits, 1, { 2, 6, 10, 14 }, 118); // offbeat club bass
        addHits (p.hits, 3, { 4, 12 }, 118);
        addHits (p.hits, 5, { 2, 6, 10, 14 }, 104); // offbeat open hat
        addHits (p.hits, 4, { 0, 2, 4, 6, 8, 10, 12, 14 }, 86);
        p.keyNotes = { { 2, 2, 0, 4, 108 }, { 6, 2, 3, 4, 104 }, { 10, 2, 7, 4, 106 }, { 14, 2, 5, 4, 102 } };
        g.patterns.push_back (std::move (p));
    }
    {
        GenrePattern p;
        p.name = "BUILD-UP 1/8";
        p.steps = 16;
        addHits (p.hits, 0, { 0, 4, 8, 12 }, 120);
        addHits (p.hits, 2, { 0, 2, 4, 6, 8, 10, 12, 13, 14, 15 }, 110);
        addHits (p.hits, 5, { 2, 6, 10, 14 }, 96);
        g.patterns.push_back (std::move (p));
    }
    return g;
}

GenrePreset makeDrill()
{
    GenrePreset g = makeTrap();
    g.id = GenreId::Drill;
    g.slug = "drill";
    g.name = "UK / NY DRILL";
    g.bpm = 142;
    g.swing = 0.0f;
    g.defaultTonic = 0; // Cm
    g.isMinor = true;
    g.scale = Scale::Minor;
    g.pads[1].mono = true;
    g.pads[1].fxHints = { "sat", "eq" };
    g.patterns.clear();
    {
        GenrePattern p;
        p.name = "DRILL CHUẨN";
        p.steps = 16;
        addHits (p.hits, 0, { 0, 6, 13 }, 122);
        addHits (p.hits, 1, { 0, 6, 10, 14 }, 118);
        addHits (p.hits, 2, { 4, 11 }, 120); // iconic Drill snare on beat 3.5 (step 11)
        addHits (p.hits, 4, { 0, 3, 6, 8, 11, 14, 15 }, 98);
        p.keyNotes = { { 0, 4, 0, 3, 104 }, { 6, 4, 3, 3, 100 }, { 10, 4, 7, 3, 104 }, { 14, 2, 5, 3, 98 } };
        g.patterns.push_back (std::move (p));
    }
    {
        GenrePattern p;
        p.name = "DRILL CHẠY 808";
        p.steps = 16;
        addHits (p.hits, 0, { 0, 7, 12 }, 120);
        addHits (p.hits, 1, { 0, 3, 7, 10, 13, 15 }, 116);
        addHits (p.hits, 2, { 4, 11 }, 118);
        addHits (p.hits, 4, { 0, 3, 6, 9, 11, 14 }, 94);
        g.patterns.push_back (std::move (p));
    }
    return g;
}

GenrePreset makeRnBAfrobeat()
{
    GenrePreset g = makePop();
    g.id = GenreId::RnBAfrobeat;
    g.slug = "rnb_afro";
    g.name = "R&B / AFROBEAT";
    g.bpm = 102;
    g.swing = 0.28f;
    g.defaultTonic = 5; // Fm
    g.isMinor = true;
    g.scale = Scale::PentaMinor;
    g.patterns.clear();
    {
        GenrePattern p;
        p.name = "AFRO TRESILLO";
        p.steps = 16;
        addHits (p.hits, 0, { 0, 6, 10 }, 114);
        addHits (p.hits, 2, { 3, 6, 11, 14 }, 98);
        addHits (p.hits, 4, { 0, 2, 4, 6, 8, 10, 12, 14 }, 78);
        addHits (p.hits, 6, { 0, 3, 6, 10, 12 }, 92);
        p.keyNotes = { { 0, 6, 0, 4, 92 }, { 6, 4, 3, 4, 88 }, { 10, 6, 7, 4, 94 } };
        g.patterns.push_back (std::move (p));
    }
    {
        GenrePattern p;
        p.name = "R&B CHILL 1/8";
        p.steps = 16;
        addHits (p.hits, 0, { 0, 7, 10 }, 108);
        addHits (p.hits, 2, { 4, 12 }, 104);
        addHits (p.hits, 4, { 0, 2, 4, 6, 8, 10, 12, 14 }, 74);
        p.keyNotes = { { 0, 8, 0, 4, 88 }, { 8, 8, 5, 4, 86 } };
        g.patterns.push_back (std::move (p));
    }
    return g;
}

GenrePreset makeBalladAcoustic()
{
    GenrePreset g = makePop();
    g.id = GenreId::BalladAcoustic;
    g.slug = "ballad";
    g.name = "BALLAD / ACOUSTIC";
    g.bpm = 76;
    g.swing = 0.10f;
    g.defaultTonic = 0; // C major
    g.isMinor = false;
    g.scale = Scale::Major;
    g.patterns.clear();
    {
        GenrePattern p;
        p.name = "BALLAD V-POP";
        p.steps = 16;
        addHits (p.hits, 0, { 0, 7, 10 }, 102);
        addHits (p.hits, 2, { 4, 12 }, 98);
        addHits (p.hits, 4, { 0, 2, 4, 6, 8, 10, 12, 14 }, 72);
        p.keyNotes = { { 0, 4, 0, 4, 86 }, { 4, 4, 4, 4, 82 }, { 8, 4, 7, 4, 88 }, { 12, 4, 9, 4, 84 } };
        g.patterns.push_back (std::move (p));
    }
    {
        GenrePattern p;
        p.name = "BALLAD Điệp Khúc";
        p.steps = 16;
        addHits (p.hits, 0, { 0, 6, 8, 14 }, 112);
        addHits (p.hits, 2, { 4, 12 }, 108);
        addHits (p.hits, 4, { 0, 2, 4, 6, 8, 10, 12, 14 }, 82);
        addHits (p.hits, 5, { 14 }, 88);
        p.keyNotes = { { 0, 4, 0, 4, 92 }, { 4, 4, 7, 4, 88 }, { 8, 4, 9, 4, 90 }, { 12, 4, 5, 4, 88 } };
        g.patterns.push_back (std::move (p));
    }
    return g;
}

GenrePreset makePhonk()
{
    GenrePreset g = makeTrap();
    g.id = GenreId::Phonk;
    g.slug = "phonk";
    g.name = "PHONK";
    g.bpm = 130;
    g.swing = 0.0f;
    g.defaultTonic = 7; // Gm
    g.isMinor = true;
    g.scale = Scale::Minor;
    g.pads[1].fxHints = { "sat", "eq" };
    g.patterns.clear();
    {
        GenrePattern p;
        p.name = "DRIFT PHONK";
        p.steps = 16;
        addHits (p.hits, 0, { 0, 4, 8, 12 }, 125);
        addHits (p.hits, 1, { 0, 6, 8, 14 }, 122);
        addHits (p.hits, 2, { 4, 12 }, 120);
        addHits (p.hits, 4, { 0, 2, 4, 6, 8, 10, 12, 14 }, 96);
        addHits (p.hits, 6, { 0, 3, 6, 8, 11, 14 }, 114); // cowbell rhythm
        p.keyNotes = { { 0, 2, 0, 5, 112 }, { 3, 2, 3, 5, 108 }, { 6, 2, 7, 5, 112 }, { 11, 2, 5, 5, 106 } };
        g.patterns.push_back (std::move (p));
    }
    {
        GenrePattern p;
        p.name = "HOUSE PHONK";
        p.steps = 16;
        addHits (p.hits, 0, { 0, 4, 8, 12 }, 124);
        addHits (p.hits, 1, { 2, 6, 10, 14 }, 120);
        addHits (p.hits, 3, { 4, 12 }, 118);
        addHits (p.hits, 6, { 0, 2, 6, 8, 10, 14 }, 112);
        g.patterns.push_back (std::move (p));
    }
    return g;
}

GenrePreset makeBolero()
{
    GenrePreset g = makeBalladAcoustic();
    g.id = GenreId::Bolero;
    g.slug = "bolero";
    g.name = "BOLERO / TRỮ TÌNH";
    g.bpm = 72;
    g.swing = 0.08f;
    g.defaultTonic = 9; // Am
    g.isMinor = true;
    g.scale = Scale::Minor;
    g.patterns.clear();
    {
        GenrePattern p;
        p.name = "NHỊP BOLERO";
        p.steps = 16;
        addHits (p.hits, 0, { 0, 6, 8, 12 }, 104);
        addHits (p.hits, 2, { 2, 4, 10, 14 }, 88);
        addHits (p.hits, 6, { 0, 2, 3, 4, 8, 10, 12, 14 }, 84);
        p.keyNotes = { { 0, 4, 0, 4, 86 }, { 4, 4, 3, 4, 84 }, { 8, 4, 7, 4, 88 }, { 12, 4, 5, 4, 82 } };
        g.patterns.push_back (std::move (p));
    }
    {
        GenrePattern p;
        p.name = "RUMBA CHẬM";
        p.steps = 16;
        addHits (p.hits, 0, { 0, 6, 12 }, 100);
        addHits (p.hits, 2, { 4, 10, 14 }, 86);
        addHits (p.hits, 4, { 0, 2, 4, 6, 8, 10, 12, 14 }, 68);
        p.keyNotes = { { 0, 6, 0, 4, 84 }, { 6, 6, 3, 4, 82 }, { 12, 4, 7, 4, 86 } };
        g.patterns.push_back (std::move (p));
    }
    return g;
}
} // namespace

const std::vector<GenrePreset>& genrePresets()
{
    static const std::vector<GenrePreset> list {
        makeTrap(),
        makeRage(),
        makeCinematic(),
        makeBoomBap(),
        makeLoFi(),
        makeHouse(),
        makeUkGarage(),
        makeRockIndie(),
        makeDanGian(),
        makePop(),
        makeVinahouse(),
        makeDrill(),
        makeRnBAfrobeat(),
        makeBalladAcoustic(),
        makePhonk(),
        makeBolero(),
    };
    return list;
}

const GenrePreset& genrePreset (GenreId id)
{
    const auto& all = genrePresets();
    const int idx = std::clamp ((int) id, 0, (int) all.size() - 1);
    return all[(size_t) idx];
}

const GenrePreset* findGenreBySlug (std::string_view slug) noexcept
{
    for (const auto& g : genrePresets())
        if (slug == g.slug)
            return &g;
    return nullptr;
}

PadSettings padSettingsForGenre (const GenrePreset& g, int padIndex, bool splitOutputs) noexcept
{
    PadSettings p;
    if (padIndex < 0 || padIndex >= padsPerBank)
        return p;
    const auto& r = g.pads[(size_t) padIndex];
    p.gainDb = std::clamp (r.gainDb, -60.0f, 12.0f);
    p.choke = std::clamp (r.choke, 0, numChokeGroups);
    p.mono = r.mono;
    p.oneShot = r.oneShot;
    p.releaseMs = std::clamp (r.releaseMs, 5.0f, 5000.0f);
    p.output = splitOutputs ? std::clamp (r.output, 0, numOutputs - 1) : 0;
    return p;
}
} // namespace ttmix::sampler
