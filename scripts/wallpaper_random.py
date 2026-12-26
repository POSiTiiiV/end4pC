#!/usr/bin/env python3
"""Random wallpaper from the folders and file types picked in the Quickshell picker (states.json), else all of them."""
import json
import os
import random
import subprocess
import sys

IMAGE = (".jpg", ".jpeg", ".png", ".webp")
VIDEO = (".mp4", ".mkv", ".webm", ".gif")


def pool(folders, types):
    ext = (IMAGE if "image" in types else ()) + (VIDEO if "video" in types else ())
    return [os.path.join(d, n) for top in folders for d, _, names in os.walk(top) for n in names if n.lower().endswith(ext or IMAGE)]


STATE = os.path.expanduser("~/.local/state/quickshell/states.json")


def set_folders(state, folders):
    """No folders = every wallpaper."""
    missing = [d for d in folders if not os.path.isdir(d)]
    if missing:
        sys.exit("not a folder: " + ", ".join(missing))
    state.setdefault("wallpaperRandom", {})["folders"] = [os.path.abspath(d) for d in folders]
    return state


if __name__ == "__main__":
    try:
        with open(STATE) as f:
            state = json.load(f)
    except FileNotFoundError:
        state = {}
    if sys.argv[1:2] == ["folders"]:
        set_folders(state, sys.argv[2:])
        with open(STATE + ".part", "w") as f:
            json.dump(state, f, indent=4, ensure_ascii=False)
        os.replace(STATE + ".part", STATE)
        sys.exit()
    saved = state.get("wallpaperRandom", {})
    files = pool(saved.get("folders") or [os.path.expanduser("~/Pictures/Wallpapers")], saved.get("types") or ["image"])
    if files:
        subprocess.run([os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "build", "end4pC"), "wallpaper " + random.choice(files)])
