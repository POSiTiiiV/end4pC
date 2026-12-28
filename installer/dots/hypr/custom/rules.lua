
-- Zen's picture-in-picture video: never see-through (ii makes unfocused windows 90% opaque)
hl.window_rule({ match = { class = "^zen$", title = "^Picture-in-Picture$" }, opaque = true })

-- One blur and transparency for every program, Zen's (2026-12-26; before, a list of apps each with its own).
-- opacity = "<focused> <unfocused> <fullscreen>"; xray off so the windows behind show through.
-- no_blur = false: ii turns blur off for every window (hyprland/rules.lua). Solid stay: fullscreen, focus mode and
-- Zen's picture-in-picture. For one app to differ, add a rule for its class below this one.
GLASS = { opacity = "0.93 0.88 1.0", xray = false, no_blur = false }
hl.window_rule({ name = "glass", match = { class = ".+" }, opacity = GLASS.opacity, xray = GLASS.xray, no_blur = GLASS.no_blur })

-- Pictures and videos are solid
hl.window_rule({ name = "media-solid", opaque = true,
    match = { class = "^(end4pC-imag3s|end4pC-vid3os|mpv|vlc|imv|swappy|be\\.alexandervanhee\\.gradia|(org\\.kde\\.)?kdenlive)$" } })

-- On special workspaces (scratchpad, Super+S etc.) the see-through apps show the blurred desktop, like on a
-- normal workspace, instead of the windows of the workspace underneath (xray is off above for floating windows).
hl.window_rule({ name = "special-xray", match = { workspace = "s[true]" }, xray = true })

-- ambxst's frosted blur for the see-through windows above. Size 5 / passes 2 are set in Settings → Hyprland
-- (they live in the shell-managed override file, which loads after this one); the rest is here.
hl.config({ decoration = { blur = {
    xray = false,
    new_optimizations = true,
    brightness = 1.0,
    contrast = 1.15,
    vibrancy = 0.15,
    vibrancy_darkness = 0.8,
    noise = 0.012,
} } })

-- YouTube wallpaper (mpvpaper, bottom layer) stays above the shell's background + widgets, also after a shell restart
hl.layer_rule({ match = { namespace = "mpvpaper" }, order = -1 })  -- Hyprland draws higher order first (lower)

-- Kitty draws its own transparency (background_opacity), which window rules can't override (`opaque` only
-- resets Hyprland's opacity): in exclusive fullscreen (fullscreen == 2) set it opaque over kitty's
-- remote-control socket (end4-pC kitty theme template), and back to the theme's value on leaving.
-- No --match: kitty applies it to its focused OS window, which is the one changing fullscreen.
local KITTY_THEME = "~/.local/state/quickshell/user/generated/terminal/kitty-theme.conf"
hl.on("window.fullscreen", function(w)
    w = (type(w) == "table" and w.class) and w or hl.get_active_window()
    if not w or w.class ~= "kitty" then return end
    local value = ((w.fullscreen or 0) >= 2 or focus_mode_tagged(w)) and "1" or ("$(awk '/^background_opacity/{print $2}' " .. KITTY_THEME .. ")")
    hl.dispatch(hl.dsp.exec_cmd(("kitten @ --to unix:$XDG_RUNTIME_DIR/kitty-%d set-background-opacity %s"):format(w.pid, value)))
end)

-- Focus mode (Super+W, custom/keybinds.lua; 2026-12-06): fullscreen for a split workspace. Its windows stay
-- tiled side by side (columns or rows) but go solid (Kitty too), with no gaps, rounding, border or shadow, and
-- the bar hides while you're on that workspace. Per workspace; Super+W on it again to leave. Windows opened
-- or moved there meanwhile join in, windows moved away leave. Gaps are global settings (a workspace rule's gaps
-- don't apply live in the scrolling layout), set only while a focus-mode workspace is on screen.
local FOCUS_TAG = "focusmode"
hl.window_rule({ name = "focus-mode", match = { tag = FOCUS_TAG }, opaque = true, rounding = 0, border_size = 0, no_shadow = true })
local focus_on = {}            -- workspace id -> true
local focus_saved = nil        -- the gaps to restore, while they're zeroed

function focus_mode_tagged(w)
    local t = w and w.tags
    if type(t) == "table" then
        for _, x in ipairs(t) do if x == FOCUS_TAG then return true end end
        return false
    end
    return type(t) == "string" and t:find(FOCUS_TAG, 1, true) ~= nil
end

local function focus_window(w, on)
    hl.dispatch(hl.dsp.window.tag({ tag = (on and "+" or "-") .. FOCUS_TAG, window = "address:" .. w.address }))
    if w.class == "kitty" and (w.fullscreen or 0) < 2 then
        local value = on and "1" or ("$(awk '/^background_opacity/{print $2}' " .. KITTY_THEME .. ")")
        hl.dispatch(hl.dsp.exec_cmd(("kitten @ --to unix:$XDG_RUNTIME_DIR/kitty-%d set-background-opacity %s"):format(w.pid, value)))
    end
end

-- bar and gaps follow the workspace on screen; only touched when that changes
local function focus_screen()
    local ws = hl.get_active_workspace()
    local on = ws ~= nil and ws.id ~= nil and focus_on[ws.id] == true
    if on == (focus_saved ~= nil) then return end
    if on then
        focus_saved = { gaps_in = hl.get_config("general:gaps_in"), gaps_out = hl.get_config("general:gaps_out") }
        hl.config({ general = { gaps_in = 0, gaps_out = 0 } })
    else
        hl.config({ general = focus_saved })
        focus_saved = nil
    end
    hl.dispatch(hl.dsp.exec_cmd(("$HOME/.config/end4pC/build/end4pC 'bar %s' || qs -c end4-pC ipc call bar %s"):format(on and "close" or "open", on and "close" or "open")))
end

function focus_mode_toggle()
    local ws = hl.get_active_workspace()
    if not ws or not ws.id or ws.special then return end
    local on = not focus_on[ws.id]
    focus_on[ws.id] = on or nil
    for _, w in ipairs(hl.get_workspace_windows(ws.id) or {}) do focus_window(w, on) end
    focus_screen()
end

local function focus_sync(w)
    w = w and w.address and hl.get_window("address:" .. w.address)
    if not w then return end
    local on = w.workspace ~= nil and w.workspace.id ~= nil and focus_on[w.workspace.id] == true
    if focus_mode_tagged(w) ~= on then focus_window(w, on) end
end
hl.on("workspace.active", focus_screen)
hl.on("window.open", focus_sync)
hl.on("window.move_to_workspace", focus_sync)

-- Instagram panel (Super+Shift+I, custom/keybinds.lua): Chrome app window docked on the left like a sidebar,
-- on its own special workspace so it slides over whatever you're doing and keeps running when hidden
hl.window_rule({ name = "instagram-panel", match = { class = "^(chrome-www\\.instagram\\.com__-Default)$" },
    float = true, size = {480, "(monitor_h-87)"}, workspace = "special:instagram silent" })   -- parked hidden; keybinds.lua brings it to your workspace

