-- Your own keybinds. Upstream loads this after hyprland/keybinds.lua and never overwrites it.
-- Give each bind a description: it then shows in the cheatsheet (Super+/) and the launcher (Super, then "<").
-- "--##! Name" starts a cheatsheet section. Loops can't be read by the cheatsheet, so each loop has a
-- "--#/# KEYS -- Description" line for it and its hl.bind lines are marked [hidden].

--##! Your apps & shell
-- From upstream's template
hl.bind("CTRL+SUPER+ALT+Slash", hl.dsp.exec_cmd("xdg-open ~/.config/hypr/custom/keybinds.lua"), {description = "Edit user keybinds"} )
-- end4-pC's settings panel (its README suggests Super+Escape); Escape inside the panel also closes it.
-- Replaces ii's Super+I, which opened the separate settings window.
hl.unbind("SUPER + I")
hl.unbind("SUPER + W")   -- ii: App: Browser (2026-12-05: Chrome isn't used); now Focus mode, below
hl.bind("SUPER + I", hl.dsp.global("quickshell:settingsToggle"), { description = "Shell: Toggle settings" })
-- Power overlay (lock, sleep, shutdown, restart, task manager...), same as ii's Ctrl+Alt+Delete
hl.bind("SUPER + escape", hl.dsp.global("quickshell:sessionToggle"), { description = "Shell: Toggle session menu" })
-- ambxst-era binds (2026-12-03). The hl.unbind lines drop ii's defaults on these keys.
hl.unbind("SUPER + Q")
hl.bind("SUPER + Q", hl.dsp.exec_cmd(terminal), { description = "App: Terminal" })
hl.bind("SUPER + Comma", hl.dsp.global("quickshell:wallpaperSelectorToggle"), { description = "Shell: Wallpaper picker" })
hl.bind("SUPER + SHIFT + W", hl.dsp.global("quickshell:wallpaperSelectorRandom"), { description = "Shell: Random wallpaper" })
hl.bind("SUPER + SHIFT + Comma", hl.dsp.global("quickshell:wallpaperSelectorKpopping"), { description = "Shell: Wallpaper picker on Kpopping" })
hl.bind("SUPER + ALT + Comma", hl.dsp.global("quickshell:wallpaperSelectorYoutube"), { description = "Shell: Wallpaper picker on YouTube" })
-- Wallpaper fit for the current wallpaper (end4-pC fixes branch, services/WallpaperFit.qml).
-- ii's Super+Alt+F was a second fullscreen-spoof key; yours is Super+Ctrl+F.
hl.unbind("SUPER + ALT + F")
hl.bind("SUPER + ALT + F", hl.dsp.global("quickshell:wallpaperFitNext"), { description = "Wallpaper: Change fit (Fill, Fit, Center, Stretch)" })
hl.bind("SUPER + ALT + SHIFT + F", hl.dsp.global("quickshell:wallpaperFitReset"), { description = "Wallpaper: Forget this wallpaper's fit" })
hl.bind("SUPER + ALT + W", hl.dsp.exec_cmd("qs -c end4-pC ipc call widgetPositions reset"), { description = "Widgets: Rearrange (new layout for this wallpaper)" })
hl.bind("XF86AudioStop", hl.dsp.exec_cmd("playerctl stop"), { locked = true, description = "Media: Stop" })
-- Seek the YouTube wallpaper (ambxst-era keys; they replace ii's workspace left/right, which Super+Z/X cover)
hl.unbind("CTRL + SUPER + Left")
hl.unbind("CTRL + SUPER + Right")
hl.bind("SUPER + CTRL + Left", hl.dsp.exec_cmd("playerctl -p kpopping position 5-"), { repeating = true, locked = true, description = "Media: YouTube wallpaper back 5 s" })
hl.bind("SUPER + CTRL + Right", hl.dsp.exec_cmd("playerctl -p kpopping position 5+"), { repeating = true, locked = true, description = "Media: YouTube wallpaper forward 5 s" })
hl.bind("SUPER + CTRL + ALT + SHIFT + Q", hl.dsp.exit(), { description = "Session: Log out" })

-- Vibrance on/off; persisted in ~/.local/state/vibrance so config reloads (wallpaper change) keep it (custom/general.lua reads it)
local vibrance_shader = os.getenv("HOME") .. "/.config/hypr/custom/shaders/super-vibrance.glsl"
local vibrance_state_file = os.getenv("HOME") .. "/.local/state/vibrance"
hl.bind("SUPER + SHIFT + V", function()
    local f = io.open(vibrance_state_file)
    local vibrance_on = not (f and f:read("*l") == "on")
    if f then f:close() end
    f = io.open(vibrance_state_file, "w"); f:write(vibrance_on and "on" or "off", "\n"); f:close()
    hl.config({ decoration = { screen_shader = vibrance_on and vibrance_shader or "" } })
    hl.exec_cmd("notify-send -a Vibrance -t 1500 'Vibrance " .. (vibrance_on and "on" or "off") .. "'")
end, { description = "Screen: Toggle vibrance" })

--##! Your window binds
hl.unbind("SUPER + C")
hl.bind("SUPER + C", hl.dsp.window.close(), { description = "Window: Close" })
hl.bind("SUPER + SHIFT + F", hl.dsp.window.fullscreen({ mode = "maximized", action = "toggle" }), { description = "Window: Maximize" })
hl.bind("SUPER + CTRL + F", hl.dsp.window.fullscreen_state({ internal = 0, client = 3, action = "toggle" }), { description = "Window: Fullscreen spoof" })
-- Fullscreen for a split workspace: bar hidden, no gaps, windows solid (custom/rules.lua, "Focus mode")
hl.bind("SUPER + W", function() focus_mode_toggle() end, { description = "Workspace: Focus mode (fullscreen for split windows)" })

--#/# SUPER + CTRL + H/J/K/L -- Window: Focus left/down/up/right
--#/# SUPER + SHIFT + H/J/K -- Window: Move left/down/up (Super+Shift+L stays Sleep)
local vim = { h = "l", j = "d", k = "u", l = "r" }
local vimname = { h = "Left", j = "Down", k = "Up", l = "Right" }
for key, dir in pairs(vim) do
    hl.bind("SUPER + CTRL + " .. key, hl.dsp.focus({ direction = dir }), { description = "Window: Focus " .. vimname[key] }) -- [hidden]
    if key ~= "l" then
        hl.bind("SUPER + SHIFT + " .. key, hl.dsp.window.move({ direction = dir }), { description = "Window: Move " .. vimname[key] }) -- [hidden]
    end
end

--#/# SUPER + ALT + ↑/↓ or K/J -- Window: Make shorter/taller
for _, k in ipairs({ { "Up", "k", -50, "shorter" }, { "Down", "j", 50, "taller" } }) do
    for _, key in ipairs({ k[1], k[2] }) do
        hl.bind("SUPER + ALT + " .. key, hl.dsp.window.resize({ x = 0, y = k[3], relative = true }), { repeating = true, description = "Window: Make " .. k[4] }) -- [hidden]
    end
end

--#/# SUPER + SHIFT + 1–0 -- Window: Move to workspace and follow
for i = 1, 10 do
    hl.bind("SUPER + SHIFT + " .. (i % 10), function() -- [hidden]
        hl.dispatch(hl.dsp.window.move({ workspace = workspace_in_group(i) }))
    end, { description = "Window: Move to workspace " .. i .. " and follow" })
end

--##! Your workspace & column binds
hl.unbind("SUPER + Z")
hl.unbind("SUPER + X")
hl.unbind("SUPER + SHIFT + Z")
hl.unbind("SUPER + SHIFT + X") -- drops ii's OCR (text recognition) bind
hl.bind("SUPER + Z", hl.dsp.focus({ workspace = "-1" }), { description = "Workspace: Previous" })
hl.bind("SUPER + X", hl.dsp.focus({ workspace = "+1" }), { description = "Workspace: Next" })
hl.bind("SUPER + SHIFT + Z", hl.dsp.focus({ workspace = "e-1" }), { description = "Workspace: Previous occupied" })
hl.bind("SUPER + SHIFT + X", hl.dsp.focus({ workspace = "e+1" }), { description = "Workspace: Next occupied" })

--#/# SUPER + ALT + ←/→ or H/L -- Column: Make narrower/wider
for _, k in ipairs({ { "Left", "h", "-0.1", "narrower" }, { "Right", "l", "+0.1", "wider" } }) do
    for _, key in ipairs({ k[1], k[2] }) do
        hl.bind("SUPER + ALT + " .. key, hl.dsp.layout("colresize " .. k[3]), { repeating = true, description = "Column: Make " .. k[4] }) -- [hidden]
    end
end
hl.bind("SUPER + CTRL + space", hl.dsp.layout("fit active"), { description = "Column: Fit active column into view" })
hl.bind("SUPER + SHIFT + space", hl.dsp.layout("colresize +conf"), { description = "Column: Cycle preset widths" })
hl.bind("SUPER + CTRL + ALT + h", hl.dsp.layout("swapcol l"), { description = "Column: Swap left" })
hl.bind("SUPER + CTRL + ALT + l", hl.dsp.layout("swapcol r"), { description = "Column: Swap right" })

--##! Touchpad gestures
-- Cheatsheet-only lines: the gestures come from ii, with 3 and 4 fingers swapped in custom/env.lua
--#/# 3 fingers ←/→ -- Workspace: Switch
--#/# 3 fingers ↑/↓ -- Shell: Toggle overview
--#/# 4 fingers drag -- Window: Move
--#/# 4 fingers pinch -- Window: Fullscreen

--##! Instagram panel
-- Chrome app window (own profile in ~/.local/share/instagram-panel), started on first use.
-- Super+Shift+I shows/hides it as a normal floating window on your workspace (drag/resize with Super + mouse).
-- Super+Ctrl+Shift+I moves it: left side -> right side -> centre
-- (remembered in ~/.local/state/hypr-instagram-panel). Hiding remembers where you dragged/resized it
-- (…-panel-pos) and showing puts it back there; Super+Ctrl+Shift+I goes back to the preset spots.
-- The window rule is in custom/rules.lua.
local IG_CLASS = "chrome-www.instagram.com__-Default"
local IG_SEL = "class:^(chrome-www\\.instagram\\.com__-Default)$"
-- a phone browser's user agent: Instagram then serves its phone site (full-height reels, one at a time)
local IG_UA = "Mozilla/5.0 (Linux; Android 15; Pixel 9) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/158.0.0.0 Mobile Safari/537.36"
local IG_CMD = "google-chrome-stable --user-data-dir=$HOME/.local/share/instagram-panel --app=https://www.instagram.com/"
    .. " --ozone-platform-hint=auto --no-first-run --no-default-browser-check --user-agent='" .. IG_UA .. "'"
    .. " --hide-scrollbars"   -- the page's two scrollbars squeezed it, which added a sideways one (wheel still scrolls)
local IG_MODE_FILE = os.getenv("HOME") .. "/.local/state/hypr-instagram-panel"
local IG_POS_FILE = IG_MODE_FILE .. "-pos"                             -- "x y w h" relative to its monitor
local IG_MODES = { left = "right", right = "float", float = "left" }   -- what Super+Ctrl+Shift+I goes to next
local IG_W, IG_TOP, IG_GAP = 480, 75, 12                               -- panel width, below the bar, edge gap

local function ig_mode()
    local f = io and io.open(IG_MODE_FILE)
    local m = f and f:read("l")
    if f then f:close() end
    return IG_MODES[m] and m or "left"
end
local function ig_window()
    for _, w in ipairs(hl.get_windows() or {}) do
        if w.class == IG_CLASS then return w end
    end
end
local function ig_monitor()
    local mon = hl.get_monitor_at_cursor() or hl.get_active_monitor()
    local scale = mon and mon.scale and mon.scale > 0 and mon.scale or 1
    return mon, mon and mon.width / scale or 1920
end
-- Show it as a normal floating window on the workspace you're on, at the mode's spot. Hidden = parked on
-- special:instagram, which is never shown (so it keeps running without covering anything).
local function ig_place(mode)
    local mon, width = ig_monitor()
    local shown = mon and mon.active_special_workspace
    if shown and shown.name == "special:instagram" then   -- left over from the old docked version
        hl.dispatch(hl.dsp.workspace.toggle_special("instagram"))
    end
    local ws = mon and mon.active_workspace
    if ws then hl.dispatch(hl.dsp.window.move({ workspace = ws.name, follow = false, window = IG_SEL })) end
    local x = mode == "right" and width - IG_W - IG_GAP or mode == "float" and math.floor((width - IG_W) / 2) or IG_GAP
    local y = IG_TOP
    local f = io and io.open(IG_POS_FILE)
    local pos = f and f:read("l")
    if f then f:close() end
    local px, py, pw, ph = (pos or ""):match("^(%-?%d+) (%-?%d+) (%d+) (%d+)$")
    if px then   -- where it was when you hid it (resize first: resizing shifts it a little)
        hl.dispatch(hl.dsp.window.resize({ x = tonumber(pw), y = tonumber(ph), "exact", window = IG_SEL }))
        x, y = math.max(0, math.min(tonumber(px), width - tonumber(pw))), math.max(0, tonumber(py))
    end
    hl.dispatch(hl.dsp.window.move({ x = (mon and mon.x or 0) + x, y = (mon and mon.y or 0) + y, window = IG_SEL }))
    hl.dispatch(hl.dsp.focus({ window = IG_SEL }))
end
local function ig_hide()
    local w, f = ig_window(), io and io.open(IG_POS_FILE, "w")
    if w and f then
        local m = w.monitor
        f:write(string.format("%d %d %d %d\n", w.at.x - (m and m.x or 0), w.at.y - (m and m.y or 0), w.size.x, w.size.y))
    end
    if f then f:close() end
    hl.dispatch(hl.dsp.window.move({ workspace = "special:instagram", follow = false, window = IG_SEL }))
end
-- a freshly started panel shows up where you left it
hl.on("window.open", function(w)
    if w and w.class == IG_CLASS then ig_place(ig_mode()) end
end)

hl.bind("SUPER + SHIFT + I", function()
    local w = ig_window()
    if not w then hl.exec_cmd(IG_CMD)                                   -- window.open places it
    elseif w.workspace and w.workspace.special then ig_place(ig_mode()) -- hidden: bring it here
    else ig_hide() end
end, { description = "Apps: Instagram panel" })

hl.bind("SUPER + CTRL + SHIFT + I", function()
    local mode = IG_MODES[ig_mode()]
    local f = io and io.open(IG_MODE_FILE, "w")
    if f then f:write(mode .. "\n") f:close() end
    if os then os.remove(IG_POS_FILE) end   -- back to the preset spot
    if ig_window() then ig_place(mode) end
    hl.exec_cmd("notify-send -a Instagram -t 1500 'Instagram panel: " .. (mode == "float" and "centre" or mode .. " side") .. "'")
end, { description = "Apps: Instagram panel left / right / centre" })

--##! Media
-- The shell's active player (the one playing most recently, kept when paused), not playerctl's own pick,
-- which grabbed e.g. the Instagram panel while Spotify played. These replace ii's playerctl binds.
local media = "qs -c end4-pC ipc call mpris "
for _, key in ipairs({ "SUPER + SHIFT + P", "XF86AudioPlay", "XF86AudioPause", "SUPER + SHIFT + N", "XF86AudioNext",
                       "SUPER + SHIFT + B", "XF86AudioPrev", "SUPER + SHIFT + ALT + mouse:275", "SUPER + SHIFT + ALT + mouse:276" }) do
    hl.unbind(key)
end
hl.bind("SUPER + SHIFT + P", hl.dsp.exec_cmd(media .. "playPause"), { locked = true, description = "Media: Play/pause" })
hl.bind("XF86AudioPlay", hl.dsp.exec_cmd(media .. "playPause"), { locked = true, description = "Media: Play/pause (media key)" })
hl.bind("XF86AudioPause", hl.dsp.exec_cmd(media .. "playPause"), { locked = true, description = "Media: Play/pause (pause key)" })
hl.bind("SUPER + SHIFT + N", hl.dsp.exec_cmd(media .. "next"), { locked = true, description = "Media: Next track" })
hl.bind("XF86AudioNext", hl.dsp.exec_cmd(media .. "next"), { locked = true, description = "Media: Next track (media key)" })
hl.bind("SUPER + SHIFT + B", hl.dsp.exec_cmd(media .. "previous"), { locked = true, description = "Media: Previous track" })
hl.bind("XF86AudioPrev", hl.dsp.exec_cmd(media .. "previous"), { locked = true, description = "Media: Previous track (media key)" })
hl.bind("SUPER + SHIFT + ALT + mouse:275", hl.dsp.exec_cmd(media .. "previous"), { description = "Media: Previous track (mouse back)" })
hl.bind("SUPER + SHIFT + ALT + mouse:276", hl.dsp.exec_cmd(media .. "next"), { description = "Media: Next track (mouse forward)" })

--##! More binds from ii
-- Upstream binds that work but never showed on the cheatsheet (hidden, or in loops it can't read). Comments only:
-- the binds themselves live in ~/.config/hypr/hyprland/keybinds.lua.
--#/# Brightness keys -- Screen: Brightness up/down
--#/# SUPER + ALT + R -- Utilities: Record region
--#/# CTRL + ALT + R -- Utilities: Record screen (no sound)
--#/# SUPER + [ / ] -- Window: Focus left/right
--#/# SUPER + ALT + Page_↑/↓ -- Window: Send to workspace left/right
--#/# CTRL + SUPER + SHIFT + ←/→ -- Window: Send to workspace left/right
--#/# SUPER + SHIFT + Scroll ↑/↓ -- Window: Send to workspace left/right
--#/# CTRL + SUPER + Backslash -- Window: Resize to 640×480
--#/# CTRL + SUPER + ALT + ←/→ -- Workspace: Focus previous/next on this monitor
--#/# CTRL + SUPER + [ / ] -- Workspace: Previous/next
--#/# CTRL + SUPER + ↑/↓ -- Workspace: Jump 5 back/forward
--#/# CTRL + SUPER + S -- Workspace: Toggle scratchpad (same as Super+S)
--#/# SUPER + Mouse back button -- Workspace: Toggle scratchpad
--#/# SUPER + ALT + F1 -- Virtual machine: Pass all keys to the VM (press again to stop)
--#/# CTRL + SHIFT + ALT + SUPER + Delete -- Session: Shut down
require("custom.endpcpp")
if end4pC_binds then end4pC_binds.finish() end -- the changes made in Tools > Keybinds (see env.lua). Keep this the last line.
