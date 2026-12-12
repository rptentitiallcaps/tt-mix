# name=Bep Anh Trung Auto-Color (Mixer + BAT2 8-Track)
# url=https://github.com/rptentitiallcaps/tt-mix
#
# FL Studio MIDI Controller Helper Script (compatible FL Studio 20.7+ through 2026.2+):
# 1. Finds any "Bep Anh Trung 2" channel in the Channel Rack, colours it, and names/colours
#    its 8 consecutive Mixer tracks (BAT2 MAIN, KICK, 808, SNARE, HAT, PERC, KEYS, VOX)
#    plus an optional BUS DRUMS track right after Out 8 (when unused).
# 2. Scans all named Mixer tracks and Channel Rack channels and applies the canonical
#    Bep Anh Trung colour palette (VOCAL, DRUMS, BASS, MUSIC, FX), with token-aware
#    matching so hi-hat tracks ("HAT", "HIHAT", "OPEN HAT") are ALWAYS coloured DRUMS
#    and never misclassified as Vietnamese "hat" (singing/VOCAL).
#
# Official Image-Line FL Studio Python API only: mixer, channels.

import re

try:
    import mixer
except ImportError:
    mixer = None

try:
    import channels
except ImportError:
    channels = None

# Canonical Bep Anh Trung palette (0xRRGGBB)
COL_VOCAL = 0xF59E28
COL_DRUMS = 0xF97316
COL_BUS_DRUMS = 0xEA580C
COL_BASS = 0xA855F7
COL_MUSIC = 0x14B8A6
COL_FX = 0x38BDF8
COL_BAT2_MAIN = 0x22C55E

# Canonical 8-track template for Bep Anh Trung 2 (Out 1..8 = offset 0..7 from channel target track)
BAT2_TEMPLATE = [
    ("BAT2 MAIN", COL_BAT2_MAIN),
    ("KICK",      COL_DRUMS),
    ("808",       COL_BASS),
    ("SNARE",     COL_DRUMS),
    ("HAT",       COL_DRUMS),
    ("PERC",      COL_DRUMS),
    ("KEYS",      COL_MUSIC),
    ("VOX",       COL_VOCAL),
]

# Offsets inside BAT2_TEMPLATE that belong to BUS DRUMS (Kick, Snare, Hat, Perc)
BAT2_DRUM_OFFSETS = (1, 3, 4, 5)
BUS_DRUMS_NAME = "BUS DRUMS"

# Token-based matching rules (checked in order; multi-word phrases checked as substrings on folded text,
# single words checked on word boundaries so "hat" != "giong hat", "rap" != "trap", "pad" != "gamepad").
GROUPS = [
    ("DRUMS", COL_DRUMS,
     ["open hat", "closed hat", "hi hat", "hi-hat", "drum bus", "bus drums", "rim shot"],
     ["kick", "snare", "clap", "hihat", "hat", "hh", "oh", "ch", "cymbal", "crash", "ride",
      "perc", "tom", "drum", "drums", "trong", "rim", "shaker", "tamb"]),
    ("BASS", COL_BASS,
     ["sub bass", "808 bass"],
     ["808", "bass", "sub", "reese"]),
    ("VOCAL", COL_VOCAL,
     ["giong hat", "ca hat", "hat chinh", "hat be", "lead vox", "backing vox"],
     ["vocal", "vocals", "vox", "giong", "rap", "hook", "chorus", "adlib", "backing", "choir", "verse"]),
    ("MUSIC", COL_MUSIC,
     ["dan tranh", "dan bau", "dan nhi", "dan nguyet", "sao truc", "nhac cu"],
     ["piano", "key", "keys", "rhodes", "chord", "chords", "guitar", "gtr", "synth", "lead",
      "pad", "string", "strings", "violin", "brass", "trumpet", "sax", "sao", "flute", "dizi",
      "nhi", "erhu", "tranh", "bau", "nguyet", "dan", "folk", "arp", "pluck", "melody", "beat",
      "inst", "music", "nhac", "bell", "bells", "organ"]),
    ("FX", COL_FX,
     ["sound fx", "white noise"],
     ["fx", "sfx", "riser", "sweep", "impact", "noise", "foley", "reverb", "delay", "sample", "atmos"]),
]

_WORD_RE = re.compile(r"[a-z0-9]+")


def fold_vietnamese(s):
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


def is_default_insert_name(name):
    f = fold_vietnamese(name).strip()
    if not f:
        return True
    if f.startswith("insert "):
        rest = f[7:].strip()
        return rest.isdigit()
    return False


