-- MAX Tracker's Control Hub page (same shape as the pages in
-- ControlHub_pages.lua). The hub adds it with:
--
--   local mt = dofile(<Scripts>/MAXTracker/MAXTracker_page.lua)
--   list[#list + 1] = mt()            -- in P.new, next to step_record()
--
-- Keys run this pack's own actions (so toolbar buttons and shortcuts stay
-- the same); the layout keys and "1-track" key call MAXTracker_lib.lua
-- directly. The status shows the tracker on the selected track: its
-- BRIDGE ID, mode and what each of its tracks plays.
return function()
  local pg = { id = "page:MAXTracker", folder = "MAXTracker", lib = "MAXTracker_lib.lua",
    title = "MAX Tracker",
    about = "Put MAX Tracker on one track to program the plug-in after it, or route it to many tracks. Layouts build the tracks, plug-ins and links in one go." }

  local function f(l, file) return { l = l, f = file } end

  local function with_lib(K, fn)
    local MT = K.lib(pg)
    if not MT then K.say("MAX Tracker pack not found (Scripts/MAXTracker).") return end
    fn(MT)
  end

  pg.build = function(K)
    local groups = {
      { name = "Set up", items = {
        { l = "1-track tracker", fn = function()
          with_lib(K, function(MT)
            local tr = reaper.GetSelectedTrack(0, 0)
            if not tr then K.say("Select the track with your instrument first.") return end
            MT.setup_single(tr, {}, function(_, m) K.say(m) end)
          end)
        end },
        f("Multi-track...", "Route to new tracks (multi-track)"),
        f("Route to selected", "Route to selected tracks"),
        f("Link parameters", "Link next plug-in parameters"),
        { l = "Read plug-in params", d = "Send every plug-in's parameter list to the tracker's lane menus now", fn = function()
          with_lib(K, function(MT)
            local d = MT.service_tick(true)
            K.say(d and string.format("Parameter lists sent to %d tracker(s), %d new links.", d.catalogs, d.links) or "No MAX Tracker in the project.")
          end)
        end },
        f("Bridge service", "Bridge service"),
      } },
      { name = "Print", items = {
        f("Arm tracker track", "Print MIDI (arm tracker track)"),
        f("One print per track", "Print MIDI (one track per tracker track)"),
        { l = "Mode: MIDI OUT", fn = function() with_lib(K, function(MT) local tr = MT.current() if tr then MT.set_mode(tr, "MIDI OUT") K.say("MAX Tracker: every track sends MIDI.") end end) end },
        { l = "Mode: SYNTHS", fn = function() with_lib(K, function(MT) local tr = MT.current() if tr then MT.set_mode(tr, "SYNTHS") K.say("MAX Tracker: built-in synths play.") end end) end },
      } },
      { name = "Curves", items = {
        f("Automation Lab curve...", "Send Automation Lab preset to a lane"),
      } },
    }
    -- layouts: factory ones and the ones you saved
    local MT = K.lib(pg)
    if MT then
      local g = { name = "Layouts", items = {} }
      for _, L in ipairs(MT.layouts()) do
        g.items[#g.items + 1] = { l = (L.factory and "" or "* ") .. L.name, d = L.layout.about,
          fn = function() MT.apply_layout(L.layout, function(_, m) K.say(m) end) end }
      end
      g.items[#g.items + 1] = f("Save routing as layout...", "Save routing as layout")
      groups[#groups + 1] = g
    end
    groups[#groups + 1] = { name = "Info", items = { f("Status", "Status") } }
    return groups
  end

  pg.status = function(K)
    local MT = K.lib(pg)
    if not MT then return { "MAX TRACKER PACK MISSING", leds = {} } end
    -- while the hub is open it is the bridge service: plug-in parameter lists and their links (throttled inside)
    pcall(MT.service_tick)
    local tr, fx = MT.current()
    if not tr then return { "NO MAX TRACKER ON THE SELECTED TRACK", leds = { { "BRIDGE", false } } } end
    local id = MT.bridge_id(tr, fx)
    local st = MT.read_state(id)
    local lines = { (id or "NO BRIDGE ID") .. "  " .. (MT.track_name(tr) ~= "" and MT.track_name(tr):upper() or "") }
    if st then
      lines[#lines + 1] = string.format("%s  %d TRACKS  %.0f BPM", st.mode or "?", #(st.tracks or {}), st.bpm or 0)
      local ext = 0
      for _, t in ipairs(st.tracks or {}) do if t.engine == "external" then ext = ext + 1 end end
      lines.leds = { { "BRIDGE", true }, { "MIDI OUT", st.mode == "MIDI OUT" }, { "EXTERNAL", ext > 0 } }
    else
      lines[#lines + 1] = "WAITING FOR THE PLUG-IN (AUDIO RUNNING?)"
      lines.leds = { { "BRIDGE", false } }
    end
    return lines
  end

  -- one row per tracker track: name and what it plays
  pg.visual_h = 64
  pg.visual = function(K, x, y, w, h)
    local MT = K.lib(pg)
    local C = K.C()
    K.lcd_box(x, y, w, h)
    if not MT then return end
    local tr, fx = MT.current()
    local st = tr and MT.read_state(MT.bridge_id(tr, fx))
    K.font("small")
    if not st or not st.tracks then
      K.text_at(x + 8, y + 6, K.fit("SELECT A TRACK WITH MAX TRACKER", w - 16), C.lcd_dim)
      return
    end
    local n = #st.tracks
    local cols = n > 8 and 4 or (n > 4 and 2 or 1)
    local rows = math.ceil(n / cols)
    local cw = (w - 16) / cols
    local rh = math.max(10, (h - 8) / math.max(1, rows))
    for i, t in ipairs(st.tracks) do
      local c = (i - 1) // rows
      local rr = (i - 1) % rows
      local what = t.engine == "external" and ("> " .. ((t.external and t.external.fxName ~= "" and t.external.fxName) or ("CH " .. (t.midiChannel or i))))
        or ((t.engine or "") .. (t.ownOutput and " OUT" or ""))
      K.text_at(x + 8 + c * cw, y + 4 + rr * rh, K.fit(string.format("%02d %s %s", i, (t.name or ""):upper(), what:upper()), cw - 6), C.lcd_text)
    end
  end

  return pg
end
