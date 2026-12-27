-- What a line of the keybind tables means: its fields, and the action they name. Shared by binds.lua (the table is the setup) and
-- live-binds.lua (changes on top of a setup in Lua).

local home = os.getenv("HOME")
local vars = {
    E    = home .. "/.config/end4pC/build/end4pC",        -- the shell binary (it is its own CLI)
    lock = home .. "/.config/end4pC/build/end4pC-lock",
}

local M = {}

function M.split(line)
    local out, i = {}, 1
    while true do
        local t = line:find("\t", i, true)
        if not t then out[#out + 1] = line:sub(i); break end
        out[#out + 1] = line:sub(i, t - 1)
        i = t + 1
    end
    return out
end
function M.unescape(s)
    return (s:gsub("\\(.)", function(c) return c == "t" and "\t" or c == "n" and "\n" or c end))
end
local function expand(s)  -- {name}: the shell binary, the lock screen, or a variable of hyprland/variables.lua (terminal, fileManager...)
    return (s:gsub("{(%w+)}", function(k) return vars[k] or _G[k] or ("{" .. k .. "}") end))
end

-- Existing user tables may still contain these two commands from the old defaults.
-- Route those commands through the shell without changing the user's shortcuts.
local legacyVolume = {
    ["wpctl set-volume @DEFAULT_AUDIO_SINK@ 2%+ -l 1.5"] = "volume up",
    ["wpctl set-volume @DEFAULT_AUDIO_SINK@ 2%-"] = "volume down",
}

function M.dispatcher(kind, arg)
    if kind == "exec" and legacyVolume[arg] then kind, arg = "shell", legacyVolume[arg] end
    local E = vars.E
    if kind == "exec" then return hl.dsp.exec_cmd(expand(arg))
    elseif kind == "shell" then return hl.dsp.exec_cmd(E .. " '" .. arg .. "'")
    elseif kind == "close" then return hl.dsp.window.close()
    elseif kind == "float" then return hl.dsp.window.float({action = "toggle"})
    elseif kind == "fullscreen" then return hl.dsp.window.fullscreen({mode = arg ~= "" and arg or "fullscreen", action = "toggle"})
    elseif kind == "fullscreen_state" then
        local a, b = arg:match("(%d+)%s+(%d+)")
        return hl.dsp.window.fullscreen_state({internal = tonumber(a), client = tonumber(b)})
    elseif kind == "focus_dir" then return hl.dsp.focus({direction = arg})
    elseif kind == "move_dir" then return hl.dsp.window.move({direction = arg})
    elseif kind == "workspace" then return hl.dsp.focus({workspace = tonumber(arg) or arg})
    elseif kind == "movews" then return hl.dsp.window.move({workspace = tonumber(arg) or arg, follow = true})
    elseif kind == "movews_silent" then return hl.dsp.window.move({workspace = tonumber(arg) or arg, follow = false})
    elseif kind == "movespecial" then return hl.dsp.window.move({workspace = arg, follow = false})
    elseif kind == "movews_plain" then return hl.dsp.window.move({workspace = tonumber(arg) or arg})
    elseif kind == "special" then return hl.dsp.workspace.toggle_special(arg)
    elseif kind == "drag" then return hl.dsp.window.drag()
    elseif kind == "resize" then return hl.dsp.window.resize()
    elseif kind == "layout" then return hl.dsp.layout(arg)
    elseif kind == "lua" then
        local chunk = load("return " .. arg)
        return chunk and chunk()
    end
end

-- flags -> the options of hl.bind. A description puts the bind in the launcher's key bind list; an alternate (h) stays out of it.
function M.options(flags, desc, opts)
    opts = opts or {}
    local function has(c) return flags:find(c, 1, true) ~= nil end
    opts.locked, opts.repeating, opts.release, opts.mouse, opts.non_consuming = has("l") or nil, has("r") or nil, has("e") or nil, has("m") or nil, has("n") or nil
    opts.description = not has("h") and desc ~= "" and desc or nil
    return opts
end

-- While Tools > Keybinds listens for a new shortcut, the compositor must not act on the keys: this submap has no binds, so every key reaches the
-- window. Ctrl+Alt+Escape always leaves it (also if Tools stopped without doing it).
function M.capture()
    hl.define_submap("capture", function()
        hl.bind("CTRL + ALT + Escape", hl.dsp.submap("reset"))
    end)
end

return M