def classify_name(name):
    """Returns (group_name, color_hex) or (None, None) if no group matches."""
    folded = fold_vietnamese(name).strip()
    if not folded or is_default_insert_name(folded):
        return None, None
    if folded == "bat2 main":
        return "BAT2 MAIN", COL_BAT2_MAIN
    if folded in ("bus drums", "drum bus"):
        return "BUS DRUMS", COL_BUS_DRUMS
    tokens = set(_WORD_RE.findall(folded))

    # Explicit Vietnamese vocal phrases take precedence over bare "hat" in DRUMS
    for phrase in ("giong hat", "ca hat", "hat chinh", "hat be"):
        if phrase in folded:
            return "VOCAL", COL_VOCAL

    for group, col, phrases, words in GROUPS:
        if any(p in folded for p in phrases):
            return group, col
        if any(w in tokens for w in words):
            return group, col
    return None, None


def is_bat2_channel_name(name):
    folded = fold_vietnamese(name).strip()
    return "bep anh trung 2" in folded or folded == "bat2" or folded.startswith("bat2 ")


def setup_bat2_tracks(mx=None, ch=None):
    """Finds Bep Anh Trung 2 channel(s), colours the channel, and configures its 8 Mixer tracks
    (BAT2 MAIN..VOX) plus BUS DRUMS on track base+8 when unused."""
    mx = mixer if mx is None else mx
    ch = channels if ch is None else ch
    if mx is None or ch is None:
        return 0

    configured = 0
    total_tracks = mx.trackCount()
    total_channels = ch.channelCount()

    for idx in range(total_channels):
        cname = ch.getChannelName(idx)
        if not is_bat2_channel_name(cname):
            continue

        if hasattr(ch, "setChannelColor"):
            ch.setChannelColor(idx, COL_BAT2_MAIN)

        base = ch.getTargetFxTrack(idx) if hasattr(ch, "getTargetFxTrack") else 0
        if base < 1 or base + len(BAT2_TEMPLATE) - 1 >= total_tracks:
            continue

        for offset, (label, col) in enumerate(BAT2_TEMPLATE):
            t = base + offset
            cur = mx.getTrackName(t)
            if is_default_insert_name(cur) or fold_vietnamese(cur).strip() == fold_vietnamese(label):
                mx.setTrackName(t, label)
            mx.setTrackColor(t, col)
            configured += 1

        # Optional BUS DRUMS right after Out 8 (base + 8), only if free or already named BUS DRUMS
        bus_idx = base + len(BAT2_TEMPLATE)
        if bus_idx < total_tracks:
            bus_cur = mx.getTrackName(bus_idx)
            bus_was_empty = is_default_insert_name(bus_cur)
            if bus_was_empty or fold_vietnamese(bus_cur).strip() == fold_vietnamese(BUS_DRUMS_NAME):
                mx.setTrackName(bus_idx, BUS_DRUMS_NAME)
                mx.setTrackColor(bus_idx, COL_BUS_DRUMS)
                if bus_was_empty and hasattr(mx, "setRouteTo"):
                    for d_off in BAT2_DRUM_OFFSETS:
                        mx.setRouteTo(base + d_off, bus_idx, 1)
                        mx.setRouteTo(base + d_off, 0, 0)
                    mx.setRouteTo(bus_idx, 0, 1)

    return configured


def auto_color_channels(ch=None):
    ch = channels if ch is None else ch
    if ch is None or not hasattr(ch, "setChannelColor"):
        return 0
    colored = 0
    for idx in range(ch.channelCount()):
        cname = ch.getChannelName(idx)
        if is_bat2_channel_name(cname):
            ch.setChannelColor(idx, COL_BAT2_MAIN)
            colored += 1
            continue
        _, col = classify_name(cname)
        if col is not None:
            ch.setChannelColor(idx, col)
            colored += 1
    return colored


def auto_color_mixer(mx=None):
    mx = mixer if mx is None else mx
    if mx is None:
        return 0
    colored = 0
    total = mx.trackCount()
    for i in range(1, total):
        name = mx.getTrackName(i)
        _, col = classify_name(name)
        if col is not None:
            mx.setTrackColor(i, col)
            colored += 1
    return colored


def run_all(mx=None, ch=None):
    bat2_tracks = setup_bat2_tracks(mx, ch)
    mix_colored = auto_color_mixer(mx)
    ch_colored = auto_color_channels(ch)
    print(
        "[Bep Anh Trung] BAT2 8-track: {} | Mixer: {} | Channel Rack: {}".format(
            bat2_tracks, mix_colored, ch_colored
        )
    )
    return bat2_tracks, mix_colored, ch_colored


def OnInit():
    run_all()


def OnRefresh(flags):
    # Re-apply when mixer track names or channel rack change (HW_Dirty_Mixer_Controls=4, HW_Dirty_ChannelRack=256)
    if flags & (4 | 256):
        run_all()
