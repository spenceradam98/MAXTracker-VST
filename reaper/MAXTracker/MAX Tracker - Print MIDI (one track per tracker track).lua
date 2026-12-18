-- @description MAX Tracker: makes a PRINT track for every tracker track, armed to record that track's MIDI (channel by channel)
local dir = debug.getinfo(1, "S").source:match("^@(.*[/\\])") or ""
local MT = dofile(dir .. "MAXTracker_lib.lua")
local r = reaper
local hub = MT.current()
if not hub then MT.msg("Select a track with MAX Tracker.") return end
MT.set_mode(hub, "MIDI OUT")
local n, e = MT.print_setup(hub, true)
if not n then MT.msg(e) return end
MT.msg(n .. " print tracks armed. Press Record and play the song.")
