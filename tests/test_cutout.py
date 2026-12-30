# The Subject finder's work ahead (scripts/cutout.py all): names, order, resume, waiting, broken files, tidying. With a stand-in for the models. Run: python3 tests/test_cutout.py
import fcntl, json, os, subprocess, sys, tempfile, time, urllib.parse
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "scripts"))
sys.dont_write_bytecode = True

if len(sys.argv) > 1:  # the stand-in for the process with the models: writes what it was asked, dies of "deadly" and cannot read "locked"
    print("ready", flush=True)
    for line in sys.stdin:
        source, out = json.loads(line)
        name = os.path.basename(source)
        with open(sys.argv[1], "a") as log:
            log.write(name + "\n")
        if "deadly" in name:
            os._exit(1)
        if "locked" in name:
            print("skip", flush=True)
            continue
        out, text = Path(out), b"Source\0" + urllib.parse.quote(source).encode()
        for file in (out.with_name(out.stem + "-depth.png"), out):
            if not file.exists():
                file.write_bytes(b"\x89PNG....IHDR" + len(text).to_bytes(4) + b"tEXt" + text + b"crc.")
        print("done", flush=True)
    sys.exit()

tmp = tempfile.TemporaryDirectory()
root = Path(tmp.name)
os.environ.update(XDG_DATA_HOME=str(root / "data"), XDG_CACHE_HOME=str(root / "cache"), XDG_STATE_HOME=str(root / "state"))
import cutout

cutout.DATA.mkdir(parents=True)
cutout.STATE.mkdir(parents=True)
cutout.MODEL.touch()
cutout.DEPTH.touch()
cutout.PAUSE = 0.01
log = root / "log"
cutout.WORKER = [sys.executable, "-I", __file__, str(log)]
os.nice = os.sched_setscheduler = lambda *_: None
ffmpeg, cutout.shutil.which = cutout.shutil.which("ffmpeg"), lambda _: None
real_sleep, cutout.time.sleep = time.sleep, lambda s: real_sleep(min(s, 0.01))


def asked():
    text = log.read_text().split() if log.exists() else []
    log.unlink(missing_ok=True)
    return text


def progress():
    return cutout.PROGRESS.read_text().strip()


# the names are those of the shell: the values come from wallpaper::cutoutName (tests/wallpaper/test_subject.cpp has the same)
assert cutout.name_of("/w/a.jpg", 100, 5) == "6c1507d782954b02.png"
assert cutout.name_of("/w/😀/lia@5@g é.jpg", 1766900000, 1234567) == "0e2c56879f80cb6c.png"

# which files, in which order: recent, favourites (also from elsewhere), then the newest; nothing hidden; only videos from the video folder
walls, videos = root / "walls", root / "videos"
for i, name in enumerate(["old.jpg", "sub/new 😀@5.PNG", "sub/deep/mid.webp", "fav.jpeg", ".hidden.jpg", ".git/x.png", "notes.txt", "loop.gif"]):
    (walls / name).parent.mkdir(parents=True, exist_ok=True)
    (walls / name).write_bytes(b"picture")
    os.utime(walls / name, ns=((1000 + i) * 10**9 + 999_999_999,) * 2)  # (a float would round this second up)
os.symlink(walls, walls / "sub/round")
videos.mkdir()
(videos / "still.jpg").write_bytes(b"x")
(root / "elsewhere.png").write_bytes(b"x")
os.utime(walls / "sub/new 😀@5.PNG", (5000, 5000))
(cutout.STATE / "wallpaper-recent.txt").write_text(f"{root}/elsewhere.png\nset:1\n{walls}/gone.jpg\n{walls}/old.jpg\n")
(cutout.STATE / "wallpaper-favorites.txt").write_text(f"{walls}/fav.jpeg\n{walls}/old.jpg\n")
found = [os.path.relpath(p, root) for p in cutout.wallpapers(str(walls), str(videos))]
assert found == ["elsewhere.png", "walls/old.jpg", "walls/fav.jpeg", "walls/sub/new 😀@5.PNG", "walls/sub/deep/mid.webp"], found
assert cutout.cutout_of(f"{walls}/old.jpg").name == cutout.name_of(f"{walls}/old.jpg", 1000, 7)
assert cutout.wallpapers(str(root / "not there"), "") == []

# it waits as long as there is a reason, and while the user's own picture is made; then it does them in that order
reasons = ["Waiting for the charger."] * 3 + [""] * 100
notes = []
write = cutout.note
cutout.note = lambda text: (notes.append(text), write(text))
cutout.why_wait = lambda running: reasons.pop(0)
assert cutout.prepare(str(walls), str(videos)) == 0
assert asked() == ["elsewhere.png", "old.jpg", "fav.jpeg", "new", "😀@5.PNG", "mid.webp"]
assert notes[0] == "0 of 5 wallpapers are ready. Waiting for the charger." and notes[-2:] == ["4 of 5 wallpapers are ready.", "All 5 wallpapers are ready."], notes
chosen = open(cutout.DATA / "cut.lock", "w")
fcntl.flock(chosen, fcntl.LOCK_EX)
assert cutout.chosen_now()
chosen.close()
assert not cutout.chosen_now()

