#!/usr/bin/env python3
"""Local presets for end4pC: a preset is a snapshot of the look of the shell (config.json) and of the wallpaper.

  presets.py --list                      one line per preset: name TAB description TAB wallpaper TAB mode TAB scheme TAB theme TAB user|builtin
  presets.py --save "NAME[, DESCRIPTION]"  snapshot the shell as it is now (a name that exists is overwritten)
  presets.py --overwrite NAME            snapshot again, keeping the description
  presets.py --remove NAME
  presets.py --rename OLD NEW
  presets.py --apply NAME                put the preset's settings in config.json (the shell reloads it), set its wallpaper and
                                         show the desktop widgets it had (and hide the others), where they were
  presets.py --undo                      back to the look from before the last --apply (or --undo)
  presets.py --windows on|off            whether a preset also changes the windows (its "_hypr" part: rounding, gaps, border, blur). Off by default;
                                         turning it off puts the windows back (scripts/hyprconf.py --look-clear)
  presets.py --colors own|preset         own: a preset leaves the colors alone, they keep coming from the wallpaper (--undo still brings back a whole look)
  presets.py --import FILE|NAME          make a preset out of one of the older shell (end4-pC): a file, or the name of one in the community
                                         collection, which is downloaded. Prints the new name, then a line for each thing not carried over
  presets.py --community                 the presets of that collection: name TAB author
  presets.py --preview NAME              downloads the picture of one of them and prints where it is (Settings shrinks it and removes it)

Presets live in ~/.local/share/end4pC/presets/NAME.json, the ones that come with the shell in the project's presets/ folder (a file of yours with the
same name wins; they can not be changed or deleted). presets/bars/ has styles for the bar alone, one is applied with --apply bars/NAME. A preset may have only some of the settings: the others stay as they are. Only the look is saved: what belongs to this machine or to the person
(language, units, weather city, pinned apps, volume limits, the terminal, ...) is left out, so a preset never changes those.
"""
import http.client
import json
import os
import re
import shutil
import socket
import subprocess
import sys
import tempfile
import time
import urllib.parse
import urllib.request

DATA = os.environ.get("XDG_DATA_HOME") or os.path.expanduser("~/.local/share")
STATE = os.environ.get("XDG_STATE_HOME") or os.path.expanduser("~/.local/state")
CONFIG = DATA + "/end4pC/config.json"
PRESETS = DATA + "/end4pC/presets"
PROJECT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILTIN = PROJECT + "/presets"
UNDO = STATE + "/end4pC/preset-undo.json"
WINDOWS = DATA + "/end4pC/preset-windows"  # this file exists: presets change the windows too
OWN_COLORS = DATA + "/end4pC/preset-own-colors"  # this file exists: presets leave the colors to the wallpaper
COLORS = {"theme", "themePrimary", "themeSecondary", "themeTertiary", "accent", "colorScheme"}
APPLIED = STATE + "/end4pC/preset-applied.json"  # what the last preset set
LOOK = os.path.expanduser("~/.local/state/end4pC/hypr-look.lua")  # written by scripts/hyprconf.py --look
WALLPAPER_FILE = STATE + "/end4pC/wallpaper.txt"
WIDGETS = ["todo", "weather", "player", "resources", "calendar", "clock", "usercard", "image", "timercards"]  # Each widget keeps its state in ~/.local/state/end4pC/NAME.txt

# Keys of config.json that are not part of the look.
EXCLUDE = {
    "language", "clock24", "volumeMax", "volumeStep", "batteryLow", "batteryCritical", "batteryNotify",
    "peripheralNotify", "peripheralLow", "peripheralCritical", "unlockKeyring", "lockOnStart",
    "screenshotCopy", "screenshotWindows", "recordAudio", "recordDesktop", "recordFps", "recordEditorCompatible", "screenshotDir", "recordDir",
    "notificationTimeout", "doNotDisturb", "keepAwake", "updatesEnable", "updatesAur", "updatesFlatpak", "updatesInterval",
    "weatherCity", "weatherInterval", "weatherUnit", "weatherWindUnit", "preferredPlayer", "terminal", "worldClocks", "searchEngine",
    "lyricsProvider", "aiClaude", "aiCodex", "aiCodexResetFormat", "aiTokenLimit", "avatarPath", "avatarPicture", "dockPinned",
    "trayExceptions", "barScreens", "widgetScreen",
    "displayName", "scoreSite", "scoreOdds",
    "dashTabs", "hiddenToolsTabs", "toolsTabOrder", "launcherGrid", "launcherFiles", "islandClick", "islandLyrics", "wallpaperDir", "videoDir", "prepareWallpapers",
}

