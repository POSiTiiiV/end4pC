#!/usr/bin/env python3
"""Copies the live Hyprland config and shell settings into this repository, so a new install gets the same setup.

  tools/save-rice.py        then look at `git diff`, commit and push

Parts that only make sense on this machine are left out. It stops with an error when something private is left in the copy.
"""
import json, re, shutil, sys
from pathlib import Path

HOME, ROOT = Path.home(), Path(__file__).resolve().parent.parent
LIVE, DOTS = HOME / ".config/hypr", ROOT / "installer/dots/hypr"
# generic or generated from the wallpaper: the repository's own version stays
KEEP = ["monitors.lua", "hyprland/colors.lua", "hyprlock/colors.conf", "hyprlock/check-capslock.sh", "hyprlock/status.sh"]
SKIP = shutil.ignore_patterns("mpvpaper_thumbnails", "keybind-changes.tsv.*", "*.bak", "*.new", "*.old")
# (file, what to leave out)
DROP = [
    ("custom/general.lua", r"\A-- Panel colour:[^\n]*\n"),
    ("custom/general.lua", r"^hl\.monitor\([^\n]*\n"),
    ("custom/execs.lua", r"^ *hl\.exec_cmd\(\"(systemctl --user start |/usr/bin/xdm-app)[^\n]*\n"),
    ("custom/keybinds.lua", r"^hl\.bind\([^\n]*quick-downloads-toggle[^\n]*\n"),
    ("custom/keybinds.lua", r"^-- RGB ambient screen sync[^\n]*\nhl\.bind\([^\n]*\n[^\n]*\n\n"),
    ("custom/rules.lua", r"^-- OpenTabletDriver auto-profile switching.*?^hl\.on\(\"window\.destroy\"[^\n]*\n"),
]
SETTINGS = ["displayName", "collage", "collageTree", "collagePrimary", "recordDir", "screenshotDir", "weatherCity", "avatarPath", "avatarPicture"]
PRIVATE = re.compile(re.escape(str(HOME)) + r"|\.local/bin/|openTablet|eDP-\d|[\w.]+@(gmail|outlook|proton)")


def main():
    kept = {f: ((DOTS / f).read_bytes(), (DOTS / f).stat().st_mode) for f in KEEP}
    shutil.rmtree(DOTS)
    shutil.copytree(LIVE, DOTS, ignore=SKIP)
    for name, (data, mode) in kept.items():
        (DOTS / name).parent.mkdir(parents=True, exist_ok=True)
        (DOTS / name).write_bytes(data)
        (DOTS / name).chmod(mode)
    for name, pattern in DROP:
        file = DOTS / name
        file.write_text(re.sub(pattern, "", file.read_text(), flags=re.S | re.M))

    target = ROOT / "assets/default-config.json"
    old, new = json.loads(target.read_text()), json.loads((HOME / ".local/share/end4pC/config.json").read_text())
    new = {k: old.get(k) if k in SETTINGS else v for k, v in new.items() if k not in SETTINGS or k in old}
    target.write_text(json.dumps(new, indent=2, ensure_ascii=False) + "\n")

    left = [f"{f.relative_to(ROOT)}:{n}: {line.strip()[:120]}" for f in [target, *DOTS.rglob("*")] if f.is_file()
            for n, line in enumerate(f.read_text(errors="replace").splitlines(), 1) if PRIVATE.search(line)]
    if left:
        sys.exit("Private or machine-only parts are still in the copy, do not commit it (add them to DROP or SETTINGS):\n  " + "\n  ".join(left))
    print("Saved. Now: git add -A && git commit && git push")


main()