# again: only what is missing (a new file; a cut-out from before the depth pictures); a file that kills the process twice is given up, one that cannot be read now is not
cutout.why_wait = lambda running: ""
cutout.prepare(str(walls), str(videos))
assert asked() == []
cutout.depth_file(cutout.cutout_of(f"{walls}/fav.jpeg")).unlink()
for name in ("fresh.jpg", "deadly.jpg", "locked.jpg"):
    (walls / name).write_bytes(b"picture")
cutout.prepare(str(walls), str(videos))
done = asked()
assert sorted(done) == ["deadly.jpg", "deadly.jpg", "fav.jpeg", "fresh.jpg", "locked.jpg"], done
assert progress() == "7 of 8 wallpapers are ready. The others could not be read."
assert cutout.cutout_of(f"{walls}/deadly.jpg").stat().st_size == 0
cutout.prepare(str(walls), str(videos))
assert asked() == ["locked.jpg"]
(walls / "locked.jpg").unlink()

# one at a time
with open(cutout.DATA / "all.lock", "w") as other:
    fcntl.flock(other, fcntl.LOCK_EX)
    (walls / "fresh2.jpg").write_bytes(b"picture")
    cutout.prepare(str(walls), str(videos))
    assert asked() == []

# cut-outs of files that are gone or changed go; those of pictures elsewhere, of unknown ones and of a disk that is not there stay
def stored(path):
    return cutout.cutout_of(path), cutout.depth_file(cutout.cutout_of(path))


gone, changed, elsewhere = stored(f"{walls}/fresh.jpg"), stored(f"{walls}/fav.jpeg"), stored(f"{root}/elsewhere.png")
(walls / "fresh.jpg").unlink()
os.utime(walls / "fav.jpeg", (1, 1))
(cutout.STATE / "wallpaper-recent.txt").unlink()
unknown, unplugged = cutout.CACHE / "0123456789abcdef.png", cutout.CACHE / "1123456789abcdef.png"
unknown.write_bytes(b"x")
unplugged.write_bytes(elsewhere[0].read_bytes().replace(b"elsewhere.png", b"disk/gone.png"))
cutout.prepare(str(walls), str(videos))
assert sorted(asked()) == ["fav.jpeg", "fresh2.jpg"]
assert not any(f.exists() for f in gone + changed) and all(f.exists() for f in elsewhere + (unknown, unplugged)) and cutout.source_of(elsewhere[0]) == f"{root}/elsewhere.png"
walls.rename(root / "away")
cutout.prepare(str(walls), str(videos))
assert len(list(cutout.CACHE.glob("*.png"))) > 10 and asked() == []
(root / "away").rename(walls)

# without the depth model only the cut-outs are missing
cutout.DEPTH.unlink()
assert cutout.missing(cutout.CACHE / "0.png") == [cutout.CACHE / "0.png"]
cutout.DEPTH.touch()

# a video: its still picture is what counts, at the place where the script puts it; one that cannot be read is remembered
if ffmpeg:
    clip = videos / "a clip.mp4"
    subprocess.run(["ffmpeg", "-nostdin", "-loglevel", "error", "-f", "lavfi", "-i", "color=red:s=64x36:d=0.2", str(clip)], check=True)
    (videos / "broken.mkv").write_bytes(b"no video")
    assert cutout.cutout_of(str(clip)) is None
    cutout.prepare(str(walls), str(videos))
    assert sorted(asked()) == [os.path.basename(cutout.still_of(str(clip)))]
    assert not cutout.unfinished(str(clip)) and not cutout.unfinished(str(videos / "broken.mkv"))

# the charger: any supply that is on counts, a mouse does not
cutout.POWER = root / "power"
for name, files in {"BAT0": {"type": "Battery"}, "ADP0": {"type": "Mains", "online": "0"}, "mouse": {"type": "Battery", "scope": "Device"}}.items():
    (cutout.POWER / name).mkdir(parents=True)
    for file, text in files.items():
        (cutout.POWER / name / file).write_text(text + "\n")
assert cutout.on_battery()
(cutout.POWER / "ADP0/online").write_text("1\n")
assert not cutout.on_battery()
cutout.POWER = root / "no power"
assert not cutout.on_battery()

# removed in Settings while it works: it ends without a word and makes nothing new
(walls / "last.jpg").write_bytes(b"picture")
cutout.why_wait = lambda running: cutout.remove() and "" or ""
assert cutout.prepare(str(walls), str(videos)) == 0 and asked() == [] and not cutout.DATA.exists() and not cutout.CACHE.exists()

# a picture that lacks its last bytes is still read; what is no picture gets empty files
try:
    from PIL import Image
except ImportError:
    print("(no Pillow: the cut off picture was not tested)")
else:
    cutout.subject_of = cutout.depth_of = lambda image, models: __import__("numpy").full((4, 4), 200)
    Image.effect_noise((640, 360), 80).convert("RGB").save(root / "whole.jpg", progressive=True)
    (root / "short.jpg").write_bytes((root / "whole.jpg").read_bytes()[:-40])
    (root / "text.jpg").write_bytes(b"no picture")
    cutout.DATA.mkdir(parents=True, exist_ok=True)
    cutout.MODEL.touch()
    cutout.DEPTH.touch()
    for name, full in (("short", True), ("text", False)):
        cutout.make(str(root / f"{name}.jpg"), root / f"{name}.png", None)
        assert all((file.stat().st_size > 0) == full for file in (root / f"{name}.png", root / f"{name}-depth.png")), name

print("names, order, waiting, resume and broken files are right")