# The "_hypr" part of a preset: Hyprland's option, and the range of the number (none: a color, #rrggbb or #rrggbbaa).
HYPR = {
    "rounding": ("decoration:rounding", 0, 40), "gapsIn": ("general:gaps_in", 0, 30), "gapsOut": ("general:gaps_out", 0, 60),
    "border": ("general:border_size", 0, 10), "blurSize": ("decoration:blur:size", 1, 20), "blurPasses": ("decoration:blur:passes", 1, 8),
    "active": ("general:col:active_border",), "inactive": ("general:col:inactive_border",),
}


def clean_name(raw: str) -> str:
    name = re.sub(r'[\\/:*?"<>|\x00-\x1f]', "-", raw).strip()
    name = re.sub(r"\s+", " ", name)
    return name[:40].strip(" .")


def read_config() -> dict:
    try:
        with open(CONFIG, encoding="utf-8") as f:
            return json.load(f)
    except FileNotFoundError:  # (a new setup has none until the first change: all defaults)
        return {}


def current_wallpaper() -> str:
    try:
        with open(WALLPAPER_FILE, encoding="utf-8") as f:
            return f.readline().strip()
    except OSError:
        return ""


def preset_path(name: str) -> str:
    return os.path.join(PRESETS, name + ".json")


def read_preset(name: str) -> dict:
    path = preset_path(name)
    with open(path if os.path.exists(path) else os.path.join(BUILTIN, name + ".json"), encoding="utf-8") as f:
        return json.load(f)


def write_json(path: str, data: dict) -> None:
    os.makedirs(os.path.dirname(path), exist_ok=True)
    fd, tmp = tempfile.mkstemp(dir=os.path.dirname(path), suffix=".tmp")
    with os.fdopen(fd, "w", encoding="utf-8") as f:
        json.dump(data, f, indent=2, ensure_ascii=False)
        f.write("\n")
    os.replace(tmp, path)


def write_config(path: str, cfg: dict) -> None:
    """The shell reads a setting at the first place its name stands: "workspaces" is one, and also a widget in the layouts, so those go last."""
    write_json(path, dict(sorted(cfg.items(), key=lambda kv: isinstance(kv[1], dict))))


def widget_state(name: str) -> dict:
    """enabled, size and pos of a desktop widget, from its state file (the other lines, like the To-Do items, are not part of a look)."""
    state = {"enabled": 0}
    try:
        with open("%s/end4pC/%s.txt" % (STATE, name), encoding="utf-8") as f:
            for line in f:
                parts = line.rstrip("\n").split("\t")
                if parts[0] == "enabled" and len(parts) > 1:
                    state["enabled"] = 1 if parts[1] == "1" else 0
                elif parts[0] in ("size", "pos") and len(parts) > 2:
                    state[parts[0]] = [int(parts[1]), int(parts[2])]
    except (OSError, ValueError):
        pass
    return state


def set_widget_state(name: str, state: dict) -> None:
    """Writes enabled, size and pos into the widget's state file; every other line stays as it is."""
    path = "%s/end4pC/%s.txt" % (STATE, name)
    try:
        with open(path, encoding="utf-8") as f:
            lines = [l.rstrip("\n") for l in f]
    except OSError:
        lines = []
    wanted = {"enabled": "enabled\t%d" % state.get("enabled", 0)}
    for key in ("size", "pos"):
        if key in state:
            wanted[key] = "%s\t%d\t%d" % (key, state[key][0], state[key][1])
    out = []
    for line in lines:
        key = line.split("\t")[0]
        if key in wanted:
            out.append(wanted.pop(key))
        else:
            out.append(line)
    out = list(wanted.values()) + out
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8") as f:
        f.write("\n".join(out) + "\n")


VIDEO_FILE = STATE + "/end4pC/video-wallpaper.txt"


def current_video() -> str:
    """The video wallpaper that is playing (scripts/video_wallpaper.sh), or "" when the wallpaper is a picture."""
    try:
        with open(VIDEO_FILE, encoding="utf-8") as f:
            return f.readline().strip()
    except OSError:
        return ""


def hypr_options(look: dict) -> list:
    """The "_hypr" part of a preset as KEY VALUE KEY VALUE... for hyprconf.py; what is not a valid value is left out."""
    out = []
    for key, (option, *span) in HYPR.items():
        v = look.get(key)
        if span and type(v) is int and span[0] <= v <= span[1]:
            out += [option, str(v)]
        elif not span and isinstance(v, str) and re.fullmatch(r"#[0-9a-fA-F]{6}([0-9a-fA-F]{2})?", v):
            out += [option, "rgba(%s)" % (v[1:] + "ff")[:8].lower()]
    return out


