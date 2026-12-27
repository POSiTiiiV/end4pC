-- end4pC keybinds: registers every bind of the table below. The table is a plain text file (one bind per line, fields separated by a tab)
-- that Tools > Keybinds edits: ~/.config/hypr/keybinds.tsv is the user's copy, hyprland/binds.default.tsv the one that ships. Loaded by
-- hyprland/end4pC.lua; `hyprctl reload` applies a change.

local home = os.getenv("HOME")
local here = (debug.getinfo(1, "S").source:match("^@(.*)/[^/]*$")) or (home .. "/.config/end4pC/hyprland")
local actions = dofile(here .. "/bind-actions.lua")
local split, unescape, dispatcher = actions.split, actions.unescape, actions.dispatcher
os.remove((os.getenv("XDG_STATE_HOME") or home .. "/.local/state") .. "/end4pC/live-binds.tsv")  -- (this table is what Tools > Keybinds edits, not a setup in Lua)

-- The number row and the keypad, by keycode: the same digit on every layout.
local numberKeys = {10, 11, 12, 13, 14, 15, 16, 17, 18, 19}
local keypadKeys = {87, 88, 89, 83, 84, 85, 79, 80, 81, 90}

-- Dots from before the table still bind the same keys (Super+Q closes a window there) in hypr/hyprland/keybinds.lua (the shell's update never touches the dotfiles): then
-- every key is freed before it is bound here, so nothing runs twice. A key the user binds in hypr/custom/keybinds.lua stays theirs.
local function readAll(path)
    local f = io.open(path, "r")
    if not f then return "" end
    local s = f:read("*a")
    f:close()
    return s
end
local oldDots = readAll(home .. "/.config/hypr/hyprland/keybinds.lua"):find("hl.dsp.window.close()", 1, true) ~= nil  -- (the new file only has the virtual machine submap)
local customText = oldDots and readAll(home .. "/.config/hypr/custom/keybinds.lua"):lower() or ""
local function bindKey(keys, disp, opts)
    local actionType = type(disp)
    if actionType ~= "userdata" and actionType ~= "function" then
        error("no valid dispatcher for " .. keys .. " (got " .. actionType .. ")")
    end
    if oldDots then
        if customText:find('"' .. keys:lower() .. '"', 1, true) then return end  -- (theirs)
        pcall(hl.unbind, keys)
    end
    hl.bind(keys, disp, opts)
end

local function register(row)
    local cat, keys, kind, arg, desc, flags, rng = row[1], row[2], row[3], row[4] or "", row[5] or "", row[6] or "", row[7] or ""
    if not keys or keys == "" or not kind or kind == "" or flags:find("d", 1, true) then return end
    local opts = actions.options(flags, desc)
    if rng == "num" or rng == "pad" then
        for i = 1, 10 do
            local code = (rng == "num" and numberKeys or keypadKeys)[i]
            bindKey((keys:gsub("#", "code:" .. code)), dispatcher(kind, (arg:gsub("#", tostring(i)))), opts)
        end
    else
        bindKey(keys, dispatcher(kind, arg), opts)
    end
end

local function load_table()
    local user = home .. "/.config/hypr/keybinds.tsv"
    local f = io.open(user, "r") or io.open(here .. "/binds.default.tsv", "r")
    if not f then return end
    for line in f:lines() do
        if line ~= "" and line:sub(1, 1) ~= "#" then
            local row = split(line)
            for i = 1, #row do row[i] = unescape(row[i]) end
            local ok, err = pcall(register, row)
            if not ok then print("end4pC keybinds: " .. tostring(err) .. " (" .. line:sub(1, 60) .. ")") end
        end
    end
    f:close()
end
load_table()

actions.capture()
