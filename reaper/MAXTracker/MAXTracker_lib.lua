-- MAX Tracker for REAPER: the library the MAX Tracker actions and the
-- Control Hub page share.
--
-- The MAX Tracker plug-in (1.2+) has a BRIDGE ID parameter ("MT-123456").
-- It writes what it is doing to <bridge folder>/<id>.json and reads
-- commands from <bridge folder>/<id>.cmd.json (checked 5 times a second,
-- deleted once applied). This library finds the tracker on a track, reads
-- that state, sends commands, and does the REAPER side of the routing:
-- MIDI sends per channel, audio from the tracker's own outputs, parameter
-- links from the tracker's CCs to the next plug-in's knobs, MIDI printing.
--
-- No SWS or ReaImGui needed. REAPER 6.40 or newer (7.x for the parameter
-- link API that "Link" uses).
local M = {}
local r = reaper

M.EXT = "MAXTracker"
M.VERSION = "1.3.0"
M.SEP = package.config:sub(1, 1) == "\\" and "\\" or "/"
M.FX_MATCH = "MAX Tracker"           -- the plug-in's name, as REAPER lists it
M.MAX_TRACKS = 16                    -- tracks in a tracker pattern
M.MAX_LANES = 32                     -- automation lanes per track (1.3; 8 before)
M.MAX_LINKS = 16                     -- parameters linked per instrument by default
local dir = debug.getinfo(1, "S").source:match("^@(.*[/\\])") or ""
M.DIR = dir

---------------------------------------------------------------- small JSON
-- enough JSON for the bridge files: objects, arrays, strings, numbers, bools, null
local json = {}
M.json = json

local function esc_str(s)
  return '"' .. s:gsub('[%c"\\]', function(c)
    local m = { ['"'] = '\\"', ['\\'] = '\\\\', ['\n'] = '\\n', ['\r'] = '\\r', ['\t'] = '\\t' }
    return m[c] or string.format("\\u%04x", c:byte())
  end) .. '"'
end

local function is_array(t)
  if next(t) == nil then return t.__array == true or getmetatable(t) == json.ARRAY end
  local n = 0
  for k in pairs(t) do
    if type(k) ~= "number" or k < 1 or k % 1 ~= 0 then return false end
    n = n + 1
  end
  return n == #t
end
json.ARRAY = {}
function json.array(t) return setmetatable(t or {}, json.ARRAY) end

