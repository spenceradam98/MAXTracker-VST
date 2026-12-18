-- 1) ControlHub_pages.lua, in P.new(TP): add the MAX Tracker page when the pack is installed.
--    (scripts = the Scripts folder the hub scans; the hub sets pg.lib_dir like for its own pages)
  local mt_path = reaper.GetResourcePath() .. "/Scripts/MAXTracker/MAXTracker_page.lua"
  local okmt, mt = pcall(dofile, mt_path)
  if okmt and type(mt) == "function" then list[#list + 1] = mt() end

-- 2) ControlHub_tracks.lua, TP.STARTERS: starter tracks with MAX Tracker on them.
  { id = "maxtracker", name = "MAX Tracker (1 track)", bank = "keys",
    desc = "A MIDI track armed for your keyboard with MAX Tracker first: put your synth after it and run Link parameters.",
    tracks = { { name = "MAX TRACKER", midi = true, arm = true, fx = { "MAX Tracker" } } } },
  { id = "maxtracker4", name = "MAX Tracker + 4 tracks", bank = "keys",
    desc = "A MAX TRACKER folder with 4 instrument tracks; then run MAX Tracker > Route to selected tracks.",
    tracks = { { name = "MAX TRACKER", folder = 1, midi = true, arm = true, fx = { "MAX Tracker" } },
               { name = "DRUMS" }, { name = "BASS" }, { name = "CHORDS" }, { name = "LEAD", folder = -1 } } },
