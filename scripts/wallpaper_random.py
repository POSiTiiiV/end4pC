#!/usr/bin/env python3
"""Random wallpaper from the folders and file types picked in the Quickshell picker (states.json), else all of them."""
import json
import os
import random
import subprocess

IMAGE = (".jpg", ".jpeg", ".png", ".webp")
VIDEO = (".mp4", ".mkv", ".webm", ".gif")


def pool(folders, types):
    ext = (IMAGE if "image" in types else ()) + (VIDEO if "video" in types else ())
    return [os.path.join(d, n) for top in folders for d, _, names in os.walk(top) for n in names if n.lower().endswith(ext or IMAGE)]


if __name__ == "__main__":
    try:
        with open(os.path.expanduser("~/.local/state/quickshell/states.json")) as f:
            saved = json.load(f)["wallpaperRandom"]
    except (OSError, ValueError, KeyError):
        saved = {}
    files = pool(saved.get("folders") or [os.path.expanduser("~/Pictures/Wallpapers")], saved.get("types") or ["image"])
    if files:
        subprocess.run([os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "build", "end4pC"), "wallpaper " + random.choice(files)])
