#!/usr/bin/env python3
"""hyprland/live-binds.lua: lists the binds a Lua setup makes and puts the changes of Tools > Keybinds on top. With a stand-in for Hyprland."""
import os
import pathlib
import shutil
import subprocess
import tempfile

repo = pathlib.Path(__file__).resolve().parent.parent
lua = next((p for p in map(shutil.which, ("lua5.5", "lua5.4", "lua")) if p), None)
if not lua:
    print("skipped: no lua")
    raise SystemExit
SETUP = r'''
bound = {}
local function norm(k) return (k:lower():gsub("%s", "")) end
local function act(name) return function(...) return { name = name, args = { ... } } end end
hl = { dsp = { exec_cmd = act("exec"), focus = act("focus"), layout = act("layout"), submap = act("submap"), global = act("global"),
               window = { close = act("close"), move = act("move"), drag = act("drag"), pin = act("pin"), fullscreen = act("fullscreen") }, workspace = { toggle_special = act("special") } } }
hl.bind = function(k, a, o) if k:find("nokey") then return nil end bound[#bound + 1] = { k = norm(k), a = a, o = o or {} } return {} end
hl.unbind = function(k) for i = #bound, 1, -1 do if bound[i].k == norm(k) then table.remove(bound, i) end end end
hl.define_submap = function(_, f) local keep = bound; bound = {}; f(); bound = keep end
local binds = dofile(os.getenv("REPO") .. "/hyprland/live-binds.lua")
hl.bind("SUPER+Q", hl.dsp.window.close(), { description = "Window: Close" })
hl.unbind("SUPER + Q")
hl.bind("SUPER + Q", hl.dsp.exec_cmd("kitty"), { description = "App: Terminal" })
hl.bind("SHIFT + SUPER + Z", hl.dsp.window.pin(), { description = "Window: Pin", locked = true })
hl.bind("SUPER + D", hl.dsp.exec_cmd("if pgrep -x end4pC >/dev/null; then $HOME/.config/end4pC/build/end4pC 'dashboard toggle'; else old; fi"), { description = "Shell: Dashboard" })
hl.bind("SUPER + P", function() end, { description = "One" })
hl.bind("SUPER + P", hl.dsp.window.move({ direction = "left" }))
hl.define_submap("vm", function() hl.bind("SUPER + F1", hl.dsp.window.close()) end)
binds.finish()
for _, b in ipairs(bound) do print(b.k, type(b.a) == "table" and b.a.name or "function", type(b.a) == "table" and tostring(b.a.args[1]) or "", b.o.description or "-", b.o.locked and "l" or "") end
'''


def run(changes):
    with tempfile.TemporaryDirectory() as home:
        cfg = pathlib.Path(home, ".config/hypr")
        cfg.mkdir(parents=True)
        (cfg / "keybind-changes.tsv").write_text("".join("\t".join(c) + "\n" for c in changes))
        env = {"HOME": home, "REPO": str(repo), "PATH": os.environ["PATH"]}
        out = subprocess.run([lua, "-e", SETUP], env=env, capture_output=True, text=True, check=False)
        assert out.returncode == 0, out.stderr
        listed = pathlib.Path(home, ".local/state/end4pC/live-binds.tsv").read_text().splitlines()
        return [l.split("\t") for l in out.stdout.splitlines()], [l.split("\t") for l in listed]


bound, listed = run([])
assert [b[0] for b in bound] == ["super+q", "shift+super+z", "super+d", "super+p", "super+p"], bound
assert listed == [["super + q", "App: Terminal", "SUPER + Q", "exec", "kitty", "App: Terminal", "", ""],
                  ["super + shift + z", "Window: Pin", "SUPER + SHIFT + Z", "action", "window.pin", "Window: Pin", "l", ""],
                  ["super + d", "Shell: Dashboard", "SUPER + D", "shell", "dashboard toggle", "Shell: Dashboard", "", ""],
                  ["super + p", "One", "SUPER + P", "function", "", "One", "", ""], ["super + p", "", "SUPER + P", "move_dir", "l", "", "h", ""]], listed

bound, listed = run([["super + shift + z", "Window: Pin", "SUPER + F2", "=", "", "Window: Stick", "l"],    # moved and renamed, the action stays
                     ["super + p", "One", "SUPER + P", "=", "", "One", "d"],                               # off; the other bind on Super+P stays
                     ["super + q", "App: Terminal", "SUPER + Q", "exec", "foot", "App: Terminal", ""],     # another command
                     ["super + d", "Shell: Dashboard", "SUPER + nokey", "=", "", "Shell: Dashboard", ""],  # a key that does not exist: the old one stays
                     ["super + x", "Gone", "SUPER + F3", "=", "", "Gone", ""],                             # no longer in the files: ignored
                     ["", "", "SUPER + F4", "shell", "tools", "Custom: Mine", ""]])                        # a new one
by = {(b[0], b[3]): b for b in bound}
assert set(by) == {("super+f2", "Window: Stick"), ("super+p", "-"), ("super+q", "App: Terminal"), ("super+d", "Shell: Dashboard"), ("super+f4", "Custom: Mine")}, bound
assert by["super+f2", "Window: Stick"][1] == "pin" and by["super+f2", "Window: Stick"][4] == "l" and by["super+q", "App: Terminal"][2] == "foot"
assert by["super+f4", "Custom: Mine"][2].endswith("build/end4pC 'tools'")
assert [(l[0], l[6], l[7]) for l in listed] == [("super + q", "", "changed"), ("super + shift + z", "l", "kept"), ("super + d", "", ""), ("super + p", "d", "kept"), ("super + p", "h", ""), ("", "", "changed")], listed
print("ok")