def current_look() -> dict:
    """The window look of a preset that is on now (what hyprconf.py --look wrote), as a "_hypr" part."""
    look = {}
    try:
        with open(LOOK, encoding="utf-8") as f:
            text = f.read()
    except OSError:
        return look
    for key, (option, *span) in HYPR.items():
        m = re.search(r"\b%s = %s" % (option.split(":")[-1], r"(\d+)" if span else r'"rgba\((\w{8})\)"'), text)
        if m:
            look[key] = int(m[1]) if span else "#" + m[1]
    return look


def set_windows(look: dict, exact: bool) -> None:
    if not os.path.exists(WINDOWS) or not os.environ.get("HYPRLAND_INSTANCE_SIGNATURE"):
        return
    options = hypr_options(look)
    if options or exact:
        subprocess.run([sys.executable, PROJECT + "/scripts/hyprconf.py"] + (["--look"] + options if options else ["--look-clear"]))


def cmd_windows(value: str) -> int:
    if value == "on":
        os.makedirs(os.path.dirname(WINDOWS), exist_ok=True)
        open(WINDOWS, "w").close()
        return 0
    if os.path.exists(WINDOWS):
        set_windows({}, True)
        os.remove(WINDOWS)
    return 0


def cmd_colors(value: str) -> int:
    if value != "own":
        if os.path.exists(OWN_COLORS):
            os.remove(OWN_COLORS)
        return 0
    os.makedirs(os.path.dirname(OWN_COLORS), exist_ok=True)
    open(OWN_COLORS, "w").close()
    cfg = read_config()
    if cfg.get("theme") or cfg.get("accent") or cfg.get("colorScheme") == "scheme-monochrome":  # colors that do not come from the wallpaper
        cfg.update(theme="", accent="")
        if cfg.get("colorScheme") == "scheme-monochrome":
            cfg["colorScheme"] = "scheme-tonal-spot"
        write_config(CONFIG, cfg)
        time.sleep(0.8)  # (as in apply)
        ipc("applytheme ")
    return 0


def snapshot(description: str) -> dict:
    cfg = read_config()
    data = {k: v for k, v in cfg.items() if k not in EXCLUDE and not k.startswith("prefix")}
    data["_widgets"] = {name: widget_state(name) for name in WIDGETS}
    if look := current_look():
        data["_hypr"] = look
    data["_preset"] = {"description": description, "wallpaper": current_wallpaper(), "video": current_video(), "saved": int(time.time())}
    return data


def cmd_list() -> None:
    entries = []
    mine = {f for f in (os.listdir(PRESETS) if os.path.isdir(PRESETS) else []) if f.endswith(".json")}
    ours = {f for f in (os.listdir(BUILTIN) if os.path.isdir(BUILTIN) else []) if f.endswith(".json")} - mine
    for file in list(mine) + list(ours):
        path = os.path.join(PRESETS if file in mine else BUILTIN, file)
        try:
            with open(path, encoding="utf-8") as f:
                data = json.load(f)
        except (OSError, ValueError):
            continue
        meta = data.get("_preset", {})
        entries.append((file in mine, os.path.getmtime(path) if file in mine else -meta.get("order", 99), file[:-5], meta.get("description", ""), meta.get("wallpaper", ""),
                        data.get("colorMode", ""), data.get("colorScheme", ""), data.get("theme", ""), "user" if file in mine else "builtin"))
    for _, _, *fields in sorted(entries, reverse=True):
        print("\t".join(x.replace("\t", " ").replace("\n", " ") for x in fields))


def cmd_save(raw: str) -> int:
    name, _, description = raw.partition(",")
    name = clean_name(name)
    if not name:
        print("empty name", file=sys.stderr)
        return 1
    write_json(preset_path(name), snapshot(description.strip()))
    print(name)
    return 0


def cmd_overwrite(name: str) -> int:
    if not os.path.exists(preset_path(name)):
        return 1
    try:
        description = read_preset(name).get("_preset", {}).get("description", "")
    except (OSError, ValueError):
        description = ""
    write_json(preset_path(name), snapshot(description))
    return 0


def cmd_remove(name: str) -> int:
    try:
        os.remove(preset_path(name))
    except OSError:
        return 1
    return 0


def cmd_rename(old: str, new: str) -> int:
    new = clean_name(new)
    if not new or not os.path.exists(preset_path(old)) or os.path.exists(preset_path(new)):
        return 1
    os.rename(preset_path(old), preset_path(new))
    return 0


