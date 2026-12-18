-- @description MAX Tracker: pick a layout (factory or yours) and build it: the tracker, its routed tracks, plug-ins / Control Hub patches and links
local dir = debug.getinfo(1, "S").source:match("^@(.*[/\\])") or ""
local MT = dofile(dir .. "MAXTracker_lib.lua")
local r = reaper
local list = MT.layouts()
if #list == 0 then MT.msg("No layouts found in " .. dir .. "Layouts or " .. MT.layouts_folder()) return end
local items = {}
for i, L in ipairs(list) do items[i] = (L.factory and "" or "* ") .. L.name:gsub("[|<>!#]", " ") end
gfx.init("MAX Tracker", 0, 0)
gfx.x, gfx.y = gfx.mouse_x, gfx.mouse_y
local pick = gfx.showmenu(table.concat(items, "|"))
gfx.quit()
if pick < 1 then return end
MT.apply_layout(list[pick].layout, function(done, m) MT.msg(m) end)
