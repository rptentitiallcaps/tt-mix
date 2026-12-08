# name=Bep Anh Trung Auto-Color (Mixer)
# url=https://github.com/rptentitiallcaps/tt-mix
#
# FL Studio Mixer Helper Script:
# Automatically scans all Mixer tracks and applies the canonical Bep Anh Trung
# instrument colour palette (VOCAL, DRUMS, BASS, MUSIC, FX).
# Note: FL Studio's Python API does not expose arbitrary audio-wire bus routing,
# so pair this script with Bep Anh Trung's built-in Virtual Auto-Bus (OVERVIEW tab).

import mixer

# FL Studio uses 0xRRGGBB (or signed int color via 0xFFRRGGBB)
GROUPS = [
    ("VOCAL", 0xF59E28, ["vocal", "vox", "giong", "rap", "hook", "chorus", "adlib", "backing", "choir", "hat"]),
    ("DRUMS", 0xF97316, ["kick", "snare", "clap", "hihat", "hat", "cymbal", "crash", "ride", "perc", "tom", "drum", "trong"]),
    ("BASS",  0xA855F7, ["808", "bass", "sub", "reese"]),
    ("MUSIC", 0x14B8A6, ["piano", "key", "rhodes", "chord", "guitar", "gtr", "synth", "lead", "pad", "string", "violin",
                         "brass", "trumpet", "sax", "sao", "flute", "dizi", "nhi", "erhu", "tranh", "bau", "nguyet",
                         "dan", "folk", "arp", "pluck", "melody", "beat", "inst", "music", "nhac"]),
    ("FX",    0x38BDF8, ["fx", "sfx", "riser", "sweep", "impact", "noise", "foley", "reverb", "delay", "sample"]),
]

def _fold(s):
    s = (s or "").lower()
    repl = (
        ("àáâãạảăấầẩẫậắằẳẵặ", "a"),
        ("èéêẹẻẽếềểễệ", "e"),
        ("ìíĩỉị", "i"),
        ("òóôõọỏơốồổỗộớờởỡợ", "o"),
        ("ùúũủụưứừửữự", "u"),
        ("ỳýỷỹỵ", "y"),
        ("đ", "d"),
    )
    for chars, dst in repl:
        for c in chars:
            s = s.replace(c, dst)
    return s

def auto_color_mixer():
    colored = 0
    total = mixer.trackCount()
    for i in range(1, total):
        name = _fold(mixer.getTrackName(i))
        if not name or name.startswith("insert "):
            continue
        for _, col, words in GROUPS:
            if any(w in name for w in words):
                mixer.setTrackColor(i, col)
                colored += 1
                break
    print(f"[Bep Anh Trung] Da tu dong to mau {colored} Mixer track.")

def OnInit():
    auto_color_mixer()

def OnRefresh(flags):
    # Re-apply when mixer track names change
    if flags & 4:
        auto_color_mixer()
