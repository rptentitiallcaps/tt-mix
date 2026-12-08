// Bep Anh Trung - Auto-Color for Ableton Live (Max for Live LiveAPI JS)
// Usage:
//   1) Create a Max Audio Effect in Ableton Live.
//   2) Add a [button] connected to [js BepAnhTrung_AutoColor.js].
//   3) Click the button to auto-color every track in the Live Set by name.

autowatch = 1;
inlets = 1;
outlets = 1;

var GROUPS = [
  { key: "VOCAL", color: 0xF59E28, words: ["vocal", "vox", "giong", "rap", "hook", "chorus", "adlib", "backing", "choir", "hat"] },
  { key: "DRUMS", color: 0xF97316, words: ["kick", "snare", "clap", "hihat", "hat", "cymbal", "crash", "ride", "perc", "tom", "drum", "trong"] },
  { key: "BASS",  color: 0xA855F7, words: ["808", "bass", "sub", "reese"] },
  { key: "MUSIC", color: 0x14B8A6, words: ["piano", "key", "rhodes", "chord", "guitar", "gtr", "synth", "lead", "pad", "string", "violin",
                                           "brass", "trumpet", "sax", "sao", "flute", "dizi", "nhi", "erhu", "tranh", "bau", "nguyet",
                                           "dan", "folk", "arp", "pluck", "melody", "beat", "inst", "music", "nhac"] },
  { key: "FX",    color: 0x38BDF8, words: ["fx", "sfx", "riser", "sweep", "impact", "noise", "foley", "reverb", "delay", "sample"] }
];

function classify(raw) {
  var s = String(raw || "").toLowerCase();
  for (var i = 0; i < GROUPS.length; i++) {
    var w = GROUPS[i].words;
    for (var j = 0; j < w.length; j++) {
      if (s.indexOf(w[j]) !== -1) return GROUPS[i];
    }
  }
  return null;
}

function bang() {
  var song = new LiveAPI(null, "live_set");
  var count = song.getcount("tracks");
  var colored = 0;
  for (var i = 0; i < count; i++) {
    var tr = new LiveAPI(null, "live_set tracks " + i);
    var name = tr.get("name");
    var g = classify(name);
    if (g !== null) {
      tr.set("color", g.color);
      colored++;
    }
  }
  post("[Bep Anh Trung] Da to mau " + colored + " track trong Ableton Live.\n");
  outlet(0, colored);
}
