#!/usr/bin/env python3
"""scripts/phone.py with a pretend KDE Connect (a busctl and a kdeconnect-cli of its own first in PATH). Run: python3 tests/test_phone.py"""
import os
import pathlib
import subprocess
import tempfile

script = pathlib.Path(__file__).resolve().parent.parent / "scripts" / "phone.py"
FAKE = r'''#!/usr/bin/env python3
import json, os, sys
a = sys.argv[1:]
if os.path.basename(sys.argv[0]) == "kdeconnect-cli" or "dismiss" in a:
    print(" ".join(a), file=open(os.environ["HOME"] + "/calls", "a")); sys.exit()
a = [x for x in a if not x.startswith("--")]
_, bus, path, api, method, *rest = a
near = not os.path.exists(os.environ["HOME"] + "/away")
note = lambda *n: {k: {"type": "s", "data": v} for k, v in zip(("appName", "title", "text", "dismissable"), n)}
P = "/modules/kdeconnect/devices/"
full = {P + "old": {"name": {"data": "Old"}, "isPaired": {"data": True}, "isReachable": {"data": False}},
        P + "stranger": {"name": {"data": "Not mine"}, "isPaired": {"data": False}, "isReachable": {"data": True}},
        P + "new": {"name": {"data": "Pixel\tX"}, "isPaired": {"data": True}, "isReachable": {"data": near}},
        P + "new/battery": {"charge": {"data": 72}, "isCharging": {"data": True}},
        P + "new/connectivity_report": {"cellularNetworkType": {"data": "5G"}, "cellularNetworkStrength": {"data": 3}},
        P + "new/notifications/1": note("Chat", "Sam", "Are you\nthere?", True), P + "new/notifications/2": note("System", "USB", "", False), P + "new/notifications/3": note("Empty", "", "", True),
        P + "new/notifications/4": note("Pictures", "Same", "Same", True)}
if method == "devices": out = ["old", "stranger", "new"]
elif method == "activeNotifications": out = ["1", "2", "3", "4"]
elif method == "mountAndWait": out = True
elif method == "getDirectories": out = {"/run/phone/storage": {"data": "All files"}}
elif method == "GetAll" and path in full: out = full[path]
else: sys.exit(1)
print(json.dumps({"type": "x", "data": [out]}))
'''
with tempfile.TemporaryDirectory() as home:
    for name in ("busctl", "kdeconnect-cli"):
        p = pathlib.Path(home, name)
        p.write_text(FAKE)
        p.chmod(0o755)
    env = {"HOME": home, "PATH": home + ":" + os.environ["PATH"]}

    def phone(*args):
        r = subprocess.run(["python3", "-I", str(script), *args], env=env, capture_output=True, text=True, check=False)
        assert not r.stderr, r.stderr
        return r.returncode, [x.split("\t") for x in r.stdout.splitlines()]

    new, old = ["device", "new", "Pixel X", "1", "72", "1", "5G", "3"], ["device", "old", "Old", "0", "-1", "0", "-", "-1"]
    assert phone("list") == (0, [new, old, ["note", "new", "1", "Chat", "Sam", "Are you there?", "1"], ["note", "new", "2", "System", "USB", "-", "0"], ["note", "new", "4", "Pictures", "Same", "-", "1"]]), phone("list")
    assert phone("browse", "new") == (0, [["/run/phone/storage"]])
    assert phone("send", "any", "/a b.txt", "/c") == (0, [["Pixel X"]]) and phone("send", "old", "/a") == (1, [])
    assert phone("ring", "new")[0] == phone("clipboard", "new")[0] == phone("dismiss", "new", "1")[0] == 0
    calls = pathlib.Path(home, "calls").read_text().splitlines()
    assert calls[:4] == ["-d new --share /a b.txt", "-d new --share /c", "-d new --ring", "-d new --send-clipboard"] and "notifications/1 " in calls[4], calls
    pathlib.Path(home, "away").touch()  # both away: the one seen last stays first
    assert [x[1:4] for x in phone("list")[1]] == [["new", "Pixel X", "0"], ["old", "Old", "0"]] and phone("send", "any", "/a") == (1, [])
print("ok")
