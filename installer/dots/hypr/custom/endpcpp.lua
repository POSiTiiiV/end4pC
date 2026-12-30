-- Keys that work with whichever shell is running: endpc++ (end4pC) if it is, else endpc (quickshell).
-- Turn on by adding  require("custom.endpcpp")  at the end of custom/keybinds.lua.
local pp = "$HOME/.config/end4pC/build/end4pC"

local function bind(keys, ppCmd, old, opts)
    hl.unbind(keys)
    hl.bind(keys, hl.dsp.exec_cmd("if pgrep -x end4pC >/dev/null; then " .. ppCmd .. "; else " .. old .. "; fi"), opts)
end
local function shell(cmd) return pp .. " '" .. cmd .. "'" end
local function global(name) return "hyprctl dispatch 'hl.dsp.global(\"quickshell:" .. name .. "\")'" end
local function ipc(call) return "qs -c end4-pC ipc call " .. call end

bind("SUPER + SUPER_L", shell("launcher"), ipc("search toggle"), { release = true, description = "Shell: Toggle search" })
bind("SUPER + SUPER_R", shell("launcher"), ipc("search toggle"), { release = true })
bind("SUPER + V", shell("dashboard clipboard"), global("overviewClipboardToggle"), { description = "Dashboard: Clipboard" })
bind("SUPER + Period", shell("launcher emoji"), global("overviewEmojiToggle"), { description = "Shell: Emoji" })
bind("SUPER + Tab", shell("overview"), global("overviewWorkspacesToggle"), { description = "Shell: Toggle overview" })
bind("ALT + Tab", shell("switcher next"), "true", { repeating = true, description = "Window: Switch (let go of Alt to pick)" })
bind("ALT + SHIFT + Tab", shell("switcher prev"), "true", { repeating = true, description = "Window: Switch backwards" })
bind("SUPER + I", shell("settings"), global("settingsToggle"), { description = "Shell: Toggle settings" })
bind("SUPER + escape", shell("power"), global("sessionToggle"), { description = "Shell: Toggle session menu" })
-- The left-sidebar keys of ii (endpc++ has no sidebar): A = control center, O = Tools, B = its Freeform board, N = its Notes
bind("SUPER + A", shell("dashboard controls"), global("sidebarLeftToggle"), { description = "Dashboard: Controls" })
bind("SUPER + O", shell("tools"), global("sidebarLeftToggle"), { description = "Tools: Open the Tools window" })
bind("SUPER + B", shell("tools freeform"), global("sidebarLeftToggle"), { description = "Tools: Freeform board" })
bind("SUPER + N", shell("tools notes"), global("sidebarRightToggle"), { description = "Tools: Notes" })
-- ii's keys that do nothing here (the user's choice, 2026-12-26): detach the sidebar, panel family, endpc's welcome window,
-- split ratio (the scrolling layout has none, Super+Alt+arrows resize). Holding Super (workspace numbers) does nothing either, and is harmless.
for _, k in ipairs({ "SUPER + ALT + A", "CTRL + SUPER + P", "SHIFT + SUPER + ALT + Slash", "SUPER + Semicolon", "SUPER + Apostrophe" }) do hl.unbind(k) end
-- Super+D was ii's second maximize key (Super+Shift+F is the one in use, the user's choice 2026-12-26). With endpc it still maximizes.
bind("SUPER + D", shell("dashboard toggle"), "hyprctl dispatch 'hl.dsp.window.fullscreen({ mode = \"maximized\", action = \"toggle\" })'", { description = "Dashboard: Open or close" })
bind("SUPER + M", shell("dashboard media"), global("mediaControlsToggle"), { description = "Dashboard: Media" })
-- The other tabs of the dashboard (the same key again closes it). Super+A, M and V above are tabs too.
for _, t in ipairs({ { "SUPER + H", "home", "Home" }, { "CTRL + SUPER + C", "calendar", "Calendar" }, { "CTRL + SUPER + D", "tasks", "Tasks (to-do)" }, { "CTRL + SUPER + P", "focus", "Focus (pomodoro, timers)" },
    { "CTRL + SUPER + W", "weather", "Weather" }, { "CTRL + SUPER + U", "system", "System (usage)" }, { "CTRL + SUPER + E", "shelf", "Shelf" }, { "CTRL + SUPER + M", "phone", "Phone" },
    { "CTRL + SUPER + N", "notifications", "Notifications" }, { "CTRL + SUPER + A", "ai", "AI" } }) do
    bind(t[1], shell("dashboard " .. t[2]), "true", { description = "Dashboard: " .. t[3] })
