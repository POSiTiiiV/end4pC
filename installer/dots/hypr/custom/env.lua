-- Swap ii's 3- and 4-finger touchpad gestures (3 fingers: switch workspace / overview,
-- 4 fingers: move window / pinch to fullscreen). Hyprland can't remove a gesture once added, so
-- this rewrites the ones hyprland/general.lua registers; that file loads after this one.
-- Gestures from any other file are left alone.
hl_gesture_unswapped = hl_gesture_unswapped or hl.gesture -- guard against wrapping twice
hl.gesture = function(spec)
    local caller = debug.getinfo(2, "S").source
    if caller:find("hyprland/general", 1, true) and (spec.fingers == 3 or spec.fingers == 4) then
        local swapped = {}
        for k, v in pairs(spec) do swapped[k] = v end
        swapped.fingers = 7 - spec.fingers
        if spec.direction == "up" or spec.direction == "down" then -- overview: endpc++'s when it runs, else endpc's
            swapped.action = function()
                hl.exec_cmd("if pgrep -x end4pC >/dev/null; then $HOME/.config/end4pC/build/end4pC overview; else hyprctl dispatch 'hl.dsp.global(\"quickshell:overviewWorkspacesToggle\")'; fi")
            end
        end
        spec = swapped
    end
    return hl_gesture_unswapped(spec)
end

-- endpc++'s Tools > Keybinds: lists every bind below and applies its changes (~/.config/hypr/keybind-changes.tsv) at the end of keybinds.lua
local live = loadfile(os.getenv("HOME") .. "/.config/end4pC/hyprland/live-binds.lua")
end4pC_binds = live and live()
