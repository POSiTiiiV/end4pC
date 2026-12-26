# The rules behind the Kpopping / YouTube sources, the wallpaper fit and Shuffle. Run: python3 tests/test_kpop.py
import json, os, sys, tempfile
from pathlib import Path
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "scripts"))
import kpop, wallpaper_fit as fit, wallpaper_random as rnd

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
print("ok")
