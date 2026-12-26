# The rules behind the Kpopping / YouTube sources, the wallpaper fit and Shuffle. Run: python3 tests/test_kpop.py
import contextlib, io, json, os, subprocess, sys, tempfile, time
from pathlib import Path
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "scripts"))
import kpop, screen_translate as st, wallpaper_fit as fit, wallpaper_random as rnd

# names from the network never leave the library
assert str(kpop.save_target("/w", "G/I/a.jpg")) == "/w/G/I/a.jpg"
for bad in ("", "../a.jpg", "/etc/a", "G//a"):
    try:
        kpop.save_target("/w", bad)
    except ValueError:
        continue
    raise SystemExit("accepted " + bad)

# filters: sort always has one, date and category at most one, the rest toggle
assert kpop.next_filters(["sort:hot", "fills"], "sort:new") == ["fills", "sort:new"]
assert kpop.next_filters(["sort:hot"], "sort:hot") == ["sort:hot"]
assert kpop.next_filters(["since:week"], "since:month") == ["since:month"] and kpop.next_filters(["cat:sns"], "cat:sns") == []
assert kpop.next_filters(["sort:hot", "fills"], "portrait") == ["sort:hot", "portrait"] and kpop.next_filters(["portrait", "landscape"], "fills") == ["landscape", "fills"]
assert kpop.next_filters(["fills"], "landscape") == ["fills", "landscape"] and kpop.next_filters(["fills"], "landscape", (1080, 1920)) == ["landscape"]
assert kpop.empty_workspace(1, {1, None}) == 2  # (a special workspace has no id)
assert kpop.empty_workspace(1, {1, 2, 4}) == 3 and kpop.empty_workspace(5, {1}) == 5
assert kpop.photo_id("aespa/Karina/Karina_2026-10-26_8g362k-6.jpg") == "8g362k-6"

# what a clicked video plays
v = [{"id": c * 11, "vid": c * 11, "title": c} for c in "abc"]
assert kpop.play_job(v[1], "search", {}, [], True) == ([kpop.entry(v[1])], 0, True, False)
queue, start, mix, _ = kpop.play_job(v[1], "playlist", {"list": True, "photos": v}, [], True)
assert (len(queue), start, mix) == (3, 1, False)
queue, start, mix, topup = kpop.play_job(v[0], "queue", {}, v[1:], True)
assert [q["title"] for q in queue] == ["a", "b", "c"] and not mix and topup
assert "[height<=?1440]" in kpop.yt_format("1440", []) and "1080" in kpop.yt_format("auto", [(1920, 1080)]) and "height" not in kpop.yt_format("best", [])

# a damaged playlist file is never overwritten
with tempfile.TemporaryDirectory() as d:
    f = Path(d) / "x.json"
    f.write_text("{broken")
    try:
        with kpop.edit(f, {}) as data:
            data["a"] = 1
    except json.JSONDecodeError:
        pass
    assert f.read_text() == "{broken"

