#!/usr/bin/env python3
"""wallpaper_fit.py next|reset: change how the wallpaper on screen (a preview too) is fitted, then redraw it."""
import json
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import kpopping_bridge as kp  # noqa: E402

CYCLE = ["fill", "fit", "center", "stretch"]
NAMES = {"fill": "Fill (crop to the screen)", "fit": "Fit (whole image)", "center": "Center (original size)", "stretch": "Stretch"}
FILE = os.path.expanduser("~/.config/illogical-impulse/wallpaper_fit.json")
SHELL = os.path.join(HERE, "..", "build", "end4pC")


def change(fits, path, action, auto="fill"):
    """auto: what Auto shows for this wallpaper, so the first press always changes what you see."""
    if action == "reset":
        fits.pop(path, None)
    else:
        now = fits.get(path) if fits.get(path) in CYCLE else auto
        fits[path] = CYCLE[(CYCLE.index(now) + 1) % 4]
    return fits


def read():
    try:
        with open(FILE) as f:
            return json.load(f)
    except FileNotFoundError:
        return {}


def write(fits):
    with open(FILE + ".part", "w") as f:
        json.dump(fits, f, indent=2, ensure_ascii=False)
    os.replace(FILE + ".part", FILE)


def move(old, new):
    """A saved preview keeps the fit picked for it; new "" just forgets it."""
    fits = read()
    mode = fits.pop(old, None)
    if mode:
        if new:
            fits[new] = mode
        write(fits)


def screen():
    try:
        m = next(m for m in json.loads(subprocess.run(["hyprctl", "-j", "monitors"], capture_output=True, text=True).stdout) if m["focused"])
        return m["width"], m["height"]
    except (OSError, ValueError, StopIteration):
        return kp.DEFAULT_SCREEN


if __name__ == "__main__":
    path = subprocess.run([SHELL, "wallpaper"], capture_output=True, text=True).stdout.strip()
    if not os.path.isfile(path):
        sys.exit("no wallpaper to fit")
    fits = change(read(), path, sys.argv[1], kp.auto_fit(*(kp.image_size(path) or (0, 0)), screen()))
    write(fits)
    subprocess.run([SHELL, "redraw"], stdout=subprocess.DEVNULL)
    subprocess.run(["notify-send", "-a", "Wallpaper", "-t", "1500", "-h", "string:x-canonical-private-synchronous:wallpaper-fit",
                    "Wallpaper fit: " + (NAMES[fits[path]] if path in fits else "back to Auto")])
