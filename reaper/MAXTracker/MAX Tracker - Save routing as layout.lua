-- @description MAX Tracker: saves the selected tracker's routing (tracks, plug-ins, presets, MAX synths) as a layout you can build again from the Control Hub
local dir = debug.getinfo(1, "S").source:match("^@(.*[/\\])") or ""
local MT = dofile(dir .. "MAXTracker_lib.lua")
local r = reaper
local hub = MT.current()
if not hub then MT.msg("Select a track with MAX Tracker.") return end
local ok, name = r.GetUserInputs("MAX Tracker: save layout", 1, "Layout name,extrawidth=160", "My layout")
if not ok or name == "" then return end
local path, e = MT.save_layout(hub, name)
MT.msg(path and ("Saved " .. path) or e)
