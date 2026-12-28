"""Every look a built-in preset has can be made by hand in Settings: each key has a control there, and that control reaches the value.
Run: python3 -I tests/test_preset_settings.py"""
import glob
import json
import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
settings = open(ROOT + "/src/settings.cpp", encoding="utf-8").read()
looks = open(ROOT + "/src/widgetlooks.h", encoding="utf-8").read()
hypr = re.search(r"^HYPR = \{(.*?)^\}", open(ROOT + "/scripts/presets.py", encoding="utf-8").read(), re.S | re.M)[1]
HYPR = dict(re.findall(r'"(\w+)": \("([\w:]+)"', hypr))

rows = {}
for kind, key, rest in re.findall(r'^\s*\{(\w+), "([\w:]+)", "(.*(?:\n\s+\{(?:\{|"[\w-]+", ").*)*)', settings, re.M):
    rows.setdefault(key, []).append((kind, rest))
shapes = set(re.findall(r'"(\w+)"', re.search(r"cwpShapeOpts\(\) \{.*?\}\)", settings, re.S)[0]))
EDITED_ELSEWHERE = {"layout", "sideLayout"}  # the Widgets editor
NEUTRAL = {"groupFree": "", "groupLooks": "", "dividerLooks": "", "islandView": "media"}  # what they are anyway: a preset only clears them


def reaches(key, value) -> bool:
    for kind, rest in rows.get(key, []):
        if kind == "Slider":
            low, high, step = map(int, re.search(r"\{\}, (\d+), (\d+), (\d+)", rest).groups())
            if low <= int(value) <= high and (int(value) - low) % step == 0:
                return True
        elif kind == "Toggle":
            if str(value) in ("0", "1"):
                return True
        elif kind in ("Choice", "Swatch", "StyleCards", "Scheme", "Split", "IconStyle"):
            if str(value) in (shapes if "cwpShapeOpts()" in rest else re.findall(r'\{"([\w-]*)", "', rest)) or not re.search(r'\{"', rest) and "cwpShapeOpts()" not in rest:
                return True  # (without a list in the row: cards made from the shell's own files)
        else:  # typed, or picked from cards
            return True
    return False


bad = set()
for path in glob.glob(ROOT + "/presets/*.json") + glob.glob(ROOT + "/presets/bars/*.json"):
    preset = json.load(open(path, encoding="utf-8"))
    for key, value in preset.items():
        if key in EDITED_ELSEWHERE or key == "_preset" or NEUTRAL.get(key) == value:
            continue
        if key == "_hypr":
            bad |= {(k, str(v)) for k, v in value.items() if not reaches("hypr:" + HYPR[k], v)}
        elif key in ("widgetStyles", "sideWidgetStyles", "barClock"):
            for pair in (["clock=" + value] if key == "barClock" else filter(None, value.split(","))):
                mod, look = pair.split("=")
                if '{"%s", "' % mod not in looks or '"%s"' % look not in looks:
                    bad.add((key, pair))
        elif not (value == "" and key.startswith("theme")) and not reaches(key, value):
            bad.add((key, str(value)))
assert 'std::string("look:") + w.mod' in settings
assert not bad, "Settings can not make these: %s" % sorted(bad)
print("ok")
