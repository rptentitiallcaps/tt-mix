-- =============================================================================
-- Bep Anh Trung - Auto-Bus & Auto-Color for REAPER (ReaScript Lua)
-- 1-click:
--   1) Classifies every top-level track (Vietnamese + English keywords)
--   2) Colors every track with the canonical Bep Anh Trung palette
--   3) Creates real Folder Bus tracks: [BUS] VOCAL, DRUMS, BASS, MUSIC, FX
--   4) Moves matching tracks into their Bus folder & inserts "Bep Anh Trung" on each Bus
--   5) Fully undoable in a single Ctrl+Z / Cmd+Z step!
-- =============================================================================

local GROUPS = {
  { key = "VOCAL", label = "[BUS] VOCAL", r = 245, g = 158, b = 40,
    words = { "vocal", "vox", "giong", "rap", "hook", "chorus", "adlib", "backing", "choir", "ca si", "hat" } },
  { key = "DRUMS", label = "[BUS] DRUMS", r = 249, g = 115, b = 22,
    words = { "kick", "snare", "clap", "hihat", "hat", "cymbal", "crash", "ride", "perc", "tom", "shaker", "drum", "trong", "rim" } },
  { key = "BASS",  label = "[BUS] BASS",  r = 168, g = 85,  b = 247,
    words = { "808", "bass", "sub", "reese" } },
  { key = "MUSIC", label = "[BUS] MUSIC", r = 20,  g = 184, b = 166,
    words = { "piano", "key", "rhodes", "organ", "chord", "guitar", "gtr", "synth", "lead", "pad", "string", "violin", "cello",
              "brass", "trumpet", "sax", "sao", "flute", "dizi", "xiao", "nhi", "erhu", "tranh", "bau", "nguyet", "dan", "folk",
              "arp", "pluck", "bell", "melody", "beat", "inst", "music", "nhac" } },
  { key = "FX",    label = "[BUS] FX",    r = 56,  g = 189, b = 248,
    words = { "fx", "sfx", "riser", "sweep", "impact", "noise", "foley", "reverb", "delay", "sample" } },
}

local function normalize(s)
  s = (s or ""):lower()
  local map = {
    ["à"]="a",["á"]="a",["â"]="a",["ã"]="a",["ạ"]="a",["ả"]="a",["ă"]="a",["ấ"]="a",["ầ"]="a",["ẩ"]="a",["ẫ"]="a",["ậ"]="a",["ắ"]="a",["ằ"]="a",["ẳ"]="a",["ẵ"]="a",["ặ"]="a",
    ["è"]="e",["é"]="e",["ê"]="e",["ẹ"]="e",["ẻ"]="e",["ẽ"]="e",["ế"]="e",["ề"]="e",["ể"]="e",["ễ"]="e",["ệ"]="e",
    ["ì"]="i",["í"]="i",["ĩ"]="i",["ỉ"]="i",["ị"]="i",
    ["ò"]="o",["ó"]="o",["ô"]="o",["õ"]="o",["ọ"]="o",["ỏ"]="o",["ơ"]="o",["ố"]="o",["ồ"]="o",["ổ"]="o",["ỗ"]="o",["ộ"]="o",["ớ"]="o",["ờ"]="o",["ở"]="o",["ỡ"]="o",["ợ"]="o",
    ["ù"]="u",["ú"]="u",["ũ"]="u",["ủ"]="u",["ụ"]="u",["ư"]="u",["ứ"]="u",["ừ"]="u",["ử"]="u",["ữ"]="u",["ự"]="u",
    ["ỳ"]="y",["ý"]="y",["ỷ"]="y",["ỹ"]="y",["ỵ"]="y",["đ"]="d",
  }
  for k, v in pairs(map) do
    s = s:gsub(k, v)
  end
  return s
end

local function classify(name)
  local n = normalize(name)
  if n == "" or n:find("%[bus%]") or n:find("master") then
    return nil
  end
  for idx, g in ipairs(GROUPS) do
    for _, w in ipairs(g.words) do
      if n:find(w, 1, true) then
        return idx
      end
    end
  end
  return nil
end

local function nativeColor(g)
  return reaper.ColorToNative(g.r, g.g, g.b) | 0x1000000
end

local function main()
  local total = reaper.CountTracks(0)
  if total == 0 then
    reaper.MB("Khong co track nao trong project.", "Bep Anh Trung Auto-Bus", 0)
    return
  end

  reaper.Undo_BeginBlock()
  reaper.PreventUIRefresh(1)

  -- Collect ungrouped tracks by category (skip existing folder children to avoid breaking nested folders)
  local buckets = { {}, {}, {}, {}, {} }
  local coloredCount = 0
  for i = 0, total - 1 do
    local tr = reaper.GetTrack(0, i)
    local depth = reaper.GetTrackDepth(tr)
    local _, name = reaper.GetTrackName(tr)
    local gIdx = classify(name)
    if gIdx ~= nil then
      reaper.SetTrackColor(tr, nativeColor(GROUPS[gIdx]))
      coloredCount = coloredCount + 1
      if depth == 0 and reaper.GetMediaTrackInfo_Value(tr, "I_FOLDERDEPTH") == 0 then
        table.insert(buckets[gIdx], tr)
      end
    end
  end

  local createdBuses = 0
  for gIdx, g in ipairs(GROUPS) do
    local list = buckets[gIdx]
    if #list > 0 then
      local insertAt = reaper.CountTracks(0)
      reaper.InsertTrackAtIndex(insertAt, true)
      local busTr = reaper.GetTrack(0, insertAt)
      reaper.GetSetMediaTrackInfo_String(busTr, "P_NAME", g.label, true)
      reaper.SetTrackColor(busTr, nativeColor(g))
      reaper.TrackFX_AddByName(busTr, "Bep Anh Trung", false, -1)

      -- Select tracks to move right below the new Bus folder
      reaper.Main_OnCommand(40297, 0) -- Unselect all tracks
      for _, tr in ipairs(list) do
        reaper.SetTrackSelected(tr, true)
      end
      reaper.ReorderSelectedTracks(insertAt + 1, 1) -- 1 = make child of folder at insertAt
      createdBuses = createdBuses + 1
    end
  end

  reaper.Main_OnCommand(40297, 0)
  reaper.PreventUIRefresh(-1)
  reaper.TrackList_AdjustWindows(false)
  reaper.UpdateArrange()
  reaper.Undo_EndBlock("Bep Anh Trung: Auto-Bus & Auto-Color", -1)

  reaper.MB(
    string.format("Hoan tat!\n- Da to mau: %d track\n- Da tao Bus that + gan Bep Anh Trung: %d Bus\n\n(Bam Ctrl+Z / Cmd+Z neu muon hoan tac.)", coloredCount, createdBuses),
    "Bep Anh Trung Auto-Bus",
    0
  )
end

main()
