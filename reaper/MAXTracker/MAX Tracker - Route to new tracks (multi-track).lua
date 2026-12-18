-- @description MAX Tracker: the tracker on the selected track (or a new one) sends each of its tracks to its own new REAPER track, with a plug-in or Control Hub patch loaded
local dir = debug.getinfo(1, "S").source:match("^@(.*[/\\])") or ""
local MT = dofile(dir .. "MAXTracker_lib.lua")
local r = reaper
local ok, csv = r.GetUserInputs("MAX Tracker: multi-track", 3,
  "How many tracks (1-16)|Plug-in for every track (blank = none yet)|Names (comma list; blank = TRACK 1..),separator=|,extrawidth=200",
  "4||")
if not ok then return end
local n, plugin, names = csv:match("^(.-)|(.-)|(.-)$")
n = math.max(1, math.min(16, tonumber(n) or 4))
local list = {}
for s in (names or ""):gmatch("[^,]+") do list[#list + 1] = s:gsub("^%s+", ""):gsub("%s+$", "") end
local hub = r.GetSelectedTrack(0, 0) or MT.new_track_after(nil, "MAX TRACKER")
local routes = {}
for i = 1, n do routes[i] = { name = list[i] or ("TRACK " .. i), plugin = plugin ~= "" and plugin or nil } end
MT.setup_multi(hub, routes, {}, function(done, m) MT.msg(m) end)
