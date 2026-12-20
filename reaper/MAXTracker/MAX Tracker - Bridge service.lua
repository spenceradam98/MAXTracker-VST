-- @description MAX Tracker - Bridge service (plug-in parameters for the lane menus, and their links)
-- @about
--   Runs in the background (a toggle: run it again to stop it). For every MAX Tracker in the project it
--   tells the plug-in which plug-ins its tracks' MIDI reaches, with each one's real parameters, so the
--   tracker's lane menus can list them; and when you pick one there, it links that parameter to the CC
--   the tracker sends for it. The Control Hub does the same while it is open, so you only need this when
--   the Control Hub isn't running. To start it with REAPER, add it to Scripts/__startup.lua:
--     reaper.Main_OnCommand(reaper.NamedCommandLookup("_RS<this script's id>"), 0)
local dir = debug.getinfo(1, "S").source:match("^@(.*[/\\])") or ""
local MT = dofile(dir .. "MAXTracker_lib.lua")
local r = reaper

local _, _, section, cmd = r.get_action_context()
local KEY = "service_running"

-- a second run stops the first
if r.GetExtState(MT.EXT, KEY) == "1" and (r.time_precise() - (tonumber(r.GetExtState(MT.EXT, "service_beat")) or 0)) < 2 then
  r.SetExtState(MT.EXT, KEY, "stop", false)
  return
end
r.SetExtState(MT.EXT, KEY, "1", false)
if cmd and cmd ~= 0 then r.SetToggleCommandState(section, cmd, 1) r.RefreshToolbar2(section, cmd) end

local function stop()
  r.SetExtState(MT.EXT, KEY, "0", false)
  if cmd and cmd ~= 0 then r.SetToggleCommandState(section, cmd, 0) r.RefreshToolbar2(section, cmd) end
end

local function loop()
  if r.GetExtState(MT.EXT, KEY) == "stop" then stop() return end
  r.SetExtState(MT.EXT, "service_beat", tostring(r.time_precise()), false)
  local ok, e = pcall(MT.service_tick)
  if not ok then MT.log("bridge service: " .. tostring(e)) end
  r.defer(loop)
end

r.atexit(stop)
loop()
