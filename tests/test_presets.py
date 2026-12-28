#!/usr/bin/env python3
"""Presets: the built-in ones say only what the shell takes as it is, the one before is always kept, a foreign file can not smuggle anything in.
Run: python3 -I tests/test_presets.py (needs build/end4pC). Everything happens in a temporary home, with a fake hyprctl."""
import glob
import importlib.util
import json
import os
import re
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
home = tempfile.TemporaryDirectory()
H = home.name
os.makedirs(H + "/bin")
with open(H + "/bin/hyprctl", "w") as f:
    f.write('#!/bin/sh\necho "$@" >> "%s/hyprctl.log"\n' % H)
os.chmod(H + "/bin/hyprctl", 0o755)
for k in [k for k in os.environ if k.startswith("XDG_")]:
    del os.environ[k]
os.environ.update(HOME=H, XDG_RUNTIME_DIR=H, PATH=H + "/bin:" + os.environ["PATH"], HYPRLAND_INSTANCE_SIGNATURE="none")
spec = importlib.util.spec_from_file_location("presets", ROOT + "/scripts/presets.py")
P = importlib.util.module_from_spec(spec)
sys.dont_write_bytecode = True
spec.loader.exec_module(P)
P.time.sleep = lambda s: None


def config():
    with open(P.CONFIG, encoding="utf-8") as f:
        return json.load(f)


# ---- the built-in ones
files = sorted(glob.glob(ROOT + "/presets/*.json"))
assert len(files) >= 26
NOT_A_LOOK = P.EXCLUDE | {"wallpaperDir", "videoDir", "collage", "collageTree", "customImagePath", "borderColor", "workspaces", "quickActions", "fontFamily", "widgetsHidden", "language"}
keys = None
for file in files:
    name = os.path.basename(file)[:-5]
    with open(file, encoding="utf-8") as f:
        d = json.load(f)
    assert not NOT_A_LOOK & set(d), (name, NOT_A_LOOK & set(d))
    assert "theme" in d and "colorScheme" in d and "_widgets" not in d and set(d["_preset"]) == {"description", "order"}, name
    assert not d["theme"] or os.path.exists(ROOT + "/schemes/%s.json" % d["theme"]), name
    if d["theme"]:
        chk = subprocess.run([sys.executable, "-I", ROOT + "/matugen/named_scheme.py", "--validate", ROOT + "/schemes/%s.json" % d["theme"]], capture_output=True, text=True)
        assert chk.returncode == 0, (name, chk.stderr.strip())
    keys = keys or set(d)
    assert set(d) == keys, (name, "all set the same settings, so nothing of the one before is left", set(d) ^ keys)
    assert P.shell_refuses(d) == [], (name, P.shell_refuses(d))
bad = {"barStyle": "round", "barOpacity": 300, "widgetStyles": "clock=pill,media=none", "_hypr": {"rounding": 99}}
assert P.shell_refuses(bad) == ["barStyle", "barOpacity", "widgetStyles", "_hypr.rounding"]

# ---- the bar styles
MODULES = set(re.search(r"kModules = \{(.*?)\}", open(ROOT + "/src/parts/01_types.inc", encoding="utf-8").read())[1].replace('"', "").split(", "))
seen = {}
for file in glob.glob(ROOT + "/presets/bars/*.json"):
    name = os.path.basename(file)[:-5]
    with open(file, encoding="utf-8") as f:
        d = json.load(f)
    side = d["_preset"]["positions"] == "left right"
    for pos in d["_preset"]["positions"].split():
        assert pos in ("top", "bottom", "left", "right"), name
        kind = seen.setdefault(pos, set(d))
        assert set(d) - {"islandRounding"} == kind - {"islandRounding"}, (name, set(d) ^ kind)
    assert ("sideLayout" in d) == side and ("layout" in d) != side and not {"barPosition", "theme", "colorMode", "quickActions"} & set(d), name
    mods = [m for lane in d["sideLayout" if side else "layout"].values() for m in lane]
    assert set(mods) <= MODULES and len([m for m in mods if m != "divider"]) == len({m for m in mods if m != "divider"}), name
    assert P.shell_refuses(d) == [], (name, P.shell_refuses(d))
assert set(seen) == {"top", "bottom", "left", "right"}

# ---- a new setup without a config.json
assert P.cmd_apply("Nord") == 0 and config()["theme"] == "nord"
assert P.cmd_undo() == 0 and config() == {}
P.write_config(P.CONFIG, {"theme": "nord", "barPosition": "bottom", "layout": {"left": ["clock"], "center": [], "right": []}})
assert P.cmd_apply("bars/Taskbar") == 0 and config()["theme"] == "nord" and config()["barPosition"] == "bottom" and "docktopanel" in config()["layout"]["center"]
assert P.cmd_undo() == 0 and config()["layout"]["left"] == ["clock"]
for path in [P.CONFIG, P.UNDO, P.APPLIED] + glob.glob(P.PRESETS + "/My look*.json"):
    os.remove(path)

# ---- apply, undo, "My look (date)"
def my_looks():
    return sorted(P.read_preset(os.path.basename(f)[:-5])["barOpacity"] for f in glob.glob(P.PRESETS + "/My look*.json"))


