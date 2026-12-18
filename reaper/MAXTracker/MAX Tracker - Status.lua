-- @description MAX Tracker: shows every MAX Tracker in the project, its BRIDGE ID, mode and tracks
local dir = debug.getinfo(1, "S").source:match("^@(.*[/\\])") or ""
local MT = dofile(dir .. "MAXTracker_lib.lua")
local r = reaper
local all = MT.all_trackers()
if #all == 0 then MT.msg("No MAX Tracker in this project.") return end
local out = {}
for _, t in ipairs(all) do
  local st = MT.read_state(t.id)
  out[#out + 1] = string.format("%s on \"%s\": %s", t.id or "(no id: plug-in older than 1.2)", MT.track_name(t.track), st and (st.mode .. ", " .. #(st.tracks or {}) .. " tracks, " .. st.bpm .. " BPM") or "no state yet (is audio running?)")
  if st then
    for _, tt in ipairs(st.tracks or {}) do
      out[#out + 1] = string.format("   %2d %-12s ch %2d  %s%s", tt.track, tt.name or "", tt.midiChannel or 0,
        tt.engine == "external" and ("> " .. ((tt.external and tt.external.fxName) or "MIDI")) or (tt.engine or ""),
        tt.ownOutput and ("  out " .. table.concat(tt.outputPins or {}, "/")) or "")
    end
  end
end
MT.msg(table.concat(out, "\n"))