end
bind("SUPER + G", shell("game"), global("overlayToggle"), { description = "Shell: Toggle overlay" })
bind("SUPER + K", shell("osk"), global("oskToggle"), { description = "Shell: On-screen keyboard" })
bind("SUPER + SHIFT + S", shell("screenshot region"), global("regionScreenshot"), { description = "Utilities: Screen snip" })
bind("SUPER + Comma", shell("selector"), global("wallpaperSelectorToggle"), { description = "Shell: Wallpaper picker" })
bind("SUPER + SHIFT + Comma", shell("selector kpopping"), global("wallpaperSelectorKpopping"), { description = "Shell: Wallpaper picker (Kpopping)" })
bind("SUPER + ALT + Comma", shell("selector youtube"), global("wallpaperSelectorYoutube"), { description = "Shell: Wallpaper picker (YouTube)" })

-- The shell decides which player (the one its bar shows: started or used last, muted browser previews don't count).
local function media(keys, verb, what, opts)
    local ctl = ({ playPause = "play-pause", next = "next", previous = "previous" })[verb]
    opts.description = what
    bind(keys, shell("media " .. ctl), ipc("mpris " .. verb), opts)
end
-- The brightness keys: through the shell, which then shows the value
bind("XF86MonBrightnessUp", shell("brightness up"), ipc("brightness increment"), { locked = true, repeating = true })
bind("XF86MonBrightnessDown", shell("brightness down"), ipc("brightness decrement"), { locked = true, repeating = true })
bind("XF86AudioStop", shell("media stop"), "playerctl stop", { locked = true, description = "Media: Stop" })
for _, k in ipairs({ "SUPER + SHIFT + P", "XF86AudioPlay", "XF86AudioPause" }) do media(k, "playPause", "Media: Play/pause", { locked = true }) end
for _, k in ipairs({ "SUPER + SHIFT + N", "XF86AudioNext" }) do media(k, "next", "Media: Next track", { locked = true }) end
for _, k in ipairs({ "SUPER + SHIFT + B", "XF86AudioPrev" }) do media(k, "previous", "Media: Previous track", { locked = true }) end
media("SUPER + SHIFT + ALT + mouse:275", "previous", "Media: Previous track (mouse back)", {})
media("SUPER + SHIFT + ALT + mouse:276", "next", "Media: Next track (mouse forward)", {})
local fit = "python3 -I $HOME/.config/end4pC/scripts/wallpaper_fit.py "
bind("SUPER + ALT + F", fit .. "next", global("wallpaperFitNext"), { description = "Wallpaper: Change fit" })
bind("SUPER + ALT + SHIFT + F", fit .. "reset", global("wallpaperFitReset"), { description = "Wallpaper: Forget this wallpaper's fit" })
bind("SUPER + SHIFT + W", "python3 -I $HOME/.config/end4pC/scripts/wallpaper_random.py", global("wallpaperSelectorRandom"), { description = "Shell: Random wallpaper" })
bind("SUPER + SHIFT + A", shell("screenshot lens"), global("regionSearch"), { description = "Utilities: Google Lens" })
bind("SUPER + SHIFT + T", shell("translate"), global("screenTranslate"), { description = "Utilities: Translate screen content" })
bind("SUPER + ALT + Z", shell("song"), "true", { description = "Utilities: Find song (Shazam), desktop audio or microphone" })
bind("SUPER + Slash", shell("cheatsheet"), global("cheatsheetToggle"), { description = "Shell: Toggle cheatsheet" })
bind("SUPER + J", shell("bar"), global("barToggle"), { description = "Shell: Toggle bar" })
bind("SUPER + ALT + W", shell("widgets rearrange"), ipc("widgetPositions reset"), { description = "Widgets: Rearrange (new layout for this wallpaper)" })
bind("CTRL + SUPER + T", shell("selector"), global("wallpaperSelectorToggle"), { description = "Shell: Change wallpaper" })
hl.unbind("CTRL + SUPER + R") -- endpc running: restart that, else (re)start endpc++, also after a crash
hl.bind("CTRL + SUPER + R", hl.dsp.exec_cmd("if pgrep -x qs >/dev/null; then killall ydotool qs quickshell; qs -c $qsConfig & else $HOME/.config/end4pC/scripts/restart.sh; fi"), { description = "Shell: Restart widgets" })
bind("CTRL + ALT + Delete", shell("power"), global("sessionToggle"), { description = "Shell: Toggle session menu" })
-- quick 1 / quick 5: the recording (region; again to stop) and light/dark buttons of its bar
for _, k in ipairs({ "SUPER + SHIFT + R", "SUPER + ALT + R" }) do
    bind(k, shell("quick 1"), global("regionRecord"), { locked = true, description = "Utilities: Record region, again to stop" })
end
bind("CTRL + SUPER + SHIFT + D", shell("quick 5"), global("toggleLightDark"), { description = "Shell: Toggle light/dark mode" })
bind("CTRL + SUPER + ALT + T", "python3 -I $HOME/.config/end4pC/scripts/wallpaper_random.py", global("wallpaperSelectorRandom"), { description = "Shell: Random wallpaper" })

-- endpc++'s own layer and window rules (blur, no double animations, its windows float). Only the rules of that file: not its binds or autostart.
do
    local env = setmetatable({
        hl = setmetatable({ layer_rule = hl.layer_rule, window_rule = hl.window_rule }, { __index = function() return function() end end }),
        dofile = function() end, io = { open = function() end }, print = function() end,
    }, { __index = _G })
    local rules = loadfile(os.getenv("HOME") .. "/.config/end4pC/hyprland/end4pC.lua", "t", env)
    if rules then pcall(rules) end
    -- its Settings and Tools windows turn blur off again: give them the blur every window has (custom/rules.lua)
    hl.window_rule({ name = "glass-endpcpp", match = { class = "^end4pC-.*" }, no_blur = GLASS.no_blur })  -- (no xray here: it would win over "special-xray")
end

-- The window look of a preset (Settings > Presets change the windows). After everything else: shellOverrides/main.lua, which sets rounding and gaps too, is loaded last.
hl.on("config.reloaded", function()
    local look = loadfile(os.getenv("HOME") .. "/.local/state/end4pC/hypr-look.lua")
    if look then pcall(look) end
    -- A maximized floating window (Settings, Tools...) gets the size of a tiled one; the scrolling layout adds gaps_in at the sides (2026-12-28).
    local i, o = hl.get_config("general:gaps_in"), hl.get_config("general:gaps_out")
    local side = o.left + (hl.get_config("general:layout") == "scrolling" and i.left or 0)
    hl.config({ general = { float_gaps = { top = o.top, bottom = o.bottom, left = side, right = side } } })
end)

-- At login, start endpc++ where ii starts endpc (hyprland/execs.lua); the script goes back to endpc if endpc++ keeps crashing.
hl_exec_cmd_plain = hl_exec_cmd_plain or hl.exec_cmd -- guard against wrapping twice
hl.exec_cmd = function(cmd, ...)
    if cmd == "qs -c $qsConfig" then cmd = "$HOME/.config/hypr/custom/scripts/start-shell.sh" end
    return hl_exec_cmd_plain(cmd, ...)
end
