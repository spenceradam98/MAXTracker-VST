-- @description MAX Tracker: links the parameters of the instrument after the tracker (or on the routed tracks) to tracker CCs and gives each an automation lane
local dir = debug.getinfo(1, "S").source:match("^@(.*[/\\])") or ""
local MT = dofile(dir .. "MAXTracker_lib.lua")
local r = reaper
local hub, fx = MT.current()
if not hub then MT.msg("Select a track with MAX Tracker.") return end
local ok, filter = r.GetUserInputs("MAX Tracker: link parameters", 1, "Only names with (comma list; blank = first 16),extrawidth=160", "")
if not ok then return end
filter = filter ~= "" and filter or nil
local id = MT.bridge_id(hub, fx)
local st = MT.read_state(id)
local cmds, linked = {}, 0
local inst = MT.instrument_on(hub, fx)
if inst and (r.GetTrackNumSends(hub, 0) == 0) then
  local ext, n = MT.external_for(hub, inst, { filter = filter })
  cmds[#cmds + 1] = { cmd = "track", track = 1, external = ext, lanesForParams = true }
  linked = n
else
  -- each routed track: find which tracker track plays it by its MIDI channel
  for i = 0, r.GetTrackNumSends(hub, 0) - 1 do
    local dest = r.GetTrackSendInfo_Value(hub, 0, i, "P_DESTTRACK")
    local ch = math.floor(r.GetTrackSendInfo_Value(hub, 0, i, "I_MIDIFLAGS")) & 31
    local ifx = MT.instrument_on(dest)
    if ch > 0 and ifx and st and st.tracks then
      for _, t in ipairs(st.tracks) do
        if t.midiChannel == ch then
          local ext, n = MT.external_for(dest, ifx, { filter = filter })
          cmds[#cmds + 1] = { cmd = "track", track = t.track, external = ext, lanesForParams = true }
          linked = linked + n
          break
        end
      end
    end
  end
end
if #cmds == 0 then MT.msg("No instrument found after the tracker or on its routed tracks.") return end
MT.send_and_wait(id, cmds, function(st2, m)
  MT.msg(st2 and (linked .. " parameters linked. Each has a lane in the tracker (first 8 per track); draw them in the AUTOMATION box.") or m)
end)