function json.encode(v)
  local tv = type(v)
  if v == nil or v == json.null then return "null"
  elseif tv == "boolean" then return v and "true" or "false"
  elseif tv == "number" then
    if v ~= v or v == math.huge or v == -math.huge then return "0" end
    if v % 1 == 0 and math.abs(v) < 2 ^ 53 then return string.format("%d", v) end
    return string.format("%.6g", v)
  elseif tv == "string" then return esc_str(v)
  elseif tv == "table" then
    local out = {}
    if is_array(v) then
      for i = 1, #v do out[i] = json.encode(v[i]) end
      return "[" .. table.concat(out, ",") .. "]"
    end
    local keys = {}
    for k in pairs(v) do if type(k) == "string" and k ~= "__array" then keys[#keys + 1] = k end end
    table.sort(keys)
    for _, k in ipairs(keys) do out[#out + 1] = esc_str(k) .. ":" .. json.encode(v[k]) end
    return "{" .. table.concat(out, ",") .. "}"
  end
  return "null"
end

json.null = setmetatable({}, { __tostring = function() return "null" end })

function json.decode(s)
  local i = 1
  local function ws() i = s:find("[^ \t\r\n]", i) or #s + 1 end
  local function err(m) error("JSON: " .. m .. " at " .. i, 0) end
  local val
  local function str()
    i = i + 1
    local out = {}
    while true do
      local c = s:sub(i, i)
      if c == "" then err("unfinished string") end
      if c == '"' then i = i + 1 break end
      if c == "\\" then
        local e = s:sub(i + 1, i + 1)
        local m = { b = "\b", f = "\f", n = "\n", r = "\r", t = "\t", ['"'] = '"', ["\\"] = "\\", ["/"] = "/" }
        if e == "u" then
          local cp = tonumber(s:sub(i + 2, i + 5), 16) or 63
          if cp >= 0xD800 and cp <= 0xDBFF and s:sub(i + 6, i + 7) == "\\u" then
            local lo = tonumber(s:sub(i + 8, i + 11), 16) or 0xDC00
            cp = 0x10000 + (cp - 0xD800) * 0x400 + (lo - 0xDC00)
            i = i + 6
          end
          out[#out + 1] = utf8 and utf8.char(cp) or "?"
          i = i + 6
        else
          out[#out + 1] = m[e] or e
          i = i + 2
        end
      else
        local j = s:find('["\\]', i) or #s + 1
        out[#out + 1] = s:sub(i, j - 1)
        i = j
      end
    end
    return table.concat(out)
  end
  function val()
    ws()
    local c = s:sub(i, i)
    if c == "{" then
      i = i + 1
      local t = {}
      ws()
      if s:sub(i, i) == "}" then i = i + 1 return t end
      while true do
        ws()
        if s:sub(i, i) ~= '"' then err("expected a key") end
        local k = str()
        ws()
        if s:sub(i, i) ~= ":" then err("expected :") end
        i = i + 1
        t[k] = val()
        ws()
        local d = s:sub(i, i)
        i = i + 1
        if d == "}" then return t end
        if d ~= "," then err("expected , or }") end
      end
    elseif c == "[" then
      i = i + 1
      local t = json.array({})
      ws()
      if s:sub(i, i) == "]" then i = i + 1 return t end
      while true do
        t[#t + 1] = val()
        ws()
        local d = s:sub(i, i)
        i = i + 1
        if d == "]" then return t end
        if d ~= "," then err("expected , or ]") end
      end
    elseif c == '"' then return str()
    elseif s:sub(i, i + 3) == "true" then i = i + 4 return true
    elseif s:sub(i, i + 4) == "false" then i = i + 5 return false
    elseif s:sub(i, i + 3) == "null" then i = i + 4 return nil
    else
      local num = s:match("^-?%d+%.?%d*[eE]?[-+]?%d*", i)
      if not num or num == "" then err("unexpected " .. (c ~= "" and c or "end")) end
      i = i + #num
      return tonumber(num)
    end
  end
  local ok, v = pcall(val)
  if not ok then return nil, v end
  return v
end

---------------------------------------------------------------- files
function M.read_file(path)
  local f = io.open(path, "rb")
  if not f then return nil end
  local s = f:read("a")
  f:close()
  return s
end

function M.write_file(path, s)
  local f = io.open(path, "wb")
  if not f then return false end
  f:write(s)
  f:close()
  return true
end

local function exists(path) local f = io.open(path, "rb") if f then f:close() return true end return false end
M.exists = exists

-- where the plug-in keeps its bridge files (same as the plug-in's bridgeFolder())
function M.bridge_folder()
  local os_name = r.GetOS and r.GetOS() or ""
  if os_name:find("Win") then
    return (os.getenv("APPDATA") or "") .. "\\MAX Tracker\\Bridge"
  elseif os_name:find("OSX") or os_name:find("mac") then
    return (os.getenv("HOME") or "") .. "/Library/Application Support/MAX Tracker/Bridge"
  end
  local xdg = os.getenv("XDG_CONFIG_HOME")
  return (xdg and xdg ~= "" and xdg or ((os.getenv("HOME") or "") .. "/.config")) .. "/MAX Tracker/Bridge"
end

-- our own folders in REAPER's resource path: layouts you save
function M.data_folder() return r.GetResourcePath() .. M.SEP .. "Data" .. M.SEP .. "MAXTracker" end
function M.layouts_folder() return M.data_folder() .. M.SEP .. "Layouts" end

---------------------------------------------------------------- messages
function M.msg(s) r.ShowMessageBox(s, "MAX Tracker", 0) end
function M.log(s) r.ShowConsoleMsg("MAX Tracker: " .. tostring(s) .. "\n") end

---------------------------------------------------------------- finding the tracker
local REC_FX = 0x1000000

local function fx_name(tr, fx)
  if r.TrackFX_GetNamedConfigParm then
    local ok, n = r.TrackFX_GetNamedConfigParm(tr, fx, "fx_name")
    if ok and n and n ~= "" then return n end
  end
  local _, n = r.TrackFX_GetFXName(tr, fx, "")
  return n or ""
end
M.fx_name = fx_name

function M.is_tracker(tr, fx)
  return fx_name(tr, fx):find(M.FX_MATCH, 1, true) ~= nil
end

-- the first MAX Tracker on a track: fx index (input FX as 0x1000000 + i) or nil
function M.find_tracker(tr)
  if not tr then return nil end
  for i = 0, r.TrackFX_GetCount(tr) - 1 do
    if M.is_tracker(tr, i) then return i end
  end
  if r.TrackFX_GetRecCount then
    for i = 0, r.TrackFX_GetRecCount(tr) - 1 do
      if M.is_tracker(tr, REC_FX + i) then return REC_FX + i end
    end
  end
  return nil
end

-- every MAX Tracker in the project: { { track, fx, id } }
function M.all_trackers()
  local out = {}
  for t = 0, r.CountTracks(0) - 1 do
    local tr = r.GetTrack(0, t)
    local fx = M.find_tracker(tr)
    if fx then out[#out + 1] = { track = tr, fx = fx, id = M.bridge_id(tr, fx) } end
  end
  return out
end

-- the tracker to work with: on the first selected track, else the only one in the project
function M.current()
  local tr = r.GetSelectedTrack(0, 0)
  local fx = M.find_tracker(tr)
  if fx then return tr, fx end
  local all = M.all_trackers()
  if #all == 1 then return all[1].track, all[1].fx end
  return nil, nil
end

function M.param_by_name(tr, fx, name)
  local want = name:lower()
  for p = 0, r.TrackFX_GetNumParams(tr, fx) - 1 do
    local _, n = r.TrackFX_GetParamName(tr, fx, p, "")
    if n and n:lower() == want then return p end
  end
  return nil
end

-- "MT-123456" from the tracker's BRIDGE ID parameter
function M.bridge_id(tr, fx)
  local p = M.param_by_name(tr, fx, "BRIDGE ID")
  if not p then return nil end
  local _, s = r.TrackFX_GetFormattedParamValue(tr, fx, p, "")
  local id = s and s:match("MT%-%d+")
  return id
end

---------------------------------------------------------------- talking to the plug-in
function M.read_state(id)
  if not id then return nil end
  local s = M.read_file(M.bridge_folder() .. M.SEP .. id .. ".json")
  if not s then return nil end
  return (json.decode(s))
end

-- send commands; merges with commands still waiting in the file
function M.send(id, commands)
  if not id then return nil, "No BRIDGE ID: is this MAX Tracker 1.2 or newer?" end
  local folder = M.bridge_folder()
  r.RecursiveCreateDirectory(folder, 0)
  local path = folder .. M.SEP .. id .. ".cmd.json"
  local list = json.array({})
  local old = M.read_file(path)
  if old then
    local o = json.decode(old)
    if type(o) == "table" then
      if o.commands then for _, c in ipairs(o.commands) do list[#list + 1] = c end
      elseif o.cmd then list[#list + 1] = o end
    end
  end
  for _, c in ipairs(commands.cmd and { commands } or commands) do list[#list + 1] = c end
  local seq = math.floor(r.time_precise() * 1000) % 1000000000
  local tmp = path .. ".tmp"
  if not M.write_file(tmp, json.encode({ seq = seq, commands = list })) then return nil, "Couldn't write " .. tmp end
  os.remove(path)
  if not os.rename(tmp, path) then return nil, "Couldn't write " .. path end
  return seq
end

-- send, then call done(state or nil, message) once the plug-in has applied it (or after timeout seconds)
function M.send_and_wait(id, commands, done, timeout)
  local seq, e = M.send(id, commands)
  if not seq then if done then done(nil, e) end return end
  local t0 = r.time_precise()
  local function poll()
    local st = M.read_state(id)
    local lc = st and st.lastCommand
    if lc and lc.seq == seq then
      if done then done(st, lc.message or "") end
      return
    end
    if r.time_precise() - t0 > (timeout or 4) then
      if done then done(nil, "MAX Tracker didn't answer. Is REAPER's audio running and the plug-in loaded?") end
      return
    end
    r.defer(poll)
  end
  r.defer(poll)
end

---------------------------------------------------------------- CC numbers
-- the same free CCs the plug-in hands out (song.cpp extFreeCcs): skips
-- bank, mod, breath, foot, data, volume, balance, pan, expression, LSBs,
-- pedals, NRPN/RPN and channel-mode messages
function M.free_ccs()
  local skip = { [0] = 1, [1] = 1, [2] = 1, [4] = 1, [6] = 1, [7] = 1, [8] = 1, [10] = 1, [11] = 1 }
  local out = {}
  for cc = 3, 119 do
    local bad = skip[cc] or (cc >= 32 and cc <= 63) or (cc >= 64 and cc <= 69) or (cc >= 96 and cc <= 101)
    if not bad then out[#out + 1] = cc end
  end
  return out
end

---------------------------------------------------------------- picking a plug-in's parameters
local GENERIC = { bypass = 1, wet = 1, delta = 1, ["midi cc"] = 1 }
local function generic(name)
  local n = name:lower()
  if GENERIC[n] then return true end
  if n:match("^midi cc") or n:match("^cc ?%d+") or n:match("^#?%d+$") or n == "" then return true end
  if n:match("^reserved") or n:match("^unused") or n:match("^param ?%d+$") then return true end
  return false
end

-- the parameters worth linking: { { index, name } }; filter = nil, or a
-- comma list of words (a parameter matches if its name holds any of them)
function M.pick_params(tr, fx, filter, max_n)
  local words = {}
  for w in (filter or ""):gmatch("[^,]+") do
    w = w:gsub("^%s+", ""):gsub("%s+$", ""):lower()
    if w ~= "" then words[#words + 1] = w end
  end
  local out = {}
  for p = 0, r.TrackFX_GetNumParams(tr, fx) - 1 do
    local _, n = r.TrackFX_GetParamName(tr, fx, p, "")
    n = n or ""
    local ok = not generic(n)
    if ok and #words > 0 then
      ok = false
      for _, w in ipairs(words) do if n:lower():find(w, 1, true) then ok = true break end end
    end
    if ok then out[#out + 1] = { index = p, name = n } end
    if #out >= (max_n or M.MAX_LINKS) then break end
  end
  return out
end

---------------------------------------------------------------- parameter links
-- links an FX parameter to a MIDI CC (REAPER 7: Parameter modulation > Link
-- from MIDI). chan 0 = any channel; MAX Tracker's CCs then set the knob.
function M.link_param(tr, fx, param, cc, chan)
  if not r.TrackFX_SetNamedConfigParm then return false end
  local k = "param." .. param .. "."
  local set = function(key, v) return r.TrackFX_SetNamedConfigParm(tr, fx, k .. key, tostring(v)) end
  set("mod.active", 1)
  set("mod.baseline", 0)
  set("plink.active", 1)
  set("plink.effect", -100)      -- -100 = MIDI
  set("plink.param", -1)
  set("plink.midi_bus", 0)
  set("plink.midi_chan", chan or 0)
  set("plink.midi_msg", 176)     -- 0xB0: control change
  set("plink.midi_msg2", cc)
  set("plink.scale", 1)
  set("plink.offset", 0)
  return true
end

function M.unlink_param(tr, fx, param)
  if not r.TrackFX_SetNamedConfigParm then return false end
  local k = "param." .. param .. "."
  r.TrackFX_SetNamedConfigParm(tr, fx, k .. "plink.active", "0")
  r.TrackFX_SetNamedConfigParm(tr, fx, k .. "mod.active", "0")
  return true
end

-- builds the "external" block for a tracker track that drives plug-in fx on
-- track tr: linked params with CC numbers, and links them in REAPER.
-- Returns external, linked count.
function M.external_for(tr, fx, opts)
  opts = opts or {}
  local name = fx_name(tr, fx)
  local short = name:gsub("^%w+i?:%s*", ""):gsub("%s*%(.-%)%s*$", "")
  local ext = { enabled = true, fxName = short:sub(1, 32), params = json.array({}) }
  if opts.preset then ext.preset = opts.preset
  elseif r.TrackFX_GetPreset then
    local _, pn = r.TrackFX_GetPreset(tr, fx, "")
    if pn and pn ~= "" then ext.preset = pn end
  end
  local n = 0
  if opts.link ~= false then
    local ccs = M.free_ccs()
    local picked = M.pick_params(tr, fx, opts.filter, opts.max or M.MAX_LINKS)
    for i, p in ipairs(picked) do
      local cc = ccs[i]
      if not cc then break end
      ext.params[#ext.params + 1] = { name = p.name:sub(1, 24), kind = "CC", number = cc, fxParam = p.index }
      if M.link_param(tr, fx, p.index, cc, 0) then n = n + 1 end
    end
  end
  return ext, n
end

---------------------------------------------------------------- tracks and routing
local function track_name(tr)
  local _, nm = r.GetSetMediaTrackInfo_String(tr, "P_NAME", "", false)
  return nm
end
M.track_name = track_name

local function set_name(tr, s) r.GetSetMediaTrackInfo_String(tr, "P_NAME", s, true) end

-- a new track right after `after` (or at the end); returns it
function M.new_track_after(after, name)
  local idx = after and math.floor(r.GetMediaTrackInfo_Value(after, "IP_TRACKNUMBER")) or r.CountTracks(0)
  r.InsertTrackAtIndex(idx, true)
  local tr = r.GetTrack(0, idx)
  if name then set_name(tr, name) end
  return tr
end

-- the tracker first on the track (before the instrument), returns its fx index
function M.insert_tracker(tr)
  local fx = M.find_tracker(tr)
  if fx then return fx, false end
  fx = r.TrackFX_AddByName(tr, M.FX_MATCH, false, -1000)   -- -1000 = first in the chain
  if fx < 0 then return nil end
  return fx, true
end

-- the tracker's track takes MIDI from your keyboard (so you can play into it)
function M.arm_for_keys(tr)
  r.SetMediaTrackInfo_Value(tr, "I_RECINPUT", 4096 + (63 << 5))   -- all MIDI inputs, all channels
  r.SetMediaTrackInfo_Value(tr, "I_RECMON", 1)
  r.SetMediaTrackInfo_Value(tr, "I_RECARM", 1)
end

-- an existing send from src to dest, or nil
local function find_send(src, dest)
  for i = 0, r.GetTrackNumSends(src, 0) - 1 do
    if r.GetTrackSendInfo_Value(src, 0, i, "P_DESTTRACK") == dest then return i end
  end
  return nil
end

-- MIDI channel ch (1-16) of the tracker to dest, arriving there on channel 1
-- (so any instrument plays it, and the parameter links listen on any channel)
function M.midi_send(src, dest, ch)
  local i = find_send(src, dest) or r.CreateTrackSend(src, dest)
  r.SetTrackSendInfo_Value(src, 0, i, "I_SRCCHAN", -1)               -- no audio
  r.SetTrackSendInfo_Value(src, 0, i, "I_MIDIFLAGS", (ch & 31) | (1 << 5))
  return i
end

-- the tracker's own output for track t (1-based: pins 3+2(t-1)) to dest's 1/2
function M.audio_send(src, dest, t)
  local need = 2 + 2 * t
  if r.GetMediaTrackInfo_Value(src, "I_NCHAN") < need then
    r.SetMediaTrackInfo_Value(src, "I_NCHAN", math.min(64, need + need % 2))
  end
  local i = find_send(src, dest) or r.CreateTrackSend(src, dest)
  r.SetTrackSendInfo_Value(src, 0, i, "I_SRCCHAN", 2 * t)            -- stereo pair from channel 2t (0-based)
  r.SetTrackSendInfo_Value(src, 0, i, "I_DSTCHAN", 0)
  r.SetTrackSendInfo_Value(src, 0, i, "I_MIDIFLAGS", 31)              -- no MIDI
  return i
end

---------------------------------------------------------------- Control Hub patches
-- the Control Hub's plug-in library, when it's installed next to us
function M.hub_plugins()
  local base = dir:gsub("[/\\]MAXTracker[/\\]?$", "")
  local path = base .. M.SEP .. "ControlHub" .. M.SEP .. "ControlHub_plugins.lua"
  if not exists(path) then return nil end
  local ok, PL = pcall(dofile, path)
  return ok and PL or nil
end

-- a Control Hub patch: "<plugin folder>/<patch name>" or a full .RfxChain path
function M.patch_path(spec)
  if not spec or spec == "" then return nil end
  if exists(spec) then return spec end
  local root = r.GetResourcePath() .. M.SEP .. "FXChains" .. M.SEP .. "Control Hub Patches"
  local plug, name = spec:match("^(.-)[/\\](.+)$")
  if not plug then return nil end
  if not name:lower():match("%.rfxchain$") then name = name .. ".RfxChain" end
  local p = root .. M.SEP .. plug .. M.SEP .. name
  return exists(p) and p or nil
end

-- loads the instrument for a routed track: a Control Hub patch, else a
-- plug-in by name (with a preset name, if given). Returns fx index or nil, why.
function M.load_instrument(tr, t)
  if t.patch and t.patch ~= "" then
    local path = M.patch_path(t.patch)
    local PL = M.hub_plugins()
    if path and PL and PL.apply_patch then
      local fx, e = PL.apply_patch(tr, path, nil)
      if fx then return fx end
      return nil, e
    end
    if not path then return nil, "No Control Hub patch \"" .. t.patch .. "\"." end
    -- without the hub, an FX chain file loads the same way
    local fx = r.TrackFX_AddByName(tr, path, false, -1)
    if fx >= 0 then return fx end
    return nil, "Couldn't load the patch \"" .. t.patch .. "\"."
  end
  if t.plugin and t.plugin ~= "" then
    local fx = r.TrackFX_AddByName(tr, t.plugin, false, -1)
    if fx < 0 then return nil, "Couldn't find the plug-in \"" .. t.plugin .. "\"." end
    if t.preset and t.preset ~= "" and r.TrackFX_SetPreset then r.TrackFX_SetPreset(tr, fx, t.preset) end
    return fx
  end
  return nil
end

-- the first instrument on a track (or the first plug-in that isn't the tracker)
function M.instrument_on(tr, after_fx)
  local start = after_fx and (after_fx < REC_FX) and after_fx + 1 or 0
  for i = start, r.TrackFX_GetCount(tr) - 1 do
    if not M.is_tracker(tr, i) then
      local n = fx_name(tr, i)
      if n:match("^%w+i:") or n:match("^VSTi") or n:match("^AUi") then return i end
    end
  end
  for i = start, r.TrackFX_GetCount(tr) - 1 do
    if not M.is_tracker(tr, i) then return i end
  end
  return nil
end

---------------------------------------------------------------- the jobs
-- One-track tracker: MAX Tracker first on tr, driving the instrument after
-- it. opts: link (true), filter, steps (16), keep (keep the song), mode.
function M.setup_single(tr, opts, done)
  opts = opts or {}
  r.Undo_BeginBlock()
  local fx, added = M.insert_tracker(tr)
  if not fx then
    r.Undo_EndBlock("MAX Tracker: 1-track tracker", -1)
    if done then done(false, "Couldn't add MAX Tracker. Is it installed and scanned (Options > Preferences > Plug-ins > VST)?") end
    return
  end
  local inst = M.instrument_on(tr, fx)
  local ext, linked = { enabled = true, params = json.array({}) }, 0
  if inst then ext, linked = M.external_for(tr, inst, opts) end
  if not inst and opts.plugin then
    local nfx = M.load_instrument(tr, opts)
    if nfx then ext, linked = M.external_for(tr, nfx, opts) end
  end
  M.arm_for_keys(tr)
  r.Undo_EndBlock("MAX Tracker: 1-track tracker", -1)
  local id = M.bridge_id(tr, fx)
  local cmds = {
    { cmd = "layout", layout = "single", tracks = 1, external = true, keep = opts.keep or false, steps = opts.steps or 16, mode = opts.mode or "MIDI OUT" },
    { cmd = "track", track = 1, name = (track_name(tr) ~= "" and track_name(tr) or (ext.fxName or "MIDI")):sub(1, 32):upper(),
      midiChannel = 1, external = ext, lanesForParams = true },
  }
  -- 1.3: every plug-in after the tracker with its real parameters, for the lane menus
  cmds[#cmds + 1] = (M.catalog_command(tr, fx, nil))
  -- a fresh plug-in needs a moment before its bridge runs
  local function go()
    M.send_and_wait(id or M.bridge_id(tr, fx), cmds, function(st, m)
      if done then done(st ~= nil, st and string.format("1-track tracker on \"%s\"%s.", track_name(tr), inst and (": " .. linked .. " parameters of " .. (ext.fxName or "the instrument") .. " linked") or "") or m) end
    end, added and 6 or 4)
  end
  go()
end

-- Multi-track: the tracker on `hub` sends each of its tracks to its own
-- REAPER track. routes = { { name, channel, plugin | patch, preset, audio
-- (true = MAX synth audio from the tracker's own output instead of MIDI),
-- max = { engine, preset }, filter, link, dest (an existing track) } }.
function M.setup_multi(hub, routes, opts, done)
  opts = opts or {}
  r.Undo_BeginBlock()
  r.PreventUIRefresh(1)
  local fx, added = M.insert_tracker(hub)
  if not fx then
    r.PreventUIRefresh(-1)
    r.Undo_EndBlock("MAX Tracker: multi-track routing", -1)
    if done then done(false, "Couldn't add MAX Tracker. Is it installed and scanned?") end
    return
  end
  if track_name(hub) == "" then set_name(hub, "MAX TRACKER") end
  M.arm_for_keys(hub)
  local n = math.min(#routes, M.MAX_TRACKS)
  local tracks_cmd = json.array({})
  local problems = {}
  local last = hub
  -- keep the routed tracks in a folder under the tracker
  local make_folder = opts.folder ~= false and not routes[1].dest
  for i = 1, n do
    local rt = routes[i]
    local ch = rt.channel or i
    local dest = rt.dest
    if not dest then
      dest = M.new_track_after(last, rt.name or ("MT " .. i))
      last = dest
    end
    local tcmd = { name = (rt.name or ("TRACK " .. i)):sub(1, 32):upper(), midiChannel = ch }
    if rt.audio then
      -- a MAX synth: its sound comes out of the tracker's own output pair
      M.audio_send(hub, dest, i)
      tcmd.ownOutput = true
      tcmd.external = { enabled = false }
      if rt.max then tcmd.engine, tcmd.preset = rt.max.engine, rt.max.preset end
      r.SetMediaTrackInfo_Value(dest, "B_MAINSEND", 1)
    else
      M.midi_send(hub, dest, ch)
      local ifx = M.instrument_on(dest)
      if not ifx then
        local e
        ifx, e = M.load_instrument(dest, rt)
        if e then problems[#problems + 1] = (rt.name or ("Track " .. i)) .. ": " .. e end
      end
      if ifx then
        local ext = M.external_for(dest, ifx, rt)
        tcmd.external = ext
        tcmd.lanesForParams = true
      else
        tcmd.external = { enabled = true }
      end
    end
    tracks_cmd[#tracks_cmd + 1] = tcmd
  end
  if make_folder and n > 0 then
    r.SetMediaTrackInfo_Value(hub, "I_FOLDERDEPTH", 1)
    r.SetMediaTrackInfo_Value(last, "I_FOLDERDEPTH", r.GetMediaTrackInfo_Value(last, "I_FOLDERDEPTH") - 1)
  end
  -- the tracker track's own audio is only the MAX synths on the main pair
  r.PreventUIRefresh(-1)
  r.TrackList_AdjustWindows(false)
  r.Undo_EndBlock("MAX Tracker: multi-track routing", -1)
  local cmds = {
    { cmd = "layout", layout = "multi", tracks = n, external = true, keep = opts.keep or false, steps = opts.steps or 16, mode = opts.mode or "MIDI OUT" },
    { cmd = "tracks", tracks = tracks_cmd },
  }
  if opts.bpm then cmds[#cmds + 1] = { cmd = "tempo", bpm = opts.bpm } end
  M.send_and_wait(M.bridge_id(hub, fx), cmds, function(st, m)
    local s = st and string.format("Tracker routed to %d tracks.", n) or m
    if #problems > 0 then s = s .. "\n\n" .. table.concat(problems, "\n") end
    if done then done(st ~= nil, s) end
  end, added and 6 or 4)
end

-- route to the selected tracks (other than the tracker's): channel 1.. in order
function M.routes_from_selected(hub)
  local routes = {}
  for i = 0, r.CountSelectedTracks(0) - 1 do
    local tr = r.GetSelectedTrack(0, i)
    if tr ~= hub then
      local nm = track_name(tr)
      routes[#routes + 1] = { dest = tr, name = nm ~= "" and nm or ("TRACK " .. (#routes + 1)) }
    end
  end
  return routes
end

---------------------------------------------------------------- layouts (Control Hub presets)
-- A layout file: { format = "maxtracker-layout", name, layout = "single" |
-- "multi", steps, mode, bpm, tracks = { route, ... } } (a route as above,
-- with "plugin", "patch", "preset", "audio", "max", "filter").
function M.read_layout(path)
  local s = M.read_file(path)
  if not s then return nil, "Couldn't read " .. path end
  local L, e = json.decode(s)
  if type(L) ~= "table" then return nil, "Not a layout file: " .. tostring(e) end
  if L.format ~= "maxtracker-layout" then return nil, "Not a MAX Tracker layout (format should be \"maxtracker-layout\")." end
  return L
end

local function list_json(folder, out, tag)
  local i = 0
  while true do
    local f = r.EnumerateFiles(folder, i)
    if not f then break end
    if f:lower():match("%.json$") then
      local L = M.read_layout(folder .. M.SEP .. f)
      if L then out[#out + 1] = { name = L.name or f:gsub("%.json$", ""), path = folder .. M.SEP .. f, layout = L, factory = tag } end
    end
    i = i + 1
  end
end

-- factory layouts (in this pack's Layouts folder), then yours
function M.layouts()
  local out = {}
  list_json(dir .. "Layouts", out, true)
  list_json(M.layouts_folder(), out, false)
  return out
end

function M.apply_layout(L, done)
  local tr = r.GetSelectedTrack(0, 0)
  if not tr then
    tr = M.new_track_after(nil, "MAX TRACKER")
  end
  if (L.layout or "multi") == "single" then
    local t = (L.tracks and L.tracks[1]) or {}
    t.steps, t.mode, t.keep = L.steps, L.mode, false
    M.setup_single(tr, t, done)
  else
    local routes = {}
    for _, t in ipairs(L.tracks or {}) do routes[#routes + 1] = t end
    if #routes == 0 then for i = 1, 4 do routes[i] = { name = "TRACK " .. i } end end
    M.setup_multi(tr, routes, { steps = L.steps, mode = L.mode, bpm = L.bpm }, done)
  end
end

-- saves the current routing of the tracker on `hub` as a layout file
function M.save_layout(hub, name)
  local fx = M.find_tracker(hub)
  if not fx then return nil, "No MAX Tracker on that track." end
  local st = M.read_state(M.bridge_id(hub, fx))
  local L = { format = "maxtracker-layout", version = 1, name = name, layout = "multi", tracks = json.array({}) }
  if st then L.mode, L.bpm = st.mode, st.bpm end
  -- the tracks the hub sends to, in send order
  for i = 0, r.GetTrackNumSends(hub, 0) - 1 do
    local dest = r.GetTrackSendInfo_Value(hub, 0, i, "P_DESTTRACK")
    local flags = math.floor(r.GetTrackSendInfo_Value(hub, 0, i, "I_MIDIFLAGS"))
    local src = math.floor(r.GetTrackSendInfo_Value(hub, 0, i, "I_SRCCHAN"))
    local t = { name = track_name(dest) }
    if r.GetMediaTrackInfo_Value(dest, "I_RECMODE") == 4 and track_name(dest):match("^PRINT") then
      t = nil   -- a print track, not part of the layout
    elseif src >= 2 and flags == 31 then
      t.audio = true
      local tt = st and st.tracks and st.tracks[src // 2]
      if tt then t.max = { engine = tt.engine, preset = tt.preset } end
    else
      t.channel = flags & 31
      local ifx = M.instrument_on(dest)
      if ifx then
        t.plugin = fx_name(dest, ifx)
        local _, pn = r.TrackFX_GetPreset(dest, ifx, "")
        if pn and pn ~= "" then t.preset = pn end
      end
    end
    if t then L.tracks[#L.tracks + 1] = t end
  end
  if #L.tracks == 0 then
    L.layout = "single"
    local ifx = M.instrument_on(hub, fx)
    if ifx then L.tracks[1] = { plugin = fx_name(hub, ifx) } end
  end
  r.RecursiveCreateDirectory(M.layouts_folder(), 0)
  local safe = name:gsub('[\\/:*?"<>|]', "_")
  local path = M.layouts_folder() .. M.SEP .. safe .. ".json"
  if not M.write_file(path, json.encode(L)) then return nil, "Couldn't write " .. path end
  return path
end

---------------------------------------------------------------- printing MIDI
-- records what the tracker plays as MIDI items: on the tracker's own track
-- (1 track, or every channel at once), or one print track per routed track
function M.print_setup(hub, per_track)
  local fx = M.find_tracker(hub)
  if not fx then return nil, "No MAX Tracker on that track." end
  r.Undo_BeginBlock()
  local armed = 0
  if not per_track then
    r.SetMediaTrackInfo_Value(hub, "I_RECMODE", 4)       -- record: MIDI output
    r.SetMediaTrackInfo_Value(hub, "I_RECARM", 1)
    armed = 1
  else
    local st = M.read_state(M.bridge_id(hub, fx))
    local last = hub
    for i = 0, r.GetTrackNumSends(hub, 0) - 1 do
      local dest = r.GetTrackSendInfo_Value(hub, 0, i, "P_DESTTRACK")
      last = dest
    end
    local n = st and st.tracks and #st.tracks or 0
    for t = 1, n do
      local tt = st.tracks[t]
      local ch = tt.midiChannel or t
      local pr = M.new_track_after(last, "PRINT " .. (tt.name or t))
      last = pr
      local s = r.CreateTrackSend(hub, pr)
      r.SetTrackSendInfo_Value(hub, 0, s, "I_SRCCHAN", -1)
      r.SetTrackSendInfo_Value(hub, 0, s, "I_MIDIFLAGS", ch & 31)   -- keep the channel
      r.SetMediaTrackInfo_Value(pr, "B_MAINSEND", 0)
      r.SetMediaTrackInfo_Value(pr, "I_RECINPUT", -1)
      r.SetMediaTrackInfo_Value(pr, "I_RECMODE", 4)
      r.SetMediaTrackInfo_Value(pr, "I_RECARM", 1)
      armed = armed + 1
    end
  end
  r.Undo_EndBlock("MAX Tracker: print MIDI", -1)
  return armed
end

-- "MIDI OUT" makes every track send MIDI (so prints have all of them)
function M.set_mode(hub, mode)
  local fx = M.find_tracker(hub)
  if not fx then return nil, "No MAX Tracker on that track." end
  return M.send(M.bridge_id(hub, fx), { cmd = "mode", mode = mode })
end

---------------------------------------------------------------- Automation Lab
-- the Automation Lab pack next to us, or nil
function M.automation_lab()
  local base = dir:gsub("[/\\]MAXTracker[/\\]?$", "")
  local folder = base .. M.SEP .. "AutomationLab" .. M.SEP
  if not exists(folder .. "AutomationLab_engine.lua") then return nil end
  local ok, E = pcall(dofile, folder .. "AutomationLab_engine.lua")
  if not ok then return nil end
  local okd, D = pcall(dofile, folder .. "AutomationLab_db.lua")
  return { E = E, D = okd and D or nil }
end

-- Automation Lab points { {q, v} } -> a curve command for a tracker lane
function M.curve_command(points, track, lane_or_param, opts)
  opts = opts or {}
  local pts = json.array({})
  local step = math.max(1, math.ceil(#points / 1500))       -- keep files small
  for i = 1, #points, step do
    local p = points[i]
    pts[#pts + 1] = json.array({ math.floor(p[1] * 10000 + 0.5) / 10000, math.floor(p[2] * 10000 + 0.5) / 10000 })
  end
  if step > 1 and points[#points] then
    local p = points[#points]
    pts[#pts + 1] = json.array({ p[1], p[2] })
  end
  local c = { cmd = "curve", track = track, units = "qn", points = pts, loop = opts.loop ~= false }
  if type(lane_or_param) == "number" then c.lane = lane_or_param else c.param = lane_or_param end
  if opts.pattern then c.pattern = opts.pattern end
  return c
end

---------------------------------------------------------------- the bridge service (1.3)
-- The plug-in can't see the plug-ins after it, so REAPER tells it: for each
-- tracker track, the plug-ins its MIDI reaches (after the tracker on its own
-- track, and on the tracks its MIDI channel is sent to), each with its real
-- parameter list ("fxCatalog" command). The plug-in lists them in its lane
-- menus; when you pick one, the plug-in gives it a CC and writes
-- { fxParam, fxGuid, number } into its state file, and the service links that
-- parameter to that CC (REAPER parameter link). The service runs while the
-- Control Hub is open (its MAX Tracker page calls M.service_tick), or on its
-- own with the "MAX Tracker - Bridge service" action.

M.CATALOG_MAX_PARAMS = 1024   -- parameters listed per plug-in

local function fx_guid(tr, fx)
  if r.TrackFX_GetFXGUID then return r.TrackFX_GetFXGUID(tr, fx) or "" end
  return ""
end
M.fx_guid = fx_guid

-- the source channel of a MIDI send (0 = all, 1-16, nil = no MIDI)
local function send_src_channel(tr, i)
  local f = math.floor(r.GetTrackSendInfo_Value(tr, 0, i, "I_MIDIFLAGS") or 0)
  local src = f & 31
  if src == 31 then return nil end
  return src
end

-- every plug-in tracker track `t` (1-based, MIDI channel ch) reaches:
-- { { track = tr, fx = i, where = name } }
function M.reachable_fx(hub, tracker_fx, t, ch, ntracks)
  local out = {}
  if not hub then return out end
  -- after the tracker on its own track (input FX: the whole chain)
  local start = (tracker_fx and tracker_fx < 0x1000000) and tracker_fx + 1 or 0
  for i = start, r.TrackFX_GetCount(hub) - 1 do
    if not M.is_tracker(hub, i) then out[#out + 1] = { track = hub, fx = i, where = track_name(hub), hub = true } end
  end
  -- the tracks this channel is sent to
  for i = 0, r.GetTrackNumSends(hub, 0) - 1 do
    local src = send_src_channel(hub, i)
    if src and (src == 0 or src == ch) then
      local dest = r.GetTrackSendInfo_Value(hub, 0, i, "P_DESTTRACK")
      if dest and dest ~= 0 then
        for k = 0, r.TrackFX_GetCount(dest) - 1 do
          if not M.is_tracker(dest, k) then out[#out + 1] = { track = dest, fx = k, where = track_name(dest) } end
        end
      end
    end
  end
  return out
end

-- one plug-in's real parameters: json array of [index, name] (generic slots left out)
function M.param_list(tr, fx)
  local list = json.array({})
  for p = 0, r.TrackFX_GetNumParams(tr, fx) - 1 do
    local _, n = r.TrackFX_GetParamName(tr, fx, p, "")
    n = n or ""
    if not generic(n) then list[#list + 1] = json.array({ p, n:sub(1, 48) }) end
    if #list >= M.CATALOG_MAX_PARAMS then break end
  end
  return list
end

-- the fxCatalog command for the tracker on `hub`, given its state's tracks
-- (or a guess: one track on channel 1). Returns cmd, signature.
function M.catalog_command(hub, tracker_fx, state)
  local tracks = (state and state.tracks and #state.tracks > 0) and state.tracks or { { track = 1, midiChannel = 1 } }
  local cmd = { cmd = "fxCatalog", tracks = json.array({}) }
  local sig = {}
  for _, t in ipairs(tracks) do
    local list = json.array({})
    for _, e in ipairs(M.reachable_fx(hub, tracker_fx, t.track, t.midiChannel or t.track, #tracks)) do
      local g = fx_guid(e.track, e.fx)
      local params = M.param_list(e.track, e.fx)
      local name = fx_name(e.track, e.fx)
      list[#list + 1] = { name = name:sub(1, 64), guid = g, where = e.where, params = params }
      sig[#sig + 1] = t.track .. ":" .. g .. ":" .. name .. ":" .. #params
    end
    cmd.tracks[#cmd.tracks + 1] = { track = t.track, fx = list }
  end
  return cmd, table.concat(sig, "|")
end

-- the plug-in (track, fx index) with this GUID, searched where the tracker's MIDI goes first
function M.fx_by_guid(guid, near)
  if not guid or guid == "" then return nil end
  for _, e in ipairs(near or {}) do
    if fx_guid(e.track, e.fx) == guid then return e.track, e.fx, e end
  end
  for t = 0, r.CountTracks(0) - 1 do
    local tr = r.GetTrack(0, t)
    for i = 0, r.TrackFX_GetCount(tr) - 1 do
      if fx_guid(tr, i) == guid then return tr, i end
    end
  end
  return nil
end

-- is parameter p of (tr, fx) linked to this CC already?
function M.is_linked(tr, fx, p, cc)
  local k = "param." .. p .. ".plink."
  local _, act = r.TrackFX_GetNamedConfigParm(tr, fx, k .. "active")
  local _, eff = r.TrackFX_GetNamedConfigParm(tr, fx, k .. "effect")
  local _, msg2 = r.TrackFX_GetNamedConfigParm(tr, fx, k .. "midi_msg2")
  return act == "1" and tonumber(eff) == -100 and tonumber(msg2) == cc
end

-- links every parameter the tracker picked from a plug-in's list to its CC.
-- Returns how many links it made.
function M.reconcile_links(hub, tracker_fx, state)
  if not state or not state.tracks then return 0 end
  local made = 0
  local multi = #state.tracks > 1
  for _, t in ipairs(state.tracks) do
    local ext = t.external
    if ext and ext.params then
      local near = M.reachable_fx(hub, tracker_fx, t.track, t.midiChannel or t.track, #state.tracks)
      for _, p in ipairs(ext.params) do
        if p.fxGuid and p.fxGuid ~= "" and p.fxParam and p.fxParam >= 0 and (p.kind or "CC") == "CC" and p.number then
          local tr, fx, e = M.fx_by_guid(p.fxGuid, near)
          if tr and not M.is_linked(tr, fx, p.fxParam, p.number) then
            -- on the tracker's own track several tracker tracks share the chain: listen to this track's channel only
            local chan = (multi and e and e.hub) and (t.midiChannel or t.track) or 0
            if M.link_param(tr, fx, p.fxParam, p.number, chan) then made = made + 1 end
          end
        end
      end
    end
  end
  return made
end

M._sig = M._sig or {}
M._last_tick = M._last_tick or 0
-- one pass over every tracker in the project: catalogues when they changed or
-- were asked for, then the links. Cheap enough to call a few times a second.
function M.service_tick(force)
  local now = r.time_precise()
  if not force and now - M._last_tick < 0.5 then return end
  M._last_tick = now
  local did = { catalogs = 0, links = 0, trackers = 0 }
  for _, e in ipairs(M.all_trackers()) do
    if e.id then
      did.trackers = did.trackers + 1
      local st = M.read_state(e.id)
      if st then
        local cmd, sig = M.catalog_command(e.track, e.fx, st)
        if st.wantCatalog or M._sig[e.id] ~= sig then
          if M.send(e.id, { cmd }) then
            M._sig[e.id] = sig
            did.catalogs = did.catalogs + 1
          end
        end
        did.links = did.links + M.reconcile_links(e.track, e.fx, st)
      end
    end
  end
  return did
end

return M
