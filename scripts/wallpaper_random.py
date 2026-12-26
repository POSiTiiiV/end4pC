#!/usr/bin/env python3
"""Random wallpaper from the chosen folders (subfolders included) and file types; none chosen = all. Shared with end4-pC (states.json).

  wallpaper_random.py                    pick one and apply it (Super+Shift+W)
  wallpaper_random.py pick               print it for the picker instead: "wallpaper<TAB>PATH"
  wallpaper_random.py chips [OPEN_DIR]   the choices, for the picker's panel; OPEN_DIR can be added
  wallpaper_random.py chip TYPE [OPEN_DIR]  toggle one: type:image, dir:/path, type: or dir: alone = all
  wallpaper_random.py folders DIR...     set the folders
  wallpaper_random.py one                like pick, whatever the collage has
  wallpaper_random.py tiles              the tiles of the collage that are set to random, all of them when none is (the picks do this when the collage is on)
  wallpaper_random.py tile ID            only that tile
  wallpaper_random.py layout TREE        set this layout, with pictures on its random tiles that have none
"""
import fcntl
import json
import os
import random
import re
import subprocess
import sys

KINDS = {"image": (".jpg", ".jpeg", ".png", ".webp"), "gif": (".gif",), "video": (".mp4", ".mkv", ".webm", ".mov")}
STATE = os.path.expanduser("~/.local/state/quickshell/states.json")
SHELL = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "build", "end4pC")


def root():
    try:
        with open(os.path.expanduser("~/.local/share/end4pC/config.json")) as f:
            return os.path.expanduser(json.load(f)["wallpaperDir"])
    except (OSError, ValueError, KeyError):
        return os.path.expanduser("~/Pictures/Wallpapers")


def pool(folders, types):
    ext = tuple(e for kind, exts in KINDS.items() if not types or kind in types for e in exts)
    return sorted({os.path.join(d, n) for top in folders for d, _, names in os.walk(top) for n in names if n.lower().endswith(ext)})


def toggle(saved, chip):
    kind, _, value = chip.partition(":")
    key = "types" if kind == "type" else "folders"
    old = saved.get(key) or []
    if key == "folders" and value and value not in old:  # a folder has all that is under it: choosing one inside it (or around it) replaces it
        old = [v for v in old if not value.startswith(v + "/") and not v.startswith(value + "/")]
    saved[key] = [] if not value else [v for v in old if v != value] if value in old else old + [value]
    return saved


def set_folders(state, folders):
    """No folders = every wallpaper."""
    missing = [d for d in folders if not os.path.isdir(d)]
    if missing:
        sys.exit("not a folder: " + ", ".join(missing))
    state.setdefault("wallpaperRandom", {})["folders"] = [os.path.abspath(d) for d in folders]
    return state


def chips(saved, top, open_dir):
    folders, types = saved.get("folders") or [], saved.get("types") or []
    subs = sorted(e.path for e in os.scandir(top) if e.is_dir() and not e.name.startswith("."))
    label = lambda d: os.path.relpath(d, top) if d.startswith(top + "/") else d.replace(os.path.expanduser("~"), "~", 1)
    rows = [("pick", "Pick random", True), ("done", "Done", False), ("sep", "", 0), ("type:", "All types", not types), ("type:image", "Images", "image" in types), ("type:gif", "GIFs", "gif" in types),
            ("type:video", "Videos", "video" in types), ("sep", "", 0), ("dir:", "All folders", not folders)]
    rows += [("dir:" + d, label(d), d in folders) for d in subs + [d for d in folders if d not in subs]]
    if open_dir and open_dir != top and open_dir not in folders + subs:
        rows.append(("dir:" + open_dir, f"+ Add the open folder ({label(open_dir)})", False))
    return rows


