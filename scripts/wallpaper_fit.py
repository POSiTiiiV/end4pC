#!/usr/bin/env python3
"""wallpaper_fit.py next|reset: change how the current wallpaper is fitted, then redraw it."""
import json
import os
import subprocess
import sys

CYCLE = ["fill", "fit", "center", "stretch"]
FILE = os.path.expanduser("~/.config/illogical-impulse/wallpaper_fit.json")


def change(fits, path, action):
    if action == "reset":
        fits.pop(path, None)
    else:
        fits[path] = CYCLE[(CYCLE.index(fits[path]) + 1) % 4] if fits.get(path) in CYCLE else "fit"
    return fits


if __name__ == "__main__":
    state = os.environ.get("XDG_STATE_HOME") or os.path.expanduser("~/.local/state")
    with open(os.path.join(state, "end4pC", "wallpaper.txt")) as f:
        path = f.readline().strip()
    try:
        with open(FILE) as f:
            fits = json.load(f)
    except FileNotFoundError:
        fits = {}
    with open(FILE + ".part", "w") as f:
        json.dump(change(fits, path, sys.argv[1]), f, indent=2, ensure_ascii=False)
    os.replace(FILE + ".part", FILE)
    subprocess.run([os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "build", "end4pC"), "redraw"])