assert fit.change({}, "a", "next") == {"a": "fit"} and fit.change({}, "a", "next", "fit") == {"a": "center"}
assert fit.change({"a": "stretch"}, "a", "next") == {"a": "fill"} and fit.change({"a": "fit"}, "a", "reset") == {}
assert rnd.toggle({"types": ["image"]}, "type:gif")["types"] == ["image", "gif"] and rnd.toggle({"folders": ["/a"]}, "dir:")["folders"] == []
assert rnd.toggle({"folders": ["/a", "/b"]}, "dir:/a")["folders"] == ["/b"]
# a folder inside a chosen one replaces it, and the other way round; a name that only starts the same is another folder
assert rnd.toggle({"folders": ["/a", "/b", "/ax"]}, "dir:/a/x/y")["folders"] == ["/b", "/ax", "/a/x/y"]
assert rnd.toggle({"folders": ["/a/x/y", "/a/z", "/b"]}, "dir:/a")["folders"] == ["/b", "/a"]
# the collage: only the tiles set to random change, each to another picture
leaf = lambda i, img, **k: {"t": "leaf", "id": i, "img": img, **k}
tree = {"t": "split", "d": "v", "r": 0.5, "a": leaf(1, "/keep"), "b": {"t": "split", "d": "h", "r": 0.5, "a": leaf(2, "", rnd=1), "b": leaf(3, "/x", rnd=1)}}
assert rnd.shuffle_tiles(tree, ["/x", "/y", "/z"]) and tree["a"]["img"] == "/keep"
assert {tree["b"]["a"]["img"], tree["b"]["b"]["img"]} == {"/y", "/z"}
was = tree["b"]["b"]["img"]
assert rnd.shuffle_tiles(tree, ["/n"], 2) and tree["b"]["a"]["img"] == "/n" and tree["b"]["b"]["img"] == was
# a new layout: only the tiles without a picture get one; a new picture is seen from its middle again
tree["b"]["a"].update(img="", x=0.1, y=0.2, z=2)
assert rnd.shuffle_tiles(tree, ["/q"], "empty") and tree["b"]["a"] == leaf(2, "/q", rnd=1) and tree["b"]["b"]["img"] == was
one = leaf(1, "")
assert rnd.shuffle_tiles(one, ["/n"]) and one["img"] == "/n" and "rnd" not in one  # none is random: all of them
assert not rnd.shuffle_tiles(tree, [])
# while albums load only their count reaches the picker, not the bridge's other lines
seen = io.StringIO()
with contextlib.redirect_stdout(seen), contextlib.redirect_stdout(kpop.Progress()):
    kpop.kp.emit({"progress": 12, "total": 30, "query": "a"})
    kpop.kp.emit({"thumb": "x"})
assert seen.getvalue() == "progress\t12/30\n"

# a newer search stops the older one and what it runs, and nothing else that has its old process id
with tempfile.TemporaryDirectory() as d:
    pidfile = Path(d) / "pid"
    run = "import sys; sys.path.insert(0, %r); import kpop, pathlib, subprocess; kpop.take_over(pathlib.Path(%r)); " % (kpop.__file__.rsplit("/", 1)[0], str(pidfile))
    old = subprocess.Popen([sys.executable, "-c", run + "subprocess.run(['sleep', '60'])", "kpop.py", "search", "x"])
    other = subprocess.Popen(["sleep", "60"], start_new_session=True)
    while not (pidfile.exists() and subprocess.run(["pgrep", "-g", str(old.pid), "sleep"], capture_output=True).stdout):
        time.sleep(0.05)
    subprocess.run([sys.executable, "-c", run, "kpop.py", "search", "xy"], check=True)
    assert old.wait(5) == -15 and not subprocess.run(["pgrep", "-g", str(old.pid), "sleep"], capture_output=True).stdout
    pidfile.write_text(str(other.pid))
    subprocess.run([sys.executable, "-c", run, "kpop.py", "search", "xyz"], check=True)
    assert other.poll() is None
    other.kill()

# the screen translator: the paragraphs of a Vision answer, and the languages as Google names them
word = lambda t, after: {"symbols": [{"text": c} for c in t[:-1]] + [{"text": t[-1], "property": {"detectedBreak": {"type": after}}}]}
para = {"words": [word("Guten", "SPACE"), word("Tag", "LINE_BREAK")], "boundingBox": {"vertices": [{"y": 5}, {"x": 90, "y": 5}, {"x": 90, "y": 25}, {"y": 25}]}}
page = {"blocks": [{"confidence": 0.9, "paragraphs": [para]}, {"confidence": 0.2, "paragraphs": [para]}]}
assert st.paragraphs({"fullTextAnnotation": {"pages": [page]}}) == [("Guten Tag", 0, 5, 90, 20)] and st.paragraphs({}) == []
assert [st.language(x) for x in ("en_IN.UTF-8", "C.UTF-8", "zh_CN.UTF-8", "pt-BR", "es")] == ["en", "en", "zh-CN", "pt-BR", "es"]
print("ok")
