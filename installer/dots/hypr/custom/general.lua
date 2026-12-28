-- Vibrance screen shader (strength: VIBRANCE in the .glsl, 0.3 and clamped so it works with cm = "edid"; default off if no state file); Super+Shift+V toggles it and
-- writes ~/.local/state/vibrance ("on"/"off"), read here so the choice survives config reloads (e.g. the one a wallpaper change triggers).
-- The shell's Anti-flashbang overrides it while on.
local vf = io.open(os.getenv("HOME") .. "/.local/state/vibrance")
local vibrance_state = vf and vf:read("*l") or "off"
if vf then vf:close() end
if vibrance_state == "on" then
    hl.config({ decoration = { screen_shader = os.getenv("HOME") .. "/.config/hypr/custom/shaders/super-vibrance.glsl" } })
end
-- Hide the mouse cursor while typing (ambxst-era setting)
hl.config({ cursor = { hide_on_key_press = true } })

-- Scrolling layout: reach off-screen windows with the mouse (ambxst-era, 2026-12-04).
-- Hover focus (input.follow_mouse) takes the layout's "soft" path, which never scrolls the view;
-- a click or dispatch does. Re-dispatching focus on the newly active window makes hover scroll it
-- into view like a click.
hl.config({ scrolling = { follow_min_visible = 1.0 } }) -- always bring the focused column fully on screen (ii: 0.4)
-- Without this, focus snaps back to the window under the resting pointer after Super+arrow focus
-- changes, and the hook below would scroll the view back to it.
hl.config({ input = { mouse_refocus = false } })
local refocusing = false
hl.on("window.active", function()
    local w = hl.get_active_window()
    if refocusing or not w or hl.get_config("general:layout") ~= "scrolling" then return end
    refocusing = true
    -- focus warps the cursor to the window centre; suppress it for this hover refocus only
    hl.config({ cursor = { no_warps = true } })
    pcall(hl.dispatch, hl.dsp.focus({ window = w }))
    hl.config({ cursor = { no_warps = false } })
    refocusing = false
end)

-- Scrolling layout: push the pointer against the left/right screen edge to step to the next column
-- (2026-12-04). Hover alone can't reach a column that is fully off screen. Hyprland has no pointer
-- event in Lua, so a timer polls the position: after EDGE_DWELL ms at an edge it focuses that way,
-- then every EDGE_REPEAT ms while the pointer stays there. The pointer is not warped.
local EDGE_POLL, EDGE_DWELL, EDGE_REPEAT = 60, 150, 450
local edge_side, edge_since, edge_last = nil, 0, 0
local edge_clock = 0
hl.timer(function()
    edge_clock = edge_clock + EDGE_POLL
    local pos, mon = hl.get_cursor_pos(), hl.get_monitor_at_cursor()
    local ws = mon and mon.active_workspace
    local side = nil
    if pos and ws and ws.tiled_layout == "scrolling" and not ws.has_fullscreen then
        local w = mon.width / (mon.scale > 0 and mon.scale or 1)
        if pos.x <= mon.x + 1 then side = "l" elseif pos.x >= mon.x + w - 2 then side = "r" end
    end
    if side ~= edge_side then
        edge_side, edge_since, edge_last = side, edge_clock, 0
        return
    end
    if not side or edge_clock - edge_since < EDGE_DWELL or (edge_last > 0 and edge_clock - edge_last < EDGE_REPEAT) then
        return
    end
    edge_last = edge_clock
    hl.config({ cursor = { no_warps = true } })
    pcall(hl.dispatch, hl.dsp.focus({ direction = side }))
    hl.config({ cursor = { no_warps = false } })
end, { timeout = EDGE_POLL, type = "repeat" })