def ipc(command: str) -> str:
    path = (os.environ.get("XDG_RUNTIME_DIR") or "/tmp") + "/end4pC.sock"
    try:
        s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        s.settimeout(2)
        s.connect(path)
        s.sendall(command.encode())
        s.shutdown(socket.SHUT_WR)
        reply = b""
        while True:
            chunk = s.recv(512)
            if not chunk:
                break
            reply += chunk
        s.close()
        return reply.decode(errors="replace")
    except OSError:
        return ""


# A widget that is open now and is open in the preset too glides to the preset's place and size (the shell animates it) instead of
# closing and opening again. The clock reshapes itself when its face changes, so it still closes first.
GLIDES = {"todo", "weather", "player", "resources", "calendar", "clock", "usercard", "image", "timercards"}


def glides(name: str, state: dict) -> bool:
    return name in GLIDES and bool(state.get("enabled")) and "size" in state and "pos" in state and bool(widget_state(name)["enabled"])


def close_widgets(widgets: dict) -> list:
    """Closes the open desktop widgets the preset covers, before the settings change: a widget that is open while its face changes
    (the clock's style) reshapes itself and saves that shape, which is not the one the preset has. The ones that glide stay open."""
    todo = [name for name in WIDGETS if name in widgets]
    closed = False
    for name in todo:
        if glides(name, widgets[name]):
            continue
        if widget_state(name)["enabled"]:
            ipc(name + " toggle")
            closed = True
    if closed:
        time.sleep(0.4)
    return todo


def open_widgets(widgets: dict, todo: list, gliding: set) -> None:
    """Shows the widgets the preset had on, in the size and place it saved them, and hides the rest (through the shell: it keeps the
    place in memory, so a changed file would be ignored). The ones that were already open glide to their place."""
    for name in todo:
        state = widgets[name]
        if name in gliding:
            ipc("widget %s move %d %d %d %d" % (name, state["size"][0], state["size"][1], state["pos"][0], state["pos"][1]))
        elif state.get("enabled") and "size" in state and "pos" in state:
            ipc("widget %s on %d %d %d %d" % (name, state["size"][0], state["size"][1], state["pos"][0], state["pos"][1]))
        elif state.get("enabled"):
            ipc("widget %s on" % name)
        else:
            ipc("widget %s off" % name)


def keep_look() -> None:
    """Before a preset changes anything: the present look for --undo, and as a preset too when it is your own (not just what the last preset set)."""
    look = snapshot("Your own look from before you tried presets")
    look["_preset"]["exact"] = True
    try:
        with open(APPLIED, encoding="utf-8") as f:
            applied = json.load(f)
    except (OSError, ValueError):
        applied = None
    if applied is None or any(look.get(k, v) != v for k, v in applied.items()):
        name = first = time.strftime("My look (%d %b, %H.%M)")
        n = 1
        while os.path.exists(preset_path(name)):
            n += 1
            name = f"{first} {n}"
        write_json(preset_path(name), look)
    write_json(UNDO, look)


def cmd_apply(name: str) -> int:
    try:
        preset = read_preset(name)
    except (OSError, ValueError):
        return 1
    keep_look()
    apply(preset)
    return 0


def cmd_undo() -> int:
    try:
        with open(UNDO, encoding="utf-8") as f:
            preset = json.load(f)
    except (OSError, ValueError):
        return 1
    keep_look()
    apply(preset)
    return 0


def apply(preset: dict) -> None:
    meta = preset.pop("_preset", {})
    widgets = preset.pop("_widgets", {})
    gliding = {name for name in WIDGETS if name in widgets and glides(name, widgets[name])}
    todo = close_widgets(widgets)
    cfg = read_config()
    if meta.get("exact"):  # the whole look: a setting that was not in the file then goes back to its default
        cfg = {k: v for k, v in cfg.items() if k in EXCLUDE or k.startswith("prefix")}
    own_colors = os.path.exists(OWN_COLORS) and not meta.get("exact")
    applied = {k: v for k, v in preset.items() if k not in EXCLUDE and not k.startswith("_") and not (own_colors and k in COLORS)}
    cfg.update(applied)
    write_config(CONFIG, cfg)
    write_json(APPLIED, applied)
    if "positions" in meta:  # a bar style (presets/bars): no colors, windows or wallpaper to set
        return
    set_windows({k: v for k, v in preset.get("_hypr", {}).items() if not (own_colors and isinstance(v, str))}, bool(meta.get("exact")))
    wallpaper = meta.get("wallpaper", "")
    video = meta.get("video", "")
    if not video and "/video-stills/" in wallpaper:  # (saved before presets knew about videos: the still remembers its video)
        try:
            with open(wallpaper + ".src", encoding="utf-8") as f:
                video = f.readline().strip()
        except OSError:
            pass
    if video and os.path.exists(video):
        wallpaper = video  # (the shell paints its first frame and plays it; a picture would stop a video)
    time.sleep(0.8)  # The shell reads the new config.json first, then generates the colors for the wallpaper and mode
    ipc("applytheme " + (wallpaper if wallpaper and os.path.exists(wallpaper) else ""))
    open_widgets(widgets, todo, gliding)


