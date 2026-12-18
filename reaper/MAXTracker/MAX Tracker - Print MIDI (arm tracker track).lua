-- @description MAX Tracker: arms the tracker's track to record its MIDI output, so pressing Record prints the patterns as MIDI items
local dir = debug.getinfo(1, "S").source:match("^@(.*[/\\])") or ""
local MT = dofile(dir .. "MAXTracker_lib.lua")
local r = reaper
local hub = MT.current()
if not hub then MT.msg("Select a track with MAX Tracker.") return end
MT.set_mode(hub, "MIDI OUT")
local n, e = MT.print_setup(hub, false)
if not n then MT.msg(e) return end
MT.msg("Armed: press Record and play. The tracker's MIDI (every track, on its own channel) is recorded on its track.\n\nTip: the MIDI button in the plug-in drags the pattern (or Shift: the song) straight into REAPER as a .mid file.")
