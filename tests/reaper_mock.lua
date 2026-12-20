-- Runs the MAX Tracker REAPER pack against a fake `reaper` (lua5.4 tests/reaper_mock.lua <out dir>).
-- The fake keeps tracks, plug-ins, parameters, sends and named config values;
-- a fake MAX Tracker answers bridge commands. Every command file the scripts
-- write is copied to <out dir>, where max_upstream_tests --bridge-dir checks
-- the real plug-in code accepts it.
local OUT = arg[1] or "/tmp/mt_bridge_out"
local ROOT = (debug.getinfo(1, "S").source:match("^@(.*[/\\])") or "./") .. "../"
local PACK = ROOT .. "reaper/MAXTracker/"
local HOME = os.tmpname() .. ".d"
os.remove(HOME:sub(1, -3))
os.execute("mkdir -p '" .. HOME .. "' '" .. OUT .. "'")
os.execute("rm -f '" .. OUT .. "'/*.cmd.json")

local fails, checks = 0, 0
local function check(ok, what)
  checks = checks + 1
  if not ok then fails = fails + 1 print("FAIL " .. what) end
end

---------------------------------------------------------------- the fake REAPER
local R = { tracks = {}, sel = {}, deferred = {}, clock = 0, menu_pick = 1, inputs = {}, messages = {}, ext = {} }
local guids = 0
local function new_fx(name)
  guids = guids + 1
  local fx = { name = name, params = {}, cfg = {}, preset = "", guid = string.format("{0000%04d-MOCK}", guids) }
  if name:find("MAX Tracker") then
    for i = 1, 128 do fx.params[#fx.params + 1] = { name = string.format("T%02d A%d", (i - 1) // 8 + 1, (i - 1) % 8 + 1) } end
    fx.params[#fx.params + 1] = { name = "BRIDGE ID", text = string.format("MT-%06d", 100000 + math.random(899999)) }
  elseif name:find("ReaSynth") or name:find("Synth") then
    for _, n in ipairs({ "Volume", "Tuning", "Attack", "Decay", "Sustain", "Release", "Square mix", "Saw mix", "Triangle mix",
      "Cutoff", "Resonance", "Extra sine mix", "Bypass", "Wet", "Delta" }) do fx.params[#fx.params + 1] = { name = n } end
    fx.preset = "Init"
  else
    for _, n in ipairs({ "Gain", "Bypass", "Wet" }) do fx.params[#fx.params + 1] = { name = n } end
  end
  return fx
end
local function new_track(name) return { name = name or "", fx = {}, rec = {}, info = { I_NCHAN = 2, I_FOLDERDEPTH = 0, B_MAINSEND = 1 }, sends = {} } end
local function idx_of(tr) for i, t in ipairs(R.tracks) do if t == tr then return i end end end
local function fx_of(tr, fx) if fx >= 0x1000000 then return tr.rec[fx - 0x1000000 + 1] end return tr.fx[fx + 1] end

reaper = {
  GetOS = function() return "Other" end,
  GetResourcePath = function() return HOME end,
  RecursiveCreateDirectory = function(p) os.execute("mkdir -p '" .. p .. "'") return 1 end,
  ShowMessageBox = function(s) R.messages[#R.messages + 1] = s return 1 end,
  ShowConsoleMsg = function(s) io.write(s) end,
  time_precise = function() R.clock = R.clock + 0.01 return R.clock end,
  defer = function(f) R.deferred[#R.deferred + 1] = f end,
  Undo_BeginBlock = function() end, Undo_EndBlock = function() end,
  PreventUIRefresh = function() end, TrackList_AdjustWindows = function() end,
  CountTracks = function() return #R.tracks end,
  GetTrack = function(_, i) return R.tracks[i + 1] end,
  CountSelectedTracks = function() return #R.sel end,
  GetSelectedTrack = function(_, i) return R.sel[i + 1] end,
  InsertTrackAtIndex = function(i) table.insert(R.tracks, i + 1, new_track()) end,
  GetSetMediaTrackInfo_String = function(tr, k, v, set)
    if set then tr.name = v return true, v end
    return true, tr.name
  end,
  GetMediaTrackInfo_Value = function(tr, k)
    if k == "IP_TRACKNUMBER" then return idx_of(tr) end
    return tr.info[k] or 0
  end,
  SetMediaTrackInfo_Value = function(tr, k, v) tr.info[k] = v return true end,
  TrackFX_GetCount = function(tr) return #tr.fx end,
  TrackFX_GetFXGUID = function(tr, fx) local f = fx_of(tr, fx) return f and f.guid or "" end,
  get_action_context = function() return true, "", 0, 0 end,
  GetExtState = function(sec, k) return (R.ext[sec .. "/" .. k]) or "" end,
  SetExtState = function(sec, k, v) R.ext[sec .. "/" .. k] = v end,
  SetToggleCommandState = function() end, RefreshToolbar2 = function() end,
  atexit = function(f) R.atexit = f end,
  TrackFX_GetRecCount = function(tr) return #tr.rec end,
  TrackFX_GetFXName = function(tr, fx) local f = fx_of(tr, fx) return f ~= nil, f and f.name or "" end,
  TrackFX_GetNamedConfigParm = function(tr, fx, k)
    local f = fx_of(tr, fx)
    if not f then return false, "" end
    if k == "fx_name" then return true, f.name end
    return f.cfg[k] ~= nil, f.cfg[k] or ""
  end,
  TrackFX_SetNamedConfigParm = function(tr, fx, k, v) local f = fx_of(tr, fx) if not f then return false end f.cfg[k] = v return true end,
  TrackFX_AddByName = function(tr, name, rec, pos)
    local full = ({ ["MAX Tracker"] = "VST3i: MAX Tracker (MAX Audio)", ["ReaSynth"] = "VSTi: ReaSynth (Cockos)" })[name]
    if not full then return -1 end
    local f = new_fx(full)
    if pos == -1000 then table.insert(tr.fx, 1, f) return 0 end
    tr.fx[#tr.fx + 1] = f
    return #tr.fx - 1
  end,
  TrackFX_GetNumParams = function(tr, fx) return #fx_of(tr, fx).params end,
  TrackFX_GetParamName = function(tr, fx, p) local q = fx_of(tr, fx).params[p + 1] return q ~= nil, q and q.name or "" end,
  TrackFX_GetFormattedParamValue = function(tr, fx, p) local q = fx_of(tr, fx).params[p + 1] return true, q.text or "0.5" end,
  TrackFX_GetPreset = function(tr, fx) local f = fx_of(tr, fx) return f.preset ~= "", f.preset end,
  TrackFX_SetPreset = function(tr, fx, p) fx_of(tr, fx).preset = p return true end,
  GetTrackNumSends = function(tr) return #tr.sends end,
  CreateTrackSend = function(src, dest) src.sends[#src.sends + 1] = { P_DESTTRACK = dest, I_SRCCHAN = 0, I_DSTCHAN = 0, I_MIDIFLAGS = 0 } return #src.sends - 1 end,
  GetTrackSendInfo_Value = function(tr, cat, i, k) return tr.sends[i + 1][k] end,
  SetTrackSendInfo_Value = function(tr, cat, i, k, v) tr.sends[i + 1][k] = v return true end,
  EnumerateFiles = function(dir, i)
    local p = io.popen("ls -1 '" .. dir .. "' 2>/dev/null")
    local list = {}
    for l in p:lines() do list[#list + 1] = l end
    p:close()
    table.sort(list)
    return list[i + 1]
  end,
  GetUserInputs = function(title, n, caps, defaults)
    local v = R.inputs[title]
    if v == false then return false, "" end
    return true, v or defaults
  end,
}
gfx = { init = function() end, quit = function() end, mouse_x = 0, mouse_y = 0, showmenu = function() return R.menu_pick end }
os.getenv = (function(orig) return function(k) if k == "XDG_CONFIG_HOME" then return HOME .. "/config" end return orig(k) end end)(os.getenv)

local MT = dofile(PACK .. "MAXTracker_lib.lua")
local json = MT.json

-- the fake plug-in: applies a pending command file like the real one (copies it out, answers in the state file)
local saved = 0
local function fake_plugins(label)
  for _, tr in ipairs(R.tracks) do
    local fx = MT.find_tracker(tr)
    if fx then
      local id = MT.bridge_id(tr, fx)
      local path = MT.bridge_folder() .. "/" .. id .. ".cmd.json"
      local s = MT.read_file(path)
      if s then
        saved = saved + 1
        MT.write_file(string.format("%s/%02d-%s.cmd.json", OUT, saved, label), s)
        os.remove(path)
        local c = json.decode(s)
        local st = MT.read_state(id) or { format = "maxtracker-bridge", version = 1, id = id, mode = "MIDI OUT", bpm = 174, tracks = json.array({}) }
        st.lastCommand = { seq = c.seq, ok = true, message = "ok" }
        for _, cmd in ipairs(c.commands) do
          if cmd.cmd == "tracks" then
            for i, t in ipairs(cmd.tracks) do
              st.tracks[i] = { track = i, name = t.name, midiChannel = t.midiChannel or i, ownOutput = t.ownOutput or false,
                engine = (t.external and t.external.enabled ~= false) and "external" or "sub", preset = "Init", external = t.external }
            end
          elseif cmd.cmd == "layout" then
            st.tracks = json.array({})
            if cmd.layout == "single" then st.tracks[1] = { track = 1, name = "MIDI", midiChannel = 1, engine = "external" } end
          elseif cmd.cmd == "track" and st.tracks[cmd.track] then
            st.tracks[cmd.track].external = cmd.external
          elseif cmd.cmd == "fxCatalog" then
            st.wantCatalog = false
            R.catalogs = (R.catalogs or 0) + 1
            R.last_catalog = cmd
          end
        end
        MT.write_file(MT.bridge_folder() .. "/" .. id .. ".json", json.encode(st))
      end
    end
  end
end

local function run_deferred(label)
  for _ = 1, 2000 do
    if #R.deferred == 0 then return end
    local list = R.deferred
    R.deferred = {}
    fake_plugins(label)
    for _, f in ipairs(list) do f() end
  end
end

local function action(name, label)
  R.messages = {}
  dofile(PACK .. "MAX Tracker - " .. name .. ".lua")
  run_deferred(label)
  return R.messages[#R.messages] or ""
end

---------------------------------------------------------------- JSON round trip
do
  local s = json.encode({ a = 1, b = json.array({ 1.5, "x\"y\n", true }), c = { d = json.array({}) } })
  local v = json.decode(s)
  check(v.a == 1 and v.b[1] == 1.5 and v.b[2] == "x\"y\n" and v.b[3] == true, "json round trip")
  check(json.encode(json.decode("[]")) == "[]" and json.encode(json.decode("{}")) == "{}", "empty array/object")
  check(json.decode('{"u":"\\u00e9"}').u == "é", "unicode escape")
  local cc = MT.free_ccs()
  check(cc[1] == 3 and cc[2] == 5 and cc[3] == 9, "free CCs start 3, 5, 9")
  for _, n in ipairs(cc) do check(not (n >= 32 and n <= 63) and n ~= 7 and n ~= 10 and n ~= 11 and n < 120, "free CC " .. n) end
end

---------------------------------------------------------------- 1-track tracker on a synth track
do
  local tr = new_track("LEAD")
  R.tracks = { tr }
  reaper.TrackFX_AddByName(tr, "ReaSynth", false, -1)
  R.sel = { tr }
  local m = action("Set up 1-track tracker on selected track", "single")
  check(tr.fx[1].name:find("MAX Tracker") ~= nil and tr.fx[2].name:find("ReaSynth") ~= nil, "tracker first, synth after")
  check(m:find("1%-track tracker") ~= nil, "single message: " .. m)
  local synth = tr.fx[2]
  check(synth.cfg["param.9.plink.midi_msg2"] ~= nil, "Cutoff (param 9) linked")
  check(synth.cfg["param.9.plink.effect"] == "-100" and synth.cfg["param.9.plink.midi_msg"] == "176", "linked to MIDI CC")
  check(synth.cfg["param.12.plink.active"] == nil, "Bypass not linked")
  check(tr.info.I_RECARM == 1, "armed for keys")
  local c = json.decode(MT.read_file(OUT .. "/01-single.cmd.json"))
  check(c and c.commands[1].cmd == "layout" and c.commands[1].layout == "single", "layout single sent")
  check(c.commands[2].external.fxName == "ReaSynth" and #c.commands[2].external.params == 12, "12 params sent")
  check(c.commands[2].external.params[1].number == 3 and c.commands[2].external.params[1].fxParam == 0, "first param CC3 / fx param 0")
  check(tonumber(synth.cfg["param.0.plink.midi_msg2"]) == 3, "link CC matches the command")
  -- 1.3: the plug-in's real parameter list goes along, for the lane menus
  local cat = c.commands[3]
  check(cat and cat.cmd == "fxCatalog" and #cat.tracks == 1 and #cat.tracks[1].fx == 1, "fxCatalog sent with the setup")
  local f1 = cat and cat.tracks[1].fx[1]
  check(f1 and f1.guid == synth.guid and f1.name:find("ReaSynth") ~= nil and #f1.params == 12, "ReaSynth: 12 real parameters, GUID")
  check(f1 and f1.params[10][1] == 9 and f1.params[10][2] == "Cutoff", "param list is [index, name]")

  -- the bridge service: a parameter picked in the tracker's lane menu gets linked to its CC
  local id = MT.bridge_id(tr, 0)
  local st = MT.read_state(id)
  st.tracks[1].external = { enabled = true, fxName = "ReaSynth", params = json.array({
    { name = "Resonance", kind = "CC", number = 70, fxParam = 10, fxGuid = synth.guid } }) }
  st.wantCatalog = true
  MT.write_file(MT.bridge_folder() .. "/" .. id .. ".json", json.encode(st))
  R.catalogs = 0
  local did = MT.service_tick(true)
  fake_plugins("service")
  check(did.links == 1 and tonumber(synth.cfg["param.10.plink.midi_msg2"]) == 70 and synth.cfg["param.10.plink.midi_chan"] == "0", "service linked Resonance to CC 70")
  check(did.catalogs == 1 and R.catalogs == 1, "service sent the catalogue when asked")
  did = MT.service_tick(true)
  fake_plugins("service2")
  check(did.links == 0 and did.catalogs == 0, "nothing again when nothing changed")
  reaper.TrackFX_AddByName(tr, "ReaSynth", false, -1)   -- a second synth after the tracker
  did = MT.service_tick(true)
  fake_plugins("service3")
  check(did.catalogs == 1 and R.last_catalog and #R.last_catalog.tracks[1].fx == 2, "a new plug-in sends the catalogue again")
  -- the service action runs and stops on a second run
  R.ext = {}
  dofile(PACK .. "MAX Tracker - Bridge service.lua")
  check(R.ext["MAXTracker/service_running"] == "1" and #R.deferred == 1, "service running")
  dofile(PACK .. "MAX Tracker - Bridge service.lua")
  check(R.ext["MAXTracker/service_running"] == "stop", "second run asks it to stop")
  local f = table.remove(R.deferred)
  f()
  check(R.ext["MAXTracker/service_running"] == "0" and #R.deferred == 0, "service stopped")
end

---------------------------------------------------------------- the bridge service with routed tracks: each channel's plug-ins
do
  local hub, a, b = new_track("HUB"), new_track("BASS"), new_track("PAD")
  R.tracks = { hub, a, b }
  reaper.TrackFX_AddByName(hub, "MAX Tracker", false, -1000)
  reaper.TrackFX_AddByName(a, "ReaSynth", false, -1)
  reaper.TrackFX_AddByName(b, "ReaSynth", false, -1)
  MT.midi_send(hub, a, 1)
  MT.midi_send(hub, b, 2)
  local cmd = MT.catalog_command(hub, 0, { tracks = { { track = 1, midiChannel = 1 }, { track = 2, midiChannel = 2 } } })
  check(#cmd.tracks == 2 and #cmd.tracks[1].fx == 1 and cmd.tracks[1].fx[1].guid == a.fx[1].guid and cmd.tracks[1].fx[1].where == "BASS",
    "channel 1 reaches BASS's synth only")
  check(cmd.tracks[2].fx[1].guid == b.fx[1].guid, "channel 2 reaches PAD's synth")
  MT.write_file(OUT .. "/95-catalog.cmd.json", json.encode({ seq = 1, commands = json.array({ cmd }) }))
end

---------------------------------------------------------------- multi-track to new tracks
do
  local hub = new_track("")
  R.tracks = { hub }
  R.sel = { hub }
  R.inputs["MAX Tracker: multi-track"] = "4|ReaSynth|BASS, REESE"
  local m = action("Route to new tracks (multi-track)", "multi")
  check(#R.tracks == 5, "4 tracks made (" .. #R.tracks .. ")")
  check(R.tracks[2].name == "BASS" and R.tracks[3].name == "REESE" and R.tracks[4].name == "TRACK 3", "track names")
  check(#hub.sends == 4, "4 sends")
  for i, s in ipairs(hub.sends) do
    check(s.I_SRCCHAN == -1 and s.I_MIDIFLAGS == (i | 32), "send " .. i .. " MIDI ch " .. i .. " -> ch 1")
    check(s.P_DESTTRACK == R.tracks[i + 1], "send " .. i .. " to its track")
    check(s.P_DESTTRACK.fx[1] and s.P_DESTTRACK.fx[1].name:find("ReaSynth") ~= nil, "synth on routed track " .. i)
    check(s.P_DESTTRACK.fx[1].cfg["param.0.plink.active"] == "1", "linked on routed track " .. i)
  end
  check(hub.info.I_FOLDERDEPTH == 1 and R.tracks[5].info.I_FOLDERDEPTH == -1, "routed tracks in a folder")
  check(m:find("routed to 4") ~= nil, "multi message: " .. m)

  -- link again (by channel), print, status, save as a layout
  R.sel = { hub }
  R.inputs["MAX Tracker: link parameters"] = "cut,res"
  m = action("Link next plug-in parameters", "relink")
  check(m:find("8 parameters linked") ~= nil, "relink cutoff+resonance on 4 tracks: " .. m)
  m = action("Status", "status")
  check(m:find("BASS") ~= nil and m:find("ReaSynth") ~= nil, "status lists tracks")
  m = action("Print MIDI (one track per tracker track)", "print")
  check(m:find("4 print tracks") ~= nil, "4 print tracks: " .. m)
  check(R.tracks[#R.tracks].info.I_RECMODE == 4 and R.tracks[#R.tracks].info.I_RECARM == 1, "print track records MIDI output")
  R.inputs["MAX Tracker: save layout"] = "Mock layout"
  m = action("Save routing as layout", "save")
  check(m:find("Saved") ~= nil, "layout saved: " .. m)
  local L = MT.read_layout(MT.layouts_folder() .. "/Mock layout.json")
  check(L and L.layout == "multi" and #L.tracks == 4 and L.tracks[1].plugin and L.tracks[1].channel == 1, "saved layout has the routes")
end

---------------------------------------------------------------- route to selected tracks (instruments already there)
do
  local hub = new_track("MAX TRACKER")
  local a, b = new_track("PAD"), new_track("KEYS")
  R.tracks = { hub, a, b }
  reaper.TrackFX_AddByName(hub, "MAX Tracker", false, -1000)
  reaper.TrackFX_AddByName(a, "ReaSynth", false, -1)
  reaper.TrackFX_AddByName(b, "ReaSynth", false, -1)
  R.sel = { hub, a, b }
  local m = action("Route to selected tracks", "selected")
  check(#hub.sends == 2 and hub.sends[2].I_MIDIFLAGS == (2 | 32), "selected tracks get channels 1, 2")
  check(#R.tracks == 3 and #a.fx == 1, "no new tracks or plug-ins")
  check(m:find("routed to 2") ~= nil, "selected message: " .. m)
end

---------------------------------------------------------------- every factory layout
do
  local list = MT.layouts()
  local factory = 0
  for _, L in ipairs(list) do if L.factory then factory = factory + 1 end end
  check(factory == 4, "4 factory layouts (" .. factory .. ")")
  for i, L in ipairs(list) do
    if L.factory then
      local tr = new_track("")
      R.tracks = { tr }
      reaper.TrackFX_AddByName(tr, "ReaSynth", false, -1)
      R.sel = { tr }
      R.menu_pick = i
      local m = action("Apply layout", "layout" .. i)
      check(m ~= "" and not m:find("didn't answer"), "layout " .. L.name .. ": " .. m)
      if L.layout.layout ~= "single" then
        check(#tr.sends == #L.layout.tracks, "layout " .. L.name .. " sends")
        for k, t in ipairs(L.layout.tracks) do
          local s = tr.sends[k]
          if t.audio then
            check(s.I_SRCCHAN == 2 * k and s.I_MIDIFLAGS == 31, "audio send " .. k .. " from pins " .. (2 * k + 1))
          else
            check(s.I_SRCCHAN == -1, "MIDI send " .. k)
          end
        end
        local audio = 0
        for _, t in ipairs(L.layout.tracks) do if t.audio then audio = audio + 1 end end
        if audio > 0 then check(tr.info.I_NCHAN >= 2 + 2 * #L.layout.tracks or tr.info.I_NCHAN >= 2 + 2 * audio, "enough channels for own outputs") end
      end
    end
  end
end

---------------------------------------------------------------- an Automation Lab curve as a command
do
  local pts = {}
  for i = 0, 4000 do pts[#pts + 1] = { i / 1000, 0.5 + 0.5 * math.sin(i / 300) } end
  local c = MT.curve_command(pts, 2, "Cutoff", {})
  check(#c.points <= 1502 and c.points[#c.points][1] == 4 and c.param == "Cutoff" and c.units == "qn", "curve command thinned")
  local id = "MT-000777"
  MT.send(id, { { cmd = "track", track = 2, external = { enabled = true, fxName = "ReaSynth", params = json.array({ { name = "Cutoff", kind = "CC", number = 3, fxParam = 9 } }) } }, c })
  local s = MT.read_file(MT.bridge_folder() .. "/" .. id .. ".cmd.json")
  MT.write_file(OUT .. "/90-curve.cmd.json", s)
  check(s ~= nil and json.decode(s).commands[2].cmd == "curve", "curve command written")
end

print(string.format("reaper mock: %d checks, %d failed (command files in %s)", checks, fails, OUT))
os.execute("rm -rf '" .. HOME .. "'")
os.exit(fails == 0 and 0 or 1)
