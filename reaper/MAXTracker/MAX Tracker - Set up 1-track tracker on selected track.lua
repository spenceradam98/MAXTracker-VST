-- @description MAX Tracker: put MAX Tracker first on the selected track so it programs the plug-in after it (notes, CCs, linked parameters)
local dir = debug.getinfo(1, "S").source:match("^@(.*[/\\])") or ""
local MT = dofile(dir .. "MAXTracker_lib.lua")
local r = reaper
local tr = r.GetSelectedTrack(0, 0)
if not tr then MT.msg("Select the track with your instrument (or an empty track) first.") return end
local ok, csv = r.GetUserInputs("MAX Tracker: 1-track tracker", 3,
  "Link which parameters (blank = first 16; or words: cutoff,res)|How many to link (0-64)|Keep the current song (y/n),separator=|,extrawidth=160",
  "|16|n")
if not ok then return end
local filter, n, keep = csv:match("^(.-)|(.-)|(.-)$")
MT.setup_single(tr, { filter = filter ~= "" and filter or nil, max = math.max(0, math.min(64, tonumber(n) or 16)),
  link = (tonumber(n) or 16) > 0, keep = (keep or ""):lower():sub(1, 1) == "y" }, function(done, m)
  MT.msg(m)
end)