def shuffle_tiles(node, files, only=None):
    """Gives the random tiles ("rnd") pictures from `files`, all different while they last. True when something changed.
    only: None = all of them (every tile when none is random), an id = that tile, "empty" = those without a picture."""
    leaves, todo = [], [node]
    while todo:
        n = todo.pop()
        if n["t"] == "leaf":
            leaves.append(n)
        else:
            todo += [n["a"], n["b"]]
    turn = [n for n in leaves if n.get("rnd") and (not n.get("img") if only == "empty" else only in (None, n["id"]))]
    turn = turn or (leaves if only is None else [])
    fresh = [f for f in files if f not in {n.get("img") for n in leaves}] or files
    if not turn or not files:
        return False
    picks = random.sample(fresh, min(len(turn), len(fresh)))
    for i, n in enumerate(turn):
        n["img"] = picks[i % len(picks)]
        for key in "xyz":  # (the part of the old picture that was seen)
            n.pop(key, None)
    return True


def shuffle_collage(files, only=None, layout=None):
    """Returns the pictures now on the tiles, so the wallpaper itself can be another one."""
    lock = open(STATE + ".collage-lock", "w")  # two shuffles at once: the second starts from what the first made
    fcntl.flock(lock, fcntl.LOCK_EX)
    try:
        with open(os.path.expanduser("~/.local/share/end4pC/config.json")) as f:
            config = json.load(f)
        tree = json.loads(layout or config["collageTree"])
    except (OSError, ValueError, KeyError):
        return set()
    if (config.get("collage") or only) and shuffle_tiles(tree, files, only) or layout:
        subprocess.run([SHELL, "set collageTree " + json.dumps(tree, ensure_ascii=False, separators=(",", ":"))])
    return {n for n in re.findall(r'"img": "([^"]+)"', json.dumps(tree, ensure_ascii=False))} if config.get("collage") else set()


def main(a):
    try:
        with open(STATE) as f:
            state = json.load(f)
    except FileNotFoundError:
        state = {}
    saved = state.setdefault("wallpaperRandom", {})
    top = root()
    if a[:1] in (["folders"], ["chip"]):
        if a[0] == "folders":
            set_folders(state, a[1:])
        else:
            toggle(saved, a[1])
        with open(STATE + ".part", "w") as f:
            json.dump(state, f, indent=4, ensure_ascii=False)
        os.replace(STATE + ".part", STATE)
        if a[0] == "folders":
            return
    files = pool(saved.get("folders") or [top], saved.get("types") or [])
    if a[:1] in (["chips"], ["chip"]):
        open_dir = (a[2:] if a[0] == "chip" else a[1:]) or [""]
        for kind, label, on in chips(saved, top, open_dir[0]):
            print("chip", kind, label, int(on), sep="\t")
        print("status", f"{len(files)} wallpapers for Shuffle and Super+Shift+W", sep="\t")
        return
    now, on_tiles = "", set()
    if a[:1] in ([], ["pick"], ["one"], ["tiles"], ["tile"], ["layout"]):
        now = subprocess.run([SHELL, "wallpaper"], capture_output=True, text=True).stdout.strip()
        images = [f for f in pool(saved.get("folders") or [top], ["image"]) if f != now]
    if a[:1] in ([], ["pick"], ["tiles"], ["tile"], ["layout"]):
        on_tiles = shuffle_collage(images, int(a[1]) if a[:1] == ["tile"] else "empty" if a[:1] == ["layout"] else None, a[1] if a[:1] == ["layout"] else None)
    if on_tiles or a[:1] in (["tiles"], ["tile"], ["layout"]):  # (with a collage on, the starred tile is the wallpaper)
        return
    files = [f for f in files if f != now and f not in on_tiles] or [f for f in files if f != now]
    if not files:
        subprocess.run(["notify-send", "-a", "Wallpaper", "No wallpapers to pick from", "Nothing matches the Shuffle choices in the wallpaper picker (right-click Shuffle)."])
    elif a[:1] in (["pick"], ["one"]):
        print("wallpaper", random.choice(files), sep="\t")
    else:
        subprocess.run([SHELL, "applytheme " + random.choice(files)])


if __name__ == "__main__":
    main(sys.argv[1:])