# ---------------------------------------------------------------- presets of the older shell (end4-pC)
# Their files come from other people: every value is checked here (a number in its range, a word out of a list), and the result once more by the shell itself.
# They have no license, so nothing of them comes with the project: one is downloaded when you ask for it.

COMMUNITY = "https://raw.githubusercontent.com/pctrade/end4-pCpresets/"
COMMUNITY_CACHE = (os.environ.get("XDG_CACHE_HOME") or os.path.expanduser("~/.cache")) + "/end4pC/community-presets.json"
MAX_FILE = 256 * 1024

OLD_COLORS = {"layer0": "surface", "layer1": "surface_container_low", "layer2": "surface_container", "layer0Border": "outline_variant"}
OLD_COLORS.update({c: re.sub("([A-Z])", r"_\1", c).lower() for c in (
    "primary", "secondary", "tertiary", "primaryContainer", "secondaryContainer", "tertiaryContainer", "surfaceContainerHigh", "surfaceContainerHighest", "outline", "outlineVariant")})
OLD_MODULES = {
    "avatar": ["avatar"], "workspaces": ["workspaces"], "media": ["media"], "activeWindow": ["activewindow"], "bluetooth": ["bluetooth"], "sysTray": ["systray"],
    "clockWidget": ["clock"], "systemIcons": ["volume", "network", "notifications"], "powerButton": ["power"], "utilButtons": ["quickactions"],
    "launcherButton": ["launcher"], "leftSidebarButton": ["tools"], "weatherBar": ["weather"], "batteryIndicator": ["battery"], "resources": ["resources"],
    "visualizer": ["visualizer"], "docktoPanel": ["docktopanel"], "networkSpeed": ["network"], "updatesCount": ["updates"], "hyprlandXkbIndicator": ["keyboard"], "aiUsage": ["aiusage"],
    "divisor": ["divider"], "divider": ["divider"], "dynamicIsland": [],
}


def loads(raw: bytes) -> dict:
    if len(raw) > MAX_FILE:
        raise ValueError("the file is too big")
    try:
        data = json.loads(raw.decode("utf-8"))
    except RecursionError:
        raise ValueError("the file is nested too deep") from None
    if not isinstance(data, dict):
        raise ValueError("not a preset")
    return data


def download(path: str, limit: int = MAX_FILE) -> bytes:
    request = urllib.request.Request(COMMUNITY + urllib.parse.quote(path), headers={"User-Agent": "end4pC"})
    with urllib.request.urlopen(request, timeout=15) as r:
        if not r.geturl().startswith(COMMUNITY):
            raise ValueError("the download leads to another address")
        raw = r.read(limit + 1)
    if len(raw) > limit:
        raise ValueError("the file is too big")
    return raw


def community() -> dict:
    """{name: author} of the collection; the list is downloaded at most once a day."""
    try:
        if time.time() - os.path.getmtime(COMMUNITY_CACHE) > 86400:
            raise OSError
        with open(COMMUNITY_CACHE, "rb") as f:
            index = loads(f.read(MAX_FILE + 1))
    except (OSError, ValueError):
        index = loads(download("gallery-data/index.json"))
        write_json(COMMUNITY_CACHE, index)
    presets = index.get("presets")
    out = {}
    for name, info in (presets if isinstance(presets, dict) else {}).items():
        if re.fullmatch(r"\w[\w .()+-]{0,39}", name) and len(out) < 1000:
            author = info.get("author") if isinstance(info, dict) else ""
            out[name] = re.sub(r"[^\w .-]", "", author)[:40] if isinstance(author, str) else ""
    return out


