#!/usr/bin/env python3
"""The key binds in use, for the cheatsheet: "section NAME" and "bind KEYS<tab>WHAT" lines. From Hyprland itself (binds with a
description, "Section: what it does"), plus the "--#/# KEYS -- Section: what" notes of ~/.config/hypr/custom/keybinds.lua for what
Hyprland cannot describe (gestures, loops)."""
import json
import re
import subprocess
from pathlib import Path

MODS = ((64, "Super"), (4, "Ctrl"), (8, "Alt"), (1, "Shift"))
KEYS = {"slash": "/", "comma": ",", "period": ".", "return": "Enter", "escape": "Esc", "space": "Space", "equal": "+", "minus": "-", "left": "←", "right": "→",
        "up": "↑", "down": "↓", "page_up": "PgUp", "page_down": "PgDn", "mouse:272": "Left drag", "mouse:273": "Right button", "mouse:275": "Mouse back",
        "mouse:276": "Mouse forward", "mouse_up": "Scroll down", "mouse_down": "Scroll up", "super_l": "", "super_r": "", "delete": "Del",
        "xf86audioplay": "Play key", "xf86audiopause": "Pause key", "xf86audionext": "Next key", "xf86audioprev": "Previous key", "xf86audiostop": "Stop key"}
ORDER = ["Shell", "Dashboard", "App", "Window", "Workspace", "Column", "Media", "Wallpaper", "Utilities", "Screen", "Session"]
ENDPC_ONLY = "left sidebar|panel family"  # binds of the old shell that do nothing in this one
SAME = {"Apps": "App", "Widgets": "Wallpaper"}


def keys(mask, key):
    names = [n for bit, n in MODS if mask & bit]
    k = KEYS.get(key.lower(), key.upper() if len(key) == 1 else key)
    return " + ".join(names + [k] if k else names)


def collect(binds, notes):
    rows, seen = [], {}
    for b in binds:
        text = b.get("description", "")
        if not text or b.get("submap"):
            continue
        shown = keys(b["modmask"], b["key"])
        # 1...0 loops: one line, "Focus 1-10"
        if b["key"].isdigit() and re.search(r"\b\d+\b", text):
            text, shown = re.sub(r"\b\d+\b", "1–10", text, count=1), re.sub(r"\d$", "1–0", shown)
        rows.append((shown, text))
    for line in notes.splitlines():
        if m := re.match(r"\s*--#/#\s+(?!binde?\b)(.+?)\s+--\s+(.+)", line):
            rows.append((" + ".join({"SUPER": "Super", "CTRL": "Ctrl", "ALT": "Alt", "SHIFT": "Shift"}.get(w.strip(), w.strip()) for w in m[1].split(" + ")), m[2]))
    sections = {}
    rows = [r for r in rows if not re.search(ENDPC_ONLY, r[1])]
    for shown, text in rows:
        name, _, what = text.partition(": ")
        name, what = (SAME.get(name, name), what) if what else ("Other", text)
        entry = sections.setdefault(name, {}).setdefault(what, [])
        if shown not in entry:
            entry.append(shown)
    order = sorted(sections, key=lambda n: (ORDER.index(n) if n in ORDER else 99, n))
    return [(n, [(what, " or ".join(k)) for what, k in sections[n].items()]) for n in order]


if __name__ == "__main__":
    out = subprocess.run(["hyprctl", "-j", "binds"], capture_output=True, text=True, timeout=5).stdout
    try:
        notes = (Path.home() / ".config/hypr/custom/keybinds.lua").read_text()
    except OSError:
        notes = ""
    for name, rows in collect(json.loads(out or "[]"), notes):
        print("section", name, sep="\t")
        for what, shown in rows:
            print("bind", shown, what, sep="\t")
