-- @description MAX Tracker: draws an Automation Lab preset as a curve on a tracker lane (picked by parameter name or lane number)
local dir = debug.getinfo(1, "S").source:match("^@(.*[/\\])") or ""
local MT = dofile(dir .. "MAXTracker_lib.lua")
local r = reaper
local AL = MT.automation_lab()
if not AL or not AL.D then MT.msg("Needs the Automation Lab pack next to this one (Scripts/AutomationLab).") return end
local hub, fx = MT.current()
if not hub then MT.msg("Select a track with MAX Tracker.") return end
local db = AL.D.open()
local ok, csv = r.GetUserInputs("MAX Tracker: Automation Lab curve", 4,
  "Search presets|Tracker track (1-16)|Lane number or parameter name|Length in beats (blank = preset's),separator=|,extrawidth=160", "|1|1|")
if not ok then return end
local q, t, lane, len = csv:match("^(.-)|(.-)|(.-)|(.-)$")
local found = AL.D.list(db, nil, q or "", "Any")
if #found == 0 then MT.msg("No Automation Lab preset matches \"" .. (q or "") .. "\".") return end
local items = {}
for i = 1, math.min(40, #found) do items[i] = (found[i].name or "?"):gsub("[|<>!#]", " ") end
gfx.init("MAX Tracker", 0, 0)
gfx.x, gfx.y = gfx.mouse_x, gfx.mouse_y
local pick = gfx.showmenu(table.concat(items, "|"))
gfx.quit()
if pick < 1 then return end
local params = AL.D.params(found[pick])
local pts = AL.E.render(params, tonumber(len))
local target = tonumber(lane) or lane
local cmd = MT.curve_command(pts, tonumber(t) or 1, target, {})
MT.send_and_wait(MT.bridge_id(hub, fx), { cmd }, function(st, m) MT.msg(st and ("\"" .. found[pick].name .. "\": " .. m) or m) end)