def convert(old: dict) -> tuple:
    """The part of an end4-pC preset (nested) this shell has too, as a preset of ours, and a list of what it has not. Nothing that names a picture is taken."""
    new, look, lost, missing = {}, {}, [], object()

    def get(path):
        v = old
        for part in path.split("."):
            v = v.get(part, missing) if isinstance(v, dict) else missing
        return v

    def lose(path, v):
        lost.append("%s: %s" % (path, re.sub(r"[^\w .,#/-]", "", str(v))[:40]))

    def flag(path, key, into=new):
        v = get(path)
        if isinstance(v, bool):
            into[key] = int(v)
        elif v is not missing:
            lose(path, v)

    def number(path, key, low, high, factor=1, into=new):
        v = get(path)
        if type(v) in (int, float) and low <= v * factor <= high:  # (NaN fails the comparison)
            into[key] = round(v * factor)
        elif v is not missing:
            lose(path, v)

    def word(path, key, words, into=new):
        v = get(path)
        words = words if isinstance(words, dict) else {w: w for w in words}
        if isinstance(v, (str, int)) and v in words:
            into[key] = words[v]
        elif v is not missing:
            lose(path, v)

    schemes = ["scheme-" + s for s in ("tonal-spot", "neutral", "content", "expressive", "fidelity", "fruit-salad", "monochrome", "rainbow", "vibrant")]
    new.update(theme="", colorScheme="scheme-smart", accent="", themePrimary="", themeSecondary="", themeTertiary="")
    word("appearance.palette.type", "colorScheme", {"auto": "scheme-smart", **{s: s for s in schemes}})
    word("appearance.palette.namedScheme", "theme", [""] + [f[:-5] for f in os.listdir(PROJECT + "/schemes") if re.fullmatch(r"[a-z0-9-]+\.json", f)])
    if new["theme"]:
        with open(PROJECT + "/schemes/" + new["theme"] + ".json", encoding="utf-8") as f:
            accents = json.load(f)["dark"]["accents"]
        word("appearance.palette.namedSchemePrimary", "themePrimary", ["", *accents])
        word("appearance.palette.namedSchemeSecondary", "themeSecondary", ["", *accents])
    accent = get("appearance.palette.accentColor")
    if isinstance(accent, str) and re.fullmatch(r"#[0-9a-fA-F]{6}", accent):
        new["accent"] = accent.lower()
    if get("appearance.transparency.enable") is True:
        number("appearance.transparency.backgroundTransparency", "barOpacity", 0, 100, 100)
        if "barOpacity" in new:
            new["barOpacity"] = 100 - new["barOpacity"]
    else:
        new["barOpacity"] = 100
    word("appearance.uiBackground", "uiBackground", ["themed", "oled", "white"])
    word("appearance.fakeScreenRounding", "fakeRounding", [0, 1, 2])

    vertical, bottom = get("bar.vertical") is True, get("bar.bottom") is True
    new["barPosition"] = ("right" if bottom else "left") if vertical else ("bottom" if bottom else "top")
    word("bar.cornerStyle", "barStyle", {0: "hug", 1: "float", 2: "panel", 3: "island", 4: "split", 5: "panel", 6: "notch"})
    word("bar.borderless", "groupStyle", {"pills": "pills", "segmented": "pills", "separated": "separated", "transparent": "transparent", "false": "free", "true": "transparent", False: "free", True: "transparent"})
    word("bar.groupColor", "groupColor", {k: v for k, v in OLD_COLORS.items() if v.startswith("surface") or v.endswith("container")})
    flag("bar.showBackground", "barBackground")
    flag("bar.followFrameColor", "barFollowsFrame")
    new["frame"] = 0
    if get("bar.showFrame") is True:
        number("bar.frameThickness", "frame", 0, 16)
    word("bar.frameColor", "frameColor", {"black": "black", **{k: v for k, v in OLD_COLORS.items() if v in (
        "surface", "primary", "secondary", "tertiary", "primary_container", "secondary_container", "tertiary_container")}})
    word("bar.divider.style", "dividerStyle", {"rect": "line", "dot": "dot", "space": "space"})
    number("bar.divider.spacing", "dividerSpacing", 0, 24)
    layout, seen, island = {}, set(), False
    for side in ("left", "middle", "right"):
        path = "bar.layouts.%sLayout" % side
        lane = layout["center" if side == "middle" else side] = []
        for name in v if isinstance(v := get(path), list) else []:
            if not isinstance(name, str) or name not in OLD_MODULES:
                lose(path, name)
                continue
            island = island or name == "dynamicIsland"
            for module in OLD_MODULES[name]:
                if module in ("divider", "visualizer") or module not in seen:
                    seen.add(module)
                    lane.append(module)
    if any(layout.values()) or island:
        new["dynamicIsland"] = int(island)
        if island and new.get("barStyle") in ("island", "split"):
            layout["right"] = [m for m in layout["center"] if m not in ("divider", "visualizer")] + layout["right"]  # the island takes the middle
            layout["center"] = []
        new["sideLayout" if vertical else "layout"] = layout
    number("bar.workspaces.shown", "workspaces", 1, 20)
    word("bar.workspaces.style", "workspaceStyle", {"ticks": "bar", "gnome": "gnome", "dots": "gnome", "default": "default"})
    flag("bar.workspaces.showAppIcons", "workspaceApps")
    numbers = get("bar.workspaces.numberMap")
    new["workspaceNumbers"] = {"一": "han", "I": "roman"}.get(str(numbers[0]) if isinstance(numbers, list) and numbers else "", "normal")
    for name, key in (("Cpu", "resCpu"), ("Ram", "resRam"), ("CpuTemp", "resTemp"), ("Disk", "resDisk"), ("Swap", "resSwap")):
        flag("bar.resources.alwaysShow" + name, key)
    flag("bar.resources.showValue", "resValue")
    word("bar.resources.style", "resStyle", ["filled", "outline", "text"])
    buttons = {"ColorPicker": "picker", "ScreenRecord": "record", "ScreenSnip": "screenshot", "WallpaperToggle": "wallpaper", "MicToggle": "mic",
               "DarkModeToggle": "darkmode", "PerformanceProfileToggle": "perfprofile", "KeyboardToggle": "osk"}
    new["quickActions"] = ",".join(v for k, v in buttons.items() if get("bar.utilButtons.show" + k) is True)
    if get("bar.widgetStyles") not in (missing, []):
        lost.append("bar.widgetStyles: the colors of single widgets")

    flag("dock.enable", "dock")
    word("dock.position", "dockPosition", ["bottom", "left", "right", "top"])
    word("dock.style", "dockHug", {"hug": 1, "float": 0})
    number("dock.iconSize", "dockIconSize", 28, 72)
    number("dock.radius", "dockRounding", 8, 40)
    number("dock.magnification", "dockMagnification", 100, 220, 100)
    for name, key in (("magnify", "dockMagnify"), ("showBackground", "dockBackground"), ("followFrameColor", "dockFollowsFrame"), ("hoverToReveal", "dockAutoHide"),
                      ("showAppsButton", "dockLauncher"), ("showMedia", "dockMedia"), ("showPinButton", "dockPin")):
        flag("dock." + name, key)
    if get("dock.pinnedOnStartup") is True:
        new["dockAutoHide"] = 0
    new["dockBorder"] = 0
    if get("dock.showBorder") is True:
        number("dock.borderWidth", "dockBorder", 0, 6)
        word("dock.borderColor", "dockBorderColor", {k: v for k, v in OLD_COLORS.items() if not v.startswith("surface")})

    clock = "background.widgets.clock."
    word(clock + "style", "clockStyle", ["cookie", "digital", "daily", "pixel"])
    number(clock + "cookie.sides", "cookieSides", 6, 20)
    flag(clock + "cookie.timeIndicators", "cookieTime")
    word(clock + "cookie.dialNumberStyle", "cookieDial", ["dots", "numbers", "full", "none"])
    word(clock + "cookie.hourHandStyle", "cookieHour", ["classic", "fill", "hollow", "hide"])
    word(clock + "cookie.minuteHandStyle", "cookieMinute", ["classic", "thin", "medium", "bold", "hide"])
    word(clock + "cookie.secondHandStyle", "cookieSecond", ["dot", "line", "classic", "hide"])
    word(clock + "cookie.dateStyle", "cookieDate", ["bubble", "rect", "hide"])
    word(clock + "daily.variant", "clockDaily", ["badge", "morning", "script", "bold"])
    word(clock + "pixel.orientation", "clockPixel", ["horizontal", "vertical"])
    flag("background.widgets.shadow", "widgetShadow")
    word("background.widgets.visualizer.style", "deskVizStyle", {"bars": "bars", "dots": "dots", "ring": "ring", "aurora": "wave"})
    word("background.wallpaperAnimation", "wallpaperTransition", ["fade", "wipe", "circle", "slide", "blinds", "diamond", "split", "ripple", "dissolve", "glitch", "random"])
    word("notifications.position", "notificationPosition", [a + "_" + b for a in ("top", "bottom") for b in ("left", "center", "right")])

    number("hyprland.decoration.rounding", "rounding", 0, 40, into=look)
    number("hyprland.general.gapsIn", "gapsIn", 0, 30, into=look)
    number("hyprland.general.gapsOut", "gapsOut", 0, 60, into=look)
    number("hyprland.general.borderSize", "border", 0, 10, into=look)
    number("hyprland.decoration.blur.size", "blurSize", 1, 20, into=look)
    number("hyprland.decoration.blur.passes", "blurPasses", 1, 8, into=look)
    if look:
        new["_hypr"] = look
    for path, what in (("background", "the wallpaper and other pictures"), ("background.widgets", "the places and sizes of the desktop widgets"),
                       ("hyprland.animations", "the window animations"), ("sidebar", "the sidebars"), ("lock", "the lock screen"), ("light", "the night light")):
        if get(path) is not missing:
            lost.append(what)
    return new, lost


