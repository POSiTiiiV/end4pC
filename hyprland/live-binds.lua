-- Tools > Keybinds for a setup whose binds are written in Lua: the page lists what those files bind, and its changes go on top of them.
-- The files themselves are never touched. Two lines in the setup:
--   before the first bind:  end4pC_binds = dofile(os.getenv("HOME") .. "/.config/end4pC/hyprland/live-binds.lua")
--   after the last one:     end4pC_binds.finish()
-- finish() reads the changes (~/.config/hypr/keybind-changes.tsv, written by the page) and writes the list for the page
-- (~/.local/state/end4pC/live-binds.tsv). Lines of both: the bind it was in the files (keys, name), then keys  action  argument  name  flags.
-- Action "=": the one of the files.

local home = os.getenv("HOME")
local here = (debug.getinfo(1, "S").source:match("^@(.*)/[^/]*$")) or (home .. "/.config/end4pC/hyprland")
local actions = dofile(here .. "/bind-actions.lua")
local changesFile = (os.getenv("XDG_CONFIG_HOME") or home .. "/.config") .. "/hypr/keybind-changes.tsv"
local listFile = (os.getenv("XDG_STATE_HOME") or home .. "/.local/state") .. "/end4pC/live-binds.tsv"
local realBind, realUnbind, realSubmap = hl.bind, hl.unbind, hl.define_submap

-- ---- what an action is, for the page (Hyprland itself only says "exec_cmd") ----------------------------------------------------------
local names = setmetatable({}, { __mode = "k" })  -- action -> { kind, argument }
local function watch(tbl, key, describe)
    local make = tbl[key]
    if type(make) ~= "function" then return end
    tbl[key] = function(...)
        local action = make(...)
        local ok, kind, arg = pcall(describe, ...)
        if ok and kind and action ~= nil then names[action] = { kind, tostring(arg or "") } end
        return action
    end
end
local function watchAll(tbl, prefix)
    for key, make in pairs(tbl) do
        if type(make) == "table" then watchAll(make, prefix .. key .. ".")
        else watch(tbl, key, function(a) return "action", prefix .. key .. (type(a) == "string" and " " .. a or "") end) end
    end
end
watchAll(hl.dsp, "")
watch(hl.dsp, "exec_cmd", function(cmd)
    cmd = cmd:match("^if pgrep %-x end4pC >/dev/null; then (.-); else .*; fi$") or cmd  -- (a bind that works with two shells: the part of this one)
    local shell = cmd:match("^%S*/build/end4pC '([^']*)'$") or cmd:match('^%S*/build/end4pC "([^"]*)"$')
    if shell then return "shell", shell end
    return "exec", cmd
end)
local function direction(t) return type(t) == "table" and next(t) == "direction" and next(t, "direction") == nil and t.direction:sub(1, 1) end
watch(hl.dsp, "layout", function(arg) return "layout", arg end)
watch(hl.dsp, "focus", function(t)
    if direction(t) then return "focus_dir", direction(t) end
    if t.workspace then return "workspace", t.workspace end
    return "action", "focus"
end)
if hl.dsp.workspace then watch(hl.dsp.workspace, "toggle_special", function(name) return "special", name end) end
if hl.dsp.window then
    watch(hl.dsp.window, "close", function(t) if t == nil then return "close" end return "action", "window.close" end)
    watch(hl.dsp.window, "drag", function() return "drag" end)
    watch(hl.dsp.window, "resize", function(t) if t == nil then return "resize" end return "action", "window.resize" end)
    watch(hl.dsp.window, "float", function(t) if t and t.action == "toggle" and not t.window then return "float" end return "action", "window.float" end)
    watch(hl.dsp.window, "fullscreen", function(t) if t and t.action == "toggle" and t.mode and not t.window then return "fullscreen", t.mode end return "action", "window.fullscreen" end)
    watch(hl.dsp.window, "move", function(t)
        if direction(t) then return "move_dir", direction(t) end
        if not t.workspace or t.window then return "action", "window.move" end
        if t.follow == false then return tostring(t.workspace):match("^special") and "movespecial" or "movews_silent", t.workspace end
        return t.follow and "movews" or "movews_plain", t.workspace
    end)
end

