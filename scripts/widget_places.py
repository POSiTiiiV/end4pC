#!/usr/bin/env python3
"""Desktop widgets per wallpaper: which are on, where and how big. The shell runs it when the wallpaper changes.
   sync OLD MODE [ALWAYS]    save the desktop for the wallpaper it was laid out on, then lay it out for the one shown now
   rearrange MODE [ALWAYS]   a new layout for the wallpaper shown now
MODE: 1 = new wallpapers keep the widgets that are on, in new spots; 2 = they also get a choice of 3-5 widgets, ALWAYS (names) among them.
A wallpaper seen before gets its own layout back; new spots keep off people and busy parts (least_busy_region.py)."""
import fcntl
import json
import os
import random
import subprocess
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
HOME = Path.home()
STORE = Path(os.environ.get("XDG_STATE_HOME") or HOME / ".local/state") / "end4pC/widget-places.json"
SHELL = str(HERE.parent / "build/end4pC")
GLIDE = 0.8  # seconds the shell needs to move the widgets (kDeskGlideSeconds and a little)


def ipc(command):
    return subprocess.run([SHELL, command], capture_output=True, text=True, timeout=5).stdout.strip()


def parse(text):
    """`widgets list`: "screen KEY GAP", then "NAME ON W H LEFT TOP MINW MINH MAXW MAXH RESIZABLE" lines."""
    key, widgets = "", {}
    for line in text.splitlines():
        f = line.split()
        if f[:1] == ["screen"] and len(f) > 1:
            key = f[1]
        elif len(f) == 11:
            widgets[f[0]] = dict(zip(("on", "w", "h", "l", "t", "minW", "minH", "maxW", "maxH", "resizable"), map(int, f[1:])))
    return key, widgets


def layout_of(widgets):
    return {n: [w["w"], w["h"], w["l"], w["t"]] for n, w in widgets.items() if w["on"] and w["l"] >= 0}


def sizes(w):
    """The sizes to try for a widget: as it is, and a few well between its smallest (cramped) and largest."""
    out = [[w["w"], w["h"]]]
    if w["resizable"]:
        for a, b in ((0.2, 0.2), (0.35, 0.35), (0.45, 0.2), (0.15, 0.4)):
            out.append([round(w["minW"] + a * (w["maxW"] - w["minW"])), round(w["minH"] + b * (w["maxH"] - w["minH"]))])
    return out


def choose(widgets, layouts, always, rng=random):
    """Mode 2 on a new wallpaper: ALWAYS plus others that were on on some wallpaper, 3-5 in all. (names, the ones that may be left out)"""
    always = [n for n in always if n in widgets]
    used = {n for l in layouts for n in l} | {n for n, w in widgets.items() if w["on"]}
    pool = [n for n in widgets if n in used and n not in always]
    rng.shuffle(pool)
    extra = pool[:max(0, rng.randint(3, 5) - len(always))]
    return always + extra, extra


def place(image, names, optional, widgets):
    """{name: [w, h, l, t]} from least_busy_region.py, or None when it cannot run (no OpenCV, unreadable picture)."""
    monitors = json.loads(subprocess.run(["hyprctl", "-j", "monitors"], capture_output=True, text=True, timeout=5).stdout or "[]")
    screen = parse(ipc("widgets list"))[0].split("@")[0]
    mon = next((m for m in monitors if m["name"] == screen), monitors[0] if monitors else None)
    if not mon or not names:
        return None
    turned = mon.get("transform", 0) % 2
    w, h = (round(mon[k] / mon["scale"]) for k in (("height", "width") if turned else ("width", "height")))
    left, top, right, bottom = mon["reserved"]
    options = {n: sizes(widgets[n]) for n in names}
    request = {"widgets": [{"w": options[n][0][0], "h": options[n][0][1], "sizes": options[n], "alone": n == "clock", "optional": n in optional}
                           for n in names],
               "reserved": {"left": left, "top": top, "right": right, "bottom": bottom}}
    venv = HOME / ".local/state/quickshell/.venv/bin/python"
    done = subprocess.run([str(venv) if venv.exists() else "python3", str(HERE / "least_busy_region.py"), "--layout", image, str(w), str(h),
                           json.dumps(request)], capture_output=True, text=True, timeout=30)
    if done.returncode:
        return None
    out = {}
    for n, r in zip(names, json.loads(done.stdout)):
        if r.get("drop"):
            continue
        sw, sh = options[n][r.get("look", 0)]
        out[n] = [sw, sh, max(0, r["center_x"] - sw // 2 - left), max(0, r["center_y"] - sh // 2 - top)]  # (the shell counts from beside the bar)
    return out


def commands(target, widgets):
    out = [f"widget {n} off" for n, w in widgets.items() if w["on"] and n not in target]
    for n, spot in target.items():
        if n in widgets and not (widgets[n]["on"] and layout_of({n: widgets[n]}).get(n) == spot):
            out.append(f"widget {n} {'move' if widgets[n]['on'] else 'on'} " + " ".join(map(str, spot)))
    return out


def load():
    try:
        return json.loads(STORE.read_text())
    except FileNotFoundError:
        return {"on": "", "walls": {}}


def store(data):
    tmp = STORE.with_suffix(".tmp")
    tmp.write_text(json.dumps(data, indent=1, ensure_ascii=False))
    tmp.replace(STORE)


def locked():
    STORE.parent.mkdir(parents=True, exist_ok=True)
    lock = open(STORE.with_suffix(".lock"), "w")
    fcntl.flock(lock, fcntl.LOCK_EX)
    return lock


def move(old, new):
    """A previewed photo was kept: its layout goes with the saved file ("" forgets it)."""
    with locked():
        try:
            data = load()
        except ValueError:
            return  # (a damaged file is left as it is; the photo is still kept)
        if (spot := data["walls"].pop(old, None)) and new:
            data["walls"][new] = spot
        if data["on"] == old:
            data["on"] = new
        store(data)


def main(verb, args):
    with locked():
        data = load()
        wall = ipc("wallpaper")
        key, widgets = parse(ipc("widgets list"))
        if not wall or not key:
            return
        if verb == "sync":
            old = data["on"] or args[0]
            args = args[1:]
            if old == wall:
                return
            if old:
                data["walls"].setdefault(old, {})[key] = layout_of(widgets)
        mode, always = int(args[0]), (args[1].replace(",", " ").split() if len(args) > 1 else [])
        target = data["walls"].get(wall, {}).get(key) if verb == "sync" else None
        if target is None:
            layouts = [l for w in data["walls"].values() for l in w.values()]
            names, optional = choose(widgets, layouts, always) if mode == 2 else ([n for n, w in widgets.items() if w["on"]], [])
            target = place(wall, names, optional, widgets)
        if target is not None:
            for c in commands(target, widgets):
                ipc(c)
            time.sleep(GLIDE)
            widgets = parse(ipc("widgets list"))[1]
        if ipc("wallpaper") == wall:  # (it changed meanwhile: that change's own run is waiting for the lock)
            data["walls"].setdefault(wall, {})[key] = layout_of(widgets)
        data["on"] = wall
        store(data)


if __name__ == "__main__":
    if len(sys.argv) < 3 or sys.argv[1] not in ("sync", "rearrange"):
        sys.exit(__doc__)
    main(sys.argv[1], sys.argv[2:])