def shell_refuses(preset: dict) -> list:
    """The settings of a preset the shell would not take as they are (`end4pC config-check` reads a config.json and prints what it makes of it)."""
    binary = PROJECT + "/build/end4pC"
    binary = binary if os.path.exists(binary) else shutil.which("end4pC")
    if not binary:
        raise ValueError("end4pC is not built, so the preset can not be checked")
    wanted = {k: v for k, v in preset.items() if not k.startswith("_")}
    with tempfile.TemporaryDirectory() as home:
        write_config(home + "/end4pC/config.json", wanted)
        out = subprocess.run([binary, "config-check"], env={**os.environ, "XDG_DATA_HOME": home}, capture_output=True, text=True, timeout=20).stdout
    taken = json.loads(out)
    look = preset.get("_hypr", {})
    return [k for k, v in wanted.items() if taken.get(k) != v] + ["_hypr." + k for k in look if not hypr_options({k: look[k]})]


def cmd_import(what: str) -> int:
    try:
        if os.path.sep in what or os.path.exists(what):
            name, author = clean_name(os.path.basename(what).removesuffix(".json")), ""
            with open(what, "rb") as f:
                old = loads(f.read(MAX_FILE + 1))
        else:
            listed = community()
            if what not in listed:
                raise ValueError("no such community preset")
            name, author = clean_name(what), listed[what]
            old = loads(download("HEAD/presets/%s/%s.json" % (what, what)))
        if not isinstance(old.get("bar"), dict) or not isinstance(old.get("appearance"), dict):
            raise ValueError("not a preset of end4-pC")
        preset, lost = convert(old)
        for key in shell_refuses(preset):
            lost.append("%s: %s" % (key, preset.pop(key, "")))
    except (OSError, ValueError, RecursionError, http.client.HTTPException, subprocess.SubprocessError) as e:
        print("not imported: %s" % e, file=sys.stderr)
        return 1
    preset["_preset"] = {"description": "By %s, for end4-pC" % author if author else "Made for end4-pC", "imported": what}
    for candidate in (name, clean_name(name[:29] + " (imported)")):  # never over a preset of yours or of the shell
        try:
            free = read_preset(candidate).get("_preset", {}).get("imported") == what
        except OSError:
            free = True
        except ValueError:
            free = False
        if candidate and free:
            write_json(preset_path(candidate), preset)
            print("\n".join([candidate, *lost]))
            return 0
    print("not imported: there is a preset with this name", file=sys.stderr)
    return 1


