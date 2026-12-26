# Widget layouts per wallpaper and the cheatsheet's lines. Run: python3 tests/test_widget_places.py
import json, os, random, sys, tempfile
from pathlib import Path
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "scripts"))
import cheatsheet, widget_places as wp

LIST = "screen eDP-1@1920x1080 12\nclock 1 300 200 10 20 300 200 300 200 0\nplayer 1 400 420 500 30 340 340 640 640 1\ntodo 0 360 480 -1 24 280 300 640 900 1"


class Shell:  # stands in for the running shell
    def __init__(self):
        self.wall, self.w = "/a.jpg", wp.parse(LIST)[1]

    def ipc(self, c):
        f = c.split()
        if c == "wallpaper":
            return self.wall
        if c == "widgets list":
            return "screen eDP-1@1920x1080 12\n" + "\n".join(" ".join([n, *map(str, w.values())]) for n, w in self.w.items())
        w = self.w[f[1]]
        w["on"] = int(f[2] != "off")
        if len(f) > 3:
            w["w"], w["h"], w["l"], w["t"] = map(int, f[3:])
        return "ok"


with tempfile.TemporaryDirectory() as d:
    sh = Shell()
    wp.STORE, wp.ipc, wp.GLIDE = Path(d) / "x.json", sh.ipc, 0
    wp.place = lambda image, names, optional, widgets: {n: [300, 340, 700, 100 + 50 * i] for i, n in enumerate(names)}
    first = wp.layout_of(sh.w)
    sh.wall = "/b.jpg"
    wp.main("sync", ["/a.jpg", "1"])
    second = wp.layout_of(sh.w)
    assert second != first and set(second) == {"clock", "player"}
    sh.ipc("widget todo on 360 480 5 5")  # switched on and dragged on b
    sh.wall = "/a.jpg"
    wp.main("sync", ["/b.jpg", "1"])
    assert wp.layout_of(sh.w) == first, sh.w  # a's own layout, without b's To-Do
    sh.wall = "/b.jpg"
    wp.main("sync", ["/a.jpg", "1"])
    assert wp.layout_of(sh.w) == {**second, "todo": [360, 480, 5, 5]}
    wp.move("/b.jpg", "/kept.jpg")
    sh.wall = "/kept.jpg"
    wp.main("sync", ["/b.jpg", "1"])
    assert "todo" in wp.layout_of(sh.w) and "/b.jpg" not in json.loads(wp.STORE.read_text())["walls"]
    wp.place = lambda *a: None  # no OpenCV: nothing moves
    before = wp.layout_of(sh.w)
    wp.main("rearrange", ["1"])
    assert wp.layout_of(sh.w) == before

names, optional = wp.choose(wp.parse(LIST)[1], [{"todo": []}], ["clock", "nosuch"], random.Random(1))
assert names[0] == "clock" and set(optional) <= {"player", "todo"}
assert len(wp.sizes(wp.parse(LIST)[1]["clock"])) == 1

binds = [{"modmask": 64, "key": str(n % 10), "description": f"Workspace: Focus {n}"} for n in range(1, 11)]
binds += [{"modmask": 0, "key": "XF86AudioPlay", "description": "Media: Play/pause"}, {"modmask": 65, "key": "p", "description": "Media: Play/pause"}, {"modmask": 1, "key": "x", "description": ""}]
assert cheatsheet.collect(binds, "--#/# 3 fingers ←/→ -- Workspace: Switch\n--#/# SUPER + [ / ] -- Window: Focus left/right") == [
    ("Window", [("Focus left/right", "Super + [ / ]")]), ("Workspace", [("Focus 1–10", "Super + 1–0"), ("Switch", "3 fingers ←/→")]),
    ("Media", [("Play/pause", "Play key or Super + Shift + P")])]
print("ok")