mine = {"barStyle": "hug", "barOpacity": 61, "displayName": "me", "theme": "", "dashTabs": "-notes"}
P.write_json(P.CONFIG, mine)
P.set_widget_state("clock", {"enabled": 1, "size": [200, 100], "pos": [5, 6]})
assert P.cmd_apply("Nord") == 0
assert config()["theme"] == "nord" and config()["displayName"] == "me"
assert P.widget_state("clock")["pos"] == [5, 6]
assert P.cmd_apply("Dracula") == 0 and my_looks() == [61]  # (Nord as it comes is not a look of your own)
assert P.cmd_undo() == 0 and config()["theme"] == "nord"
assert P.cmd_undo() == 0 and config()["theme"] == "dracula" and my_looks() == [61]
P.write_config(P.CONFIG, dict(config(), barOpacity=62))
assert P.cmd_apply("Nord") == 0 and my_looks() == [61, 62]  # (a preset you changed is one, and the first is still there)
first = next(n for n in (os.path.basename(f)[:-5] for f in glob.glob(P.PRESETS + "/My look*.json")) if P.read_preset(n)["barOpacity"] == 61)
P.write_config(P.CONFIG, dict(config(), dashTabs="-ai"))
assert P.cmd_apply(first) == 0 and config() == dict(mine, dashTabs="-ai") and my_looks() == [61, 62]  # (the dashboard's tabs are not part of a look)

# ---- colors from the wallpaper, whatever the preset
assert P.cmd_colors("own") == 0 and config()["theme"] == ""
for name in ("Nord", "Windows 11", "Graphite Mono"):
    want = P.read_preset(name)
    assert P.cmd_apply(name) == 0 and config()["barStyle"] == want["barStyle"] and config()["colorMode"] == want["colorMode"]
    assert (config()["theme"], config().get("accent", ""), config().get("colorScheme", "scheme-tonal-spot")) == ("", "", "scheme-tonal-spot"), name
assert P.cmd_colors("preset") == 0 and P.cmd_apply("Nord") == 0 and config()["theme"] == "nord"
P.write_config(P.CONFIG, mine)
assert not os.path.exists(P.LOOK)  # the windows are left alone as long as the switch is off

# ---- the built-in ones can not be changed; one of yours with the same name wins
assert P.cmd_overwrite("Nord") == 1 and P.cmd_remove("Nord") == 1 and P.cmd_rename("Nord", "x") == 1
assert P.cmd_save("Nord, mine") == 0 and P.read_preset("Nord")["barOpacity"] == 61
assert P.cmd_remove("Nord") == 0 and P.read_preset("Nord")["theme"] == "nord"

# ---- the windows
assert P.cmd_windows("on") == 0
assert P.cmd_apply("Tokyo Night") == 0
want = P.read_preset("Tokyo Night")["_hypr"]
look = P.current_look()
assert {k: v[:7] if isinstance(v, str) else v for k, v in look.items()} == want
assert P.cmd_undo() == 0 and not os.path.exists(P.LOOK)
assert P.cmd_undo() == 0 and P.current_look() == look
subprocess.run([sys.executable, ROOT + "/scripts/hyprconf.py", "--set", "decoration:rounding", "3"], check=True)
assert "rounding" not in P.current_look() and "gapsIn" in P.current_look()  # changed by hand in Settings: that wins
assert P.cmd_windows("off") == 0 and not os.path.exists(P.LOOK)
assert P.hypr_options({"rounding": True, "border": "1", "active": '#fff"', "gapsIn": -1}) == []

# ---- the older shell's files
old = {
    "appearance": {"palette": {"type": "auto", "namedScheme": "nord", "namedSchemePrimary": "../x", "accentColor": '#112233", "terminal": "evil'},
                   "transparency": {"enable": True, "backgroundTransparency": 0.25}, "uiBackground": ["oled"], "fakeScreenRounding": 1},
    "bar": {"cornerStyle": 3, "borderless": "pills", "vertical": False, "bottom": True, "frameThickness": 1e999, "showFrame": True, "groupColor": "primaryContainer",
            "layouts": {"leftLayout": ["avatar", 'x"]', 7], "middleLayout": ["dynamicIsland", "workspaces"], "rightLayout": ["systemIcons", "clockWidget", "clockWidget"]},
            "workspaces": {"shown": 5, "style": "ticks", "numberMap": ["I"]}, "utilButtons": {"showColorPicker": True, "showMicToggle": "yes"}},
    "background": {"wallpaperPath": "/etc/passwd", "wallpaperAnimation": "shatter", "widgets": {"clock": {"style": "cookie", "cookie": {"sides": 900}}}},
    "hyprland": {"decoration": {"rounding": 22, "blur": {"size": 4, "passes": True}}, "general": {"gapsIn": float("nan")}},
}
new, lost = P.convert(old)
assert new["workspaces"] == 5  # (also the name of a widget)
assert P.shell_refuses(new) == []
assert (new["theme"], new["themePrimary"], new["accent"], new["barOpacity"], new["barStyle"], new["barPosition"], new["groupColor"]) == ("nord", "", "", 75, "island", "bottom", "primary_container")
assert new["layout"] == {"left": ["avatar"], "center": [], "right": ["workspaces", "volume", "network", "notifications", "clock"]} and new["dynamicIsland"] == 1
assert new["quickActions"] == "picker" and new["workspaceNumbers"] == "roman" and new["_hypr"] == {"rounding": 22, "blurSize": 4}
assert "passwd" not in json.dumps(new) + str(lost) and any("shatter" in l for l in lost) and any("frameThickness" in l for l in lost)
with open(H + "/Nord.json", "w") as f:
    json.dump({"bar": old["bar"], "appearance": {}}, f)
assert P.cmd_import(H + "/Nord.json") == 0 and P.read_preset("Nord (imported)")["barStyle"] == "island" and P.read_preset("Nord")["barStyle"] == "float"
for junk in (b"[1]", b"\xff\xfe", b"{", b"[" * 100000, b'{"a":"' + b"x" * P.MAX_FILE + b'"}', b"{}"):
    with open(H + "/junk.json", "wb") as f:
        f.write(junk)
    assert P.cmd_import(H + "/junk.json") == 1
    assert not os.path.exists(P.preset_path("junk"))
print("ok: %d built-in presets" % len(files))