def cmd_community() -> int:
    try:
        for name, author in sorted(community().items(), key=lambda p: p[0].lower()):
            print(name + "\t" + author)
    except (OSError, ValueError, http.client.HTTPException) as e:
        print("no list: %s" % e, file=sys.stderr)
        return 1
    return 0


def cmd_preview(name: str) -> int:
    folder = os.path.join(os.path.dirname(COMMUNITY_CACHE), "community-previews")
    try:
        if name not in community():
            raise ValueError("no such community preset")
        raw = download("HEAD/presets/%s/preview.png" % name, 8 * 1024 * 1024)
        os.makedirs(folder, exist_ok=True)
        with open(os.path.join(folder, name + ".full"), "wb") as f:
            f.write(raw)
    except (OSError, ValueError, http.client.HTTPException) as e:
        print("no preview: %s" % e, file=sys.stderr)
        return 1
    print(f.name)
    return 0


def main() -> int:
    args = sys.argv[1:]
    if not args:
        print(__doc__)
        return 1
    action, rest = args[0], args[1:]
    if action == "--list":
        cmd_list()
        return 0
    if action == "--save" and rest:
        return cmd_save(rest[0])
    if action == "--overwrite" and rest:
        return cmd_overwrite(rest[0])
    if action == "--remove" and rest:
        return cmd_remove(rest[0])
    if action == "--rename" and len(rest) >= 2:
        return cmd_rename(rest[0], rest[1])
    if action == "--apply" and rest:
        return cmd_apply(rest[0])
    if action == "--undo":
        return cmd_undo()
    if action == "--colors" and rest:
        return cmd_colors(rest[0])
    if action == "--windows" and rest:
        return cmd_windows(rest[0])
    if action == "--import" and rest:
        return cmd_import(rest[0])
    if action == "--preview" and rest:
        return cmd_preview(rest[0])
    if action == "--community":
        return cmd_community()
    print(__doc__)
    return 1


if __name__ == "__main__":
    sys.exit(main())
