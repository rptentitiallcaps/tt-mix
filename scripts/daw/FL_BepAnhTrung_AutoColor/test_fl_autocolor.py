# Unit tests for FL Studio Bep Anh Trung Auto-Color & BAT2 8-track helper script.
# Runs outside FL Studio using mock `mixer` and `channels` objects matching Image-Line's API.

import unittest

import device_BepAnhTrung_AutoColor as mod


class MockMixer:
    def __init__(self, count=32):
        self.names = ["Master"] + [f"Insert {i}" for i in range(1, count)]
        self.colors = [0] * count
        self.routes = {}  # (src, dst) -> val

    def trackCount(self):
        return len(self.names)

    def getTrackName(self, i):
        return self.names[i]

    def setTrackName(self, i, name):
        self.names[i] = name

    def setTrackColor(self, i, col):
        self.colors[i] = col

    def setRouteTo(self, src, dst, val):
        self.routes[(src, dst)] = val


class MockChannels:
    def __init__(self, items):
        # items: list of (name, target_fx_track)
        self.names = [n for n, _ in items]
        self.targets = [t for _, t in items]
        self.colors = [0] * len(items)

    def channelCount(self):
        return len(self.names)

    def getChannelName(self, i):
        return self.names[i]

    def getTargetFxTrack(self, i):
        return self.targets[i]

    def setChannelColor(self, i, col):
        self.colors[i] = col


class TestFlAutoColor(unittest.TestCase):
    def test_hat_is_drums_not_vocal(self):
        for name in ("HAT", "HiHat", "Open Hat", "Closed Hat", "HH 1", "Hi-Hat Roll"):
            grp, col = mod.classify_name(name)
            self.assertEqual(grp, "DRUMS", f"{name} must be DRUMS, got {grp}")
            self.assertEqual(col, mod.COL_DRUMS)

    def test_vietnamese_singing_is_vocal(self):
        for name in ("Giọng hát chính", "Hat be", "Vocal Lead", "VOX", "Hook"):
            grp, col = mod.classify_name(name)
            self.assertEqual(grp, "VOCAL", f"{name} must be VOCAL, got {grp}")
            self.assertEqual(col, mod.COL_VOCAL)

    def test_word_boundaries_no_false_positives(self):
        # "Trap" must not match "rap" -> VOCAL
        grp, _ = mod.classify_name("Trap Beat")
        self.assertEqual(grp, "MUSIC")
        # Default insert names ignored
        self.assertEqual(mod.classify_name("Insert 12"), (None, None))
        self.assertEqual(mod.classify_name(""), (None, None))

    def test_bat2_8track_and_bus_drums_setup(self):
        mx = MockMixer(24)
        ch = MockChannels([("Bep Anh Trung 2", 1), ("Sub 808", 12), ("Dan Tranh", 13)])

        bat2_tracks, mix_colored, ch_colored = mod.run_all(mx, ch)
        self.assertEqual(bat2_tracks, 8)
        self.assertEqual(ch.colors[0], mod.COL_BAT2_MAIN)
        self.assertEqual(ch.colors[1], mod.COL_BASS)
        self.assertEqual(ch.colors[2], mod.COL_MUSIC)
        self.assertEqual(ch_colored, 3)

        expected = ["BAT2 MAIN", "KICK", "808", "SNARE", "HAT", "PERC", "KEYS", "VOX"]
        for i, name in enumerate(expected):
            self.assertEqual(mx.names[1 + i], name)
        self.assertEqual(mx.colors[5], mod.COL_DRUMS)  # HAT must be DRUMS
        self.assertEqual(mx.colors[7], mod.COL_MUSIC)  # KEYS
        self.assertEqual(mx.colors[8], mod.COL_VOCAL)  # VOX

        # BUS DRUMS created on Insert 9 and drum tracks routed into it
        self.assertEqual(mx.names[9], "BUS DRUMS")
        self.assertEqual(mx.colors[9], mod.COL_BUS_DRUMS)
        for drum_track in (2, 4, 5, 6):  # Kick, Snare, Hat, Perc
            self.assertEqual(mx.routes.get((drum_track, 9)), 1)
            self.assertEqual(mx.routes.get((drum_track, 0)), 0)
        self.assertEqual(mx.routes.get((9, 0)), 1)
        self.assertGreaterEqual(mix_colored, 7)

    def test_preserves_existing_custom_track_names(self):
        mx = MockMixer(24)
        mx.names[2] = "My Custom Kick"
        mx.names[9] = "Vocal Reverb"  # Occupied slot -> must not overwrite with BUS DRUMS
        ch = MockChannels([("Bep Anh Trung 2", 1)])

        mod.setup_bat2_tracks(mx, ch)
        self.assertEqual(mx.names[2], "My Custom Kick")
        self.assertEqual(mx.names[9], "Vocal Reverb")
        self.assertEqual(mx.routes, {})

    def test_fl20_without_setRouteTo_does_not_crash(self):
        class OldFlMixer(MockMixer):
            setRouteTo = None

        mx = OldFlMixer(24)
        delattr(OldFlMixer, "setRouteTo")
        ch = MockChannels([("Bep Anh Trung 2", 1)])
        bat2_tracks = mod.setup_bat2_tracks(mx, ch)
        self.assertEqual(bat2_tracks, 8)
        self.assertEqual(mx.names[9], "BUS DRUMS")


if __name__ == "__main__":
    unittest.main()