-- ---- the binds of the files ----------------------------------------------------------------------------------------------------------
local MODS = { SUPER = 1, WIN = 1, LOGO = 1, MOD4 = 1, CTRL = 2, CONTROL = 2, SHIFT = 3, ALT = 4, MOD1 = 4 }
local MOD_NAMES = { "SUPER", "CTRL", "SHIFT", "ALT" }
-- "SHIFT+super + Slash" -> "SUPER + SHIFT + Slash", and the same in small letters to compare
local function tidy(keys)
    local held, key = {}, ""
    for word in keys:gmatch("[^+%s]+") do
        local mod = MODS[word:upper()]
        if mod then held[mod] = true else key = word end
    end
    local out = {}
    for i, name in ipairs(MOD_NAMES) do if held[i] then out[#out + 1] = name end end
    if key ~= "" then out[#out + 1] = key end
    local text = table.concat(out, " + ")
    return text, text:lower()
end

local list, inSubmap = {}, false
hl.bind = function(keys, action, opts)
    local done = realBind(keys, action, opts)
    if not inSubmap and done ~= nil then
        local shown, id = tidy(keys)
        list[#list + 1] = { raw = keys, keys = shown, id = id, action = action, opts = opts or {}, desc = opts and opts.description or "" }
    end
    return done
end
hl.unbind = function(keys, ...)
    local _, id = tidy(tostring(keys))
    if not inSubmap then for i = #list, 1, -1 do if list[i].id == id then table.remove(list, i) end end end
    return realUnbind(keys, ...)
end
hl.define_submap = function(name, ...)
    inSubmap = true
    local result = table.pack(pcall(realSubmap, name, ...))
    inSubmap = false
    if not result[1] then error(result[2], 0) end
    return table.unpack(result, 2, result.n)
end

local function flagsOf(opts, desc)
    return (opts.locked and "l" or "") .. (opts.repeating and "r" or "") .. (opts.release and "e" or "") .. (opts.mouse and "m" or "") ..
        (opts.non_consuming and "n" or "") .. (desc == "" and "h" or "")
end
local function readChanges()
    local out, f = {}, io.open(changesFile, "r")
    if not f then return out end
    for line in f:lines() do
        if line ~= "" and line:sub(1, 1) ~= "#" then
            local row = actions.split(line)
            for i = 1, 7 do row[i] = actions.unescape(row[i] or "") end
            out[#out + 1] = { id = row[1], was = row[2], keys = row[3], kind = row[4], arg = row[5], desc = row[6], flags = row[7] }
        end
    end
    f:close()
    return out
end

local M = {}
function M.finish()
    hl.bind, hl.unbind, hl.define_submap = realBind, realUnbind, realSubmap
    local changes, freed = readChanges(), {}
    for _, c in ipairs(changes) do
        for _, b in ipairs(list) do if c.id ~= "" and b.id == c.id and b.desc == c.was then b.change, freed[b.id] = c, true end end
    end
    -- Hyprland lets go of keys, not of one bind: free them, and bind again what stays on them.
    for id in pairs(freed) do
        for _, b in ipairs(list) do if b.id == id then realUnbind(b.raw) end end
        for _, b in ipairs(list) do if b.id == id and not b.change then realBind(b.raw, b.action, b.opts) end end
    end
    local function bindChange(c, b)
        if c.flags:find("d", 1, true) then return true end
        local ok, action = true, b and b.action
        if c.kind ~= "=" then ok, action = pcall(actions.dispatcher, c.kind, c.arg) end
        if not ok or action == nil then return false end
        local opts = {}
        for k, v in pairs(b and b.opts or {}) do opts[k] = v end
        local tried, done = pcall(realBind, c.keys, action, actions.options(c.flags, c.desc, opts))
        return tried and done ~= nil
    end
    local lines = {}
    local function say(...)
        local f = { ... }
        for i = 1, #f do f[i] = tostring(f[i]):gsub("\\", "\\\\"):gsub("\t", "\\t"):gsub("\n", "\\n") end
        lines[#lines + 1] = table.concat(f, "\t")
    end
    for _, b in ipairs(list) do
        local c = b.change
        if c and not bindChange(c, b) then  -- (a key Hyprland does not know: better the old bind than none)
            realBind(b.raw, b.action, b.opts)
            c = nil
        end
        local name = names[b.action] or { type(b.action) == "function" and "function" or "action", "" }
        if c then say(b.id, b.desc, c.keys, c.kind == "=" and name[1] or c.kind, c.kind == "=" and name[2] or c.arg, c.desc, c.flags, c.kind == "=" and "kept" or "changed")
        else say(b.id, b.desc, b.keys, name[1], name[2], b.desc, flagsOf(b.opts, b.desc), "") end
    end
    for _, c in ipairs(changes) do
        if c.id == "" and bindChange(c) then say("", "", c.keys, c.kind, c.arg, c.desc, c.flags, "changed") end
    end
    actions.capture()
    os.execute("mkdir -p '" .. listFile:match("^(.*)/"):gsub("'", "'\\''") .. "'")
    local f = io.open(listFile .. ".tmp", "w")
    if f then
        f:write(table.concat(lines, "\n"), "\n")
        f:close()
        os.rename(listFile .. ".tmp", listFile)
    end
end
return M
