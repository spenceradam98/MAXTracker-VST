-- @description MAX Tracker: select the tracker's track first, then the instrument tracks; tracker track 1 goes to the second selected track, 2 to the third...
local dir = debug.getinfo(1, "S").source:match("^@(.*[/\\])") or ""
local MT = dofile(dir .. "MAXTracker_lib.lua")
local r = reaper
local hub = r.GetSelectedTrack(0, 0)
if not hub or not MT.find_tracker(hub) then MT.msg("Select the track with MAX Tracker first, then the tracks it should play (Ctrl/Cmd-click).") return end
local routes = MT.routes_from_selected(hub)
if #routes == 0 then MT.msg("Also select the tracks the tracker should play.") return end
MT.setup_multi(hub, routes, { keep = true, folder = false }, function(done, m) MT.msg(m) end)
