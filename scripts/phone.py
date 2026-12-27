#!/usr/bin/env python3
"""The phones paired with KDE Connect, for Dashboard > Phone (and the Shelf's "Send to phone").

  list                    one line each: device ID NAME REACHABLE BATTERY CHARGING NETWORK BARS (-1: not known), then for those in reach
                          note ID NUMBER APP TITLE TEXT DISMISSABLE
  ring|clipboard ID       ring it, send it the clipboard
  dismiss ID NUMBER       takes a notification away, on the phone too
  browse ID               mounts its files and prints the folder
  send ID|any FILE...     prints the name of the phone that gets them, nothing when none is in reach
"""
import json
import os
import subprocess
import sys

BUS, ROOT, API = "org.kde.kdeconnect", "/modules/kdeconnect", "org.kde.kdeconnect.device"


def run(cmd, wait=5):
    try:
        return subprocess.run(cmd, stdin=subprocess.DEVNULL, capture_output=True, text=True, timeout=wait, check=True).stdout
    except (OSError, subprocess.SubprocessError):
        return None


def call(path, interface, method, *args, wait=5):
    """The first value a method answers with; None when it fails (a plugin that is off, a phone that just left)."""
    got = run(["busctl", "--user", "--json=short", f"--timeout={wait}", "call", BUS, path, interface, method, *args], wait + 1)
    try:
        return json.loads(got)["data"][0]
    except (KeyError, IndexError, TypeError, ValueError):
        return None


def facts(path, interface):
    got = call(path, "org.freedesktop.DBus.Properties", "GetAll", "s", interface)
    return {k: v.get("data") for k, v in got.items()} if isinstance(got, dict) else {}


def device(ident):
    return f"{ROOT}/devices/{ident}"


def last_seen(now=None):
    """The phone that was in reach last (it stays the first one while all are away)."""
    path = os.path.join(os.environ.get("XDG_STATE_HOME") or os.path.expanduser("~/.local/state"), "end4pC", "phone-last.txt")
    try:
        with open(path, encoding="utf-8") as f:
            before = f.read().strip()
    except OSError:
        before = ""
    if now and now != before:
        try:
            os.makedirs(os.path.dirname(path), exist_ok=True)
            with open(path, "w", encoding="utf-8") as f:
                f.write(now)
        except OSError:
            pass
    return now or before


def phones():
    """[(id, facts)] of the paired ones; those in reach first, then the one seen last."""
    ids = call(ROOT, "org.kde.kdeconnect.daemon", "devices")
    found = [(i, facts(device(i), API)) for i in ids or [] if isinstance(i, str) and i.replace("_", "").isalnum()]
    found = [(i, f) for i, f in found if f.get("isPaired")]
    last = last_seen()
    found.sort(key=lambda p: (not p[1].get("isReachable"), p[0] != last))
    if found and found[0][1].get("isReachable"):
        last_seen(found[0][0])
    return found


def line(*fields):
    print("\t".join(" ".join(str(f).split()) for f in fields))


def show():
    found = phones()
    for ident, f in found:
        battery = facts(device(ident) + "/battery", API + ".battery") if f.get("isReachable") else {}
        net = facts(device(ident) + "/connectivity_report", API + ".connectivity_report") if f.get("isReachable") else {}
        line("device", ident, f.get("name") or "Phone", int(bool(f.get("isReachable"))), battery.get("charge", -1), int(bool(battery.get("isCharging"))),
             net.get("cellularNetworkType") or "-", net.get("cellularNetworkStrength", -1))
    for ident, f in found:
        if not f.get("isReachable"):
            continue
        base = device(ident) + "/notifications"
        for number in (call(base, API + ".notifications", "activeNotifications") or [])[:30]:
            n = facts(f"{base}/{number}", API + ".notifications.notification")
            title, text = n.get("title") or "", n.get("text") or n.get("ticker") or ""
            if text == title:  # (some apps send the same line twice)
                text = ""
            if title or text:
                line("note", ident, number, n.get("appName") or "-", title or "-", text[:300] or "-", int(bool(n.get("dismissable"))))


def main(args):
    what, ident, rest = args[0], args[1] if len(args) > 1 else "", args[2:]
    if what == "list":
        show()
    elif what in ("ring", "clipboard"):
        return run(["kdeconnect-cli", "-d", ident, "--ring" if what == "ring" else "--send-clipboard"], 10) is None
    elif what == "dismiss" and rest and rest[0].isalnum():
        return run(["busctl", "--user", "call", BUS, f"{device(ident)}/notifications/{rest[0]}", API + ".notifications.notification", "dismiss"]) is None
    elif what == "browse":
        base, api = device(ident) + "/sftp", API + ".sftp"
        if call(base, api, "mountAndWait", wait=20) is not True:
            return 1
        folders = call(base, api, "getDirectories")
        print(next(iter(folders), None) if isinstance(folders, dict) and folders else call(base, api, "mountPoint"))
    elif what == "send":
        to = next(((i, f) for i, f in phones() if f.get("isReachable") and ident in (i, "any")), None)
        if not to or not rest:
            return 1
        for path in rest:
            if run(["kdeconnect-cli", "-d", to[0], "--share", path], 15) is None:
                return 1
        line(to[1].get("name") or "Phone")
    else:
        sys.exit(__doc__)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:] or ["help"]))
