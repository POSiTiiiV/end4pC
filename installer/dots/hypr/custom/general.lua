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

-- Scrolling layout: leaving full screen put the window at the left edge and the rest of the row out of the screen (Hyprland 0.57.2,
-- 2026-12-28). Hyprland tells about a full screen change only when everything has moved, so the timer below remembers where the
-- active window was, and leaving full screen scrolls the row back to that.
-- Every window's place is kept, per workspace: another workspace, a floating window or a quick focus change in between must not lose it.
local rows = {}
-- The workspace that is on top: a special one (Super+S) lies over the normal one, which get_active_workspace() still gives.
-- A special one has no id (nil), so workspaces are told apart by name.
local function top_workspace()
    return hl.get_active_special_workspace() or hl.get_active_workspace()
end
local function remember_row()
    local ws = top_workspace()
    if not ws or ws.has_fullscreen or ws.tiled_layout ~= "scrolling" then return end
    local row = {}
    for _, w in ipairs(hl.get_workspace_windows(ws) or {}) do
        if not w.floating then row[w.address] = w.at.x end
    end
    rows[ws.name] = row
end
hl.on("window.fullscreen", function(w)
    local ws, active = top_workspace(), hl.get_active_window()
    if not w or w.fullscreen ~= 0 or w.floating or not ws or not w.workspace or w.workspace.name ~= ws.name then return end
    if ws.has_fullscreen or ws.tiled_layout ~= "scrolling" then return end
    if active and active.address ~= w.address and not active.floating then return end -- (another window of the row took over)
    local mon = ws.monitor or hl.get_monitor_at_cursor()
    local first, last = w.at.x, w.at.x + w.size.x
    for _, x in ipairs(hl.get_workspace_windows(ws) or {}) do
        if not x.floating then first, last = math.min(first, x.at.x), math.max(last, x.at.x + x.size.x) end
    end
    local before = rows[ws.name] and rows[ws.name][w.address]
    -- a window that opened in full screen has no place yet: then only the empty space at the right is filled
    local by = before and before - w.at.x or mon and mon.x + mon.width / (mon.scale > 0 and mon.scale or 1) - (w.at.x - mon.x) - last or 0
    by = math.floor(math.min(by, w.at.x - first) + 0.5) -- (never past the first window: some may have closed meanwhile)
    if by <= 0 then return end
    pcall(hl.dispatch, hl.dsp.layout("move +" .. by))
    -- "move" gave the focus to a neighbour; the pointer stays if it is over the window already
    local back = active or w
    local pos = hl.get_cursor_pos()
    hl.config({ cursor = { no_warps = pos ~= nil and pos.x >= w.at.x + by and pos.x < w.at.x + by + w.size.x } })
    pcall(hl.dispatch, hl.dsp.focus({ window = back }))
    hl.config({ cursor = { no_warps = false } })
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
    remember_row()
    local pos, mon = hl.get_cursor_pos(), hl.get_monitor_at_cursor()
    local ws = mon and (mon.active_special_workspace or mon.active_workspace)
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

-- A closed special workspace (Super+S) opened by itself when a panel of the shell closed while the pointer was on the bar, the dock or a screen edge
-- (2026-12-30). Hyprland 0.57.2 (CInputManager::refocusLastWindow) then focuses the last window without looking whether it is on the screen, and
-- focusing opens its workspace. "layer.closed" comes just before that: until the next tick a window that is hidden like this takes no focus.
hl.on("layer.closed", function()
    local w, top = hl.get_active_window(), hl.get_active_special_workspace()
    if not w or not w.workspace or not w.workspace.special or (top and top.name == w.workspace.name) then return end
    local window = "address:" .. w.address
    hl.dispatch(hl.dsp.window.set_prop({ prop = "no_focus", value = "1", window = window }))
    hl.timer(function() pcall(hl.dispatch, hl.dsp.window.set_prop({ prop = "no_focus", value = "unset", window = window })) end, { timeout = 1, type = "oneshot" })
end)
