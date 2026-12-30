#!/usr/bin/env python3
"""Finds the subject (the person, the object) of a wallpaper and how far everything in it is, for the "subject first" transitions.

cutout.py setup                 download what is missing of the models and their runtime into ~/.local/share/end4pC/cutout (Settings > Desktop > Wallpaper > Subject finder)
cutout.py remove                delete that folder and the pictures below
cutout.py cut IMAGE OUT         save the cut-out of IMAGE as a grey picture OUT.png (empty file: there is no clear subject) and before it OUT-depth.png (white is near).
                                Run it with the Python of that folder.
cutout.py all FOLDER [VIDEOS]   the same for every wallpaper that has none yet, in the background: only with the charger, never beside a full-screen program or other
                                heavy work. It ends when all are done. The shell starts it (src/parts/07_wallpaper_bars.inc).

Everything runs on this computer; no picture leaves it. `all` works in two processes: a small one that chooses and waits, and one with the models (1.3 GB of memory),
which it stops whenever it has to wait.
Models: ISNet (DIS, https://github.com/xuebinqin/DIS, Apache-2.0) as an ONNX file from the rembg project (https://github.com/danielgatis/rembg, MIT);
Depth Anything V2 Small (https://github.com/DepthAnything/Depth-Anything-V2, Apache-2.0) as an ONNX file from https://huggingface.co/onnx-community/depth-anything-v2-small.
"""
import fcntl
import hashlib
import json
import os
import shutil
import signal
import subprocess
import sys
import time
import urllib.parse
import urllib.request
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

os.environ["ORT_DISABLE_TELEMETRY"] = "1"  # ONNX Runtime reports its use to Microsoft otherwise (its Privacy.md)
DATA = Path(os.environ.get("XDG_DATA_HOME") or Path.home() / ".local/share") / "end4pC/cutout"
CACHE = Path(os.environ.get("XDG_CACHE_HOME") or Path.home() / ".cache") / "end4pC/cutouts"
STATE = Path(os.environ.get("XDG_STATE_HOME") or Path.home() / ".local/state") / "end4pC"
PYTHON, MODEL, DEPTH, STATUS, PROGRESS = DATA / "venv/bin/python", DATA / "model.onnx", DATA / "depth.onnx", DATA / "status", DATA / "progress"
DOWNLOADS = [  # file, address, SHA-256, bytes (the shell takes model.onnx for "ready", so it comes last)
    (DEPTH, "https://huggingface.co/onnx-community/depth-anything-v2-small/resolve/4472b7362082ad9968fee890ca0f1e5aca36b93d/onnx/model.onnx",
     "afb6a5c28f3b6bf1618c6e43f02073ef9dfdc70e937502d51603e57b0a1df10c", 99060839),
    (MODEL, "https://github.com/danielgatis/rembg/releases/download/v0.0.0/isnet-general-use.onnx",
     "60920e99c45464f2ba57bee2ad08c919a52bbf852739e96947fbb4358c0d964a", 178648008),
]
SIDE = 1024  # the input of the first model, and the longest side of what is saved: more would only be blown up
VIDEO_SCRIPT = Path(__file__).resolve().parent / "video_wallpaper.sh"
WORKER = [sys.executable, "-I", str(Path(__file__).resolve()), "work"]
POWER = Path("/sys/class/power_supply")
PAUSE = 15  # seconds between two looks at whether it may go on
PICTURES, VIDEOS = {".jpg", ".jpeg", ".png", ".webp"}, {".mp4", ".webm", ".mkv", ".mov"}  # as in collectWallpapers (src/parts/08_shapes_selector.inc)


def say(text):
    STATUS.write_text(text + "\n")
    print(text, flush=True)


# ---- the models

def runtime(say):
    """The Python with ONNX Runtime; the screen translator (screen_translate.py) uses the same one."""
    works = [str(PYTHON), "-I", "-c", "import onnxruntime, numpy, PIL"]
    if PYTHON.exists() and not subprocess.run(works, capture_output=True).returncode:
        return
    say("Getting the runtime...")
    shutil.rmtree(DATA / "venv", ignore_errors=True)
    packages = ["onnxruntime>=1.20", "numpy", "pillow"]
    if uv := shutil.which("uv"):
        steps = [[uv, "venv", "-q", "--python", sys.executable, str(DATA / "venv")], [uv, "pip", "install", "-q", "--only-binary", ":all:", "--python", str(PYTHON), *packages]]
    else:
        steps = [[sys.executable, "-m", "venv", str(DATA / "venv")], [str(PYTHON), "-m", "pip", "install", "-q", "--only-binary", ":all:", *packages]]
    for step in steps:
        done = subprocess.run(step, stdin=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True)
        if done.returncode:
            raise RuntimeError((done.stderr.strip().splitlines() or ["the runtime could not be installed"])[-1])
    subprocess.run(works, check=True, capture_output=True)


def download(wanted, say):
    total, got, shown = sum(d[3] for d in wanted), 0, -1
    for file, address, sha256, _ in wanted:
        part, digest = file.with_suffix(".part"), hashlib.sha256()
        with urllib.request.urlopen(address, timeout=30) as answer, open(part, "wb") as out:
            while block := answer.read(1 << 18):
                out.write(block)
                digest.update(block)
                got += len(block)
                if (percent := min(100, got * 100 // total)) != shown:
                    shown = percent
                    say(f"Downloading the models... {percent}%")
        if digest.hexdigest() != sha256:
            part.unlink()
            raise RuntimeError("the downloaded model is not the expected file")
        part.rename(file)


def setup():
    DATA.mkdir(parents=True, exist_ok=True)
    held = open(DATA / "setup.lock", "w")
    try:
        fcntl.flock(held, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except BlockingIOError:
        return 0  # one is at work
    try:
        runtime(say)
        download([d for d in DOWNLOADS if not d[0].exists()], say)
        STATUS.unlink(missing_ok=True)
        return 0
    except Exception as error:
        say(f"It did not work: {str(error)[:160]}")
        return 1


def remove():
    shutil.rmtree(DATA, ignore_errors=True)
    shutil.rmtree(CACHE, ignore_errors=True)
    return 0


class Models(dict):
    """The models by their file, each loaded when it is first needed."""

    def __init__(self, threads):
        self.threads = threads

    def __missing__(self, file):
        import onnxruntime

        options = onnxruntime.SessionOptions()
        options.intra_op_num_threads = self.threads
        options.enable_cpu_mem_arena = False
        options.add_session_config_entry("session.intra_op.allow_spinning", "0")
        self[file] = onnxruntime.InferenceSession(str(file), options, providers=["CPUExecutionProvider"])
        return self[file]

    def run(self, file, pixels):
        model = self[file]
        return model.run([model.get_outputs()[0].name], {model.get_inputs()[0].name: pixels.transpose(2, 0, 1)[None]})[0].squeeze()


def subject_of(image, models):
    """How surely each place belongs to the subject; None: there is no clear one."""
    import numpy as np
    from PIL import Image

    found = models.run(MODEL, np.asarray(image.resize((SIDE, SIDE), Image.LANCZOS), dtype=np.float32) / 255 - 0.5)
    if not 0.012 < float((found > 0.5).mean()) < 0.92:
        return None
    return ((found - 0.02) / 0.96 * 255).clip(0, 255)  # (almost nothing is nothing, almost sure is sure: half the file, the same picture)


def depth_of(image, models):
    import numpy as np
    from PIL import Image

    scale = (700 * 392 / (image.width * image.height)) ** 0.5  # (518x294 merges leaves and fingers, 924x518 takes three times as long for little more)
    size = [min(1400, max(14, round(side * scale / 14) * 14)) for side in image.size]
    pixels = np.asarray(image.resize(size, Image.LANCZOS), dtype=np.float32) / 255
    found = models.run(DEPTH, ((pixels - [0.485, 0.456, 0.406]) / [0.229, 0.224, 0.225]).astype(np.float32))
    far, near = np.percentile(found, (0.5, 99.5))
    return ((found - far) / max(near - far, 1e-6) * 255).clip(0, 255)


# ---- the files

def depth_file(out):
    return out.with_name(out.stem + "-depth.png")


def missing(out):
    """What is still to be made for the cut-out `out`."""
    return [file for file, model in ((depth_file(out), DEPTH), (out, MODEL)) if model.exists() and not file.exists()]


def name_of(path, mtime, size):
    """wallpaper::cutoutName (src/wallpaper_subject.h)"""
    h = 14695981039346656037
    for c in os.fsencode(path) + b"\n%d\n%d" % (mtime, size):
        h = (h ^ c) * 1099511628211 & 0xFFFFFFFFFFFFFFFF
    return f"{h:016x}.png"


def still_of(video):
    """Where scripts/video_wallpaper.sh keeps the still picture of a video."""
    real = os.path.realpath(video)
    st = os.stat(real)
    key = hashlib.sha1(os.fsencode(real) + b"|%d.%d|2" % (st.st_mtime_ns // 10**9, st.st_size)).hexdigest()[:16]
    return str(CACHE.parent / "video-stills" / f"{key}.png")


def cutout_of(source):
    """The cut-out file of a wallpaper; None: a video without a still picture yet, or a file that is gone."""
    try:
        path = still_of(source) if Path(source).suffix.lower() in VIDEOS else source
        st = os.stat(path)
        return CACHE / name_of(path, st.st_mtime_ns // 10**9, st.st_size)
    except OSError:
        return None


def unfinished(source):
    """Something is still to be made for this wallpaper."""
    if out := cutout_of(source):
        return bool(missing(out))
    return not (os.path.exists(source) and broken_video(source).exists())


def broken_video(video):
    """The mark of a video without a readable first frame."""
    st = os.stat(video)
    return CACHE / name_of(video, st.st_mtime_ns // 10**9, st.st_size)


def save(pixels, size, out, source):
    """`pixels` None: an empty file."""
    part = out.with_name(f"{out.stem}.{os.getpid()}.part")
    if pixels is None:
        part.touch()
    else:
        from PIL import Image, PngImagePlugin

        still = Path(str(source) + ".src")  # (the video it is a still picture of)
        origin = still.read_bytes().rstrip(b"\n") if still.exists() else os.fsencode(source)
        info = PngImagePlugin.PngInfo()
        info.add_text("Source", urllib.parse.quote(origin))  # for tidy()
        Image.fromarray(pixels.astype("uint8")).resize(size, Image.BICUBIC).save(part, "PNG", pnginfo=info)
    part.rename(out)


def source_of(file):
    """The wallpaper that save() has noted in one of its files."""
    with open(file, "rb") as png:
        head = png.read(1 << 15)
    at = head.find(b"tEXtSource\0")
    return "" if at < 4 else os.fsdecode(urllib.parse.unquote_to_bytes(head[at + 11:at + 4 + int.from_bytes(head[at - 4:at])]))


def make(source, out, models):
    """Makes what is missing, the depth first: who waits for the cut-out then finds both."""
    wanted = missing(out)
    if not wanted:
        return
    from PIL import Image, ImageFile

    ImageFile.LOAD_TRUNCATED_IMAGES = True  # a file without its last bytes is still a good picture, as for the shell
    out.parent.mkdir(parents=True, exist_ok=True)
    try:
        image = Image.open(source)
        image.draft("RGB", (2048, 2048))  # (a large JPEG is read at a smaller size)
        image = image.convert("RGB")
    except Exception as error:
        if isinstance(error, MemoryError) or getattr(error, "errno", None):
            raise  # the disk or the memory, not the picture
        print(error, file=sys.stderr)  # not a picture: remembered as one without a subject
        for file in wanted:
            save(None, None, file, source)
        return
    size = tuple(max(1, round(side * min(1, SIDE / max(image.size)))) for side in image.size)
    with ThreadPoolExecutor(2) as pool:
        found = [(file, pool.submit(subject_of if file == out else depth_of, image, models)) for file in wanted]
        for file, pixels in found:
            save(pixels.result(), size, file, source)


def cut(source, out):
    with open(DATA / "cut.lock", "w") as held:  # one at a time, for the memory; prepare() waits while it is held
        fcntl.flock(held, fcntl.LOCK_EX)
        make(source, out, Models(max(1, min(4, (os.cpu_count() or 2) // 2))))
    return 0


# ---- all wallpapers

def work():
    """The process with the models: a line [picture, cut-out] in, a line out."""
    models = Models(max(1, min(2, (os.cpu_count() or 2) // 4)))
    for file in (MODEL, DEPTH):
        if file.exists():
            models[file]
    print("ready", flush=True)
    for line in sys.stdin:
        source, out = json.loads(line)
        try:
            make(source, Path(out), models)
            print("done", flush=True)
        except OSError as error:
            print("skip", error, flush=True)
    return 0


class Worker:
    def __init__(self):
        self.with_depth = DEPTH.exists()
        self.process = subprocess.Popen(WORKER, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True)
        self.works = self.process.stdout.readline() == "ready\n"

    def do(self, source, out):
        """"done", "skip ..." or "" when the process died of it."""
        try:
            self.process.stdin.write(json.dumps([source, str(out)]) + "\n")
            self.process.stdin.flush()
            return self.process.stdout.readline().strip()
        except BrokenPipeError:
            return ""

    def stop(self):
        self.process.kill()
        self.process.wait()


def read(file):
    try:
        return file.read_text().strip()
    except OSError:
        return ""


def on_battery():
    battery = False
    for supply in POWER.glob("*"):
        if read(supply / "scope") == "Device":  # a mouse, a phone
            continue
        if read(supply / "type") == "Battery":
            battery = True
        elif read(supply / "online") == "1":
            return False
    return battery


def fullscreen():
    """A program fills a screen (as deskVizCoveredNow in src/parts/14z_desk_viz.inc)."""
    def ask(*command):
        return json.loads(subprocess.run(command, stdin=subprocess.DEVNULL, capture_output=True, timeout=3).stdout)

    try:
        if os.environ.get("HYPRLAND_INSTANCE_SIGNATURE"):
            shown = {m["activeWorkspace"]["id"] for m in ask("hyprctl", "-j", "monitors")}
            return any(c["mapped"] and c["fullscreen"] >= 2 and c["workspace"]["id"] in shown for c in ask("hyprctl", "-j", "clients"))
        if os.environ.get("MANGO_INSTANCE_SIGNATURE"):
            return any(c["is_fullscreen"] and c["is_visible"] for c in ask("mmsg", "get", "all-clients")["clients"])
    except (OSError, ValueError, KeyError, TypeError, subprocess.TimeoutExpired):
        pass
    return False


_stat = (0, 0)


def busy():
    """The other programs used more than a third of the processor since the last call (what is "nice", as this, does not count)."""
    global _stat
    user, _, system, idle, iowait, irq, softirq = map(int, Path("/proc/stat").read_text().split("\n", 1)[0].split()[1:8])
    before, _stat = _stat, (user + system + irq + softirq, sum((user, _, system, idle, iowait, irq, softirq)))
    return before[1] > 0 and _stat[0] - before[0] > 0.34 * (_stat[1] - before[1])


def free_memory():
    return next(int(line.split()[1]) for line in Path("/proc/meminfo").read_text().splitlines() if line.startswith("MemAvailable")) / 2**20


def why_wait(running):
    if on_battery():
        return "Waiting for the charger."
    if fullscreen():
        return "Waiting while a program is full screen."
    if busy():
        return "Waiting until the computer is less busy."
    if free_memory() < (1 if running else 3):
        return "Waiting for free memory."
    if shutil.disk_usage(CACHE).free < 2 * 2**30:
        return "Waiting: the disk is almost full."
    return ""


def chosen_now():
    """A single picture, just chosen by the user, is being made."""
    with open(DATA / "cut.lock", "w") as file:
        try:
            fcntl.flock(file, fcntl.LOCK_EX | fcntl.LOCK_NB)
            return False
        except BlockingIOError:
            return True


def wallpapers(folder, videos):
    """Every wallpaper of the selector, with the paths the shell uses: first the recent ones and the favourites, then the newest."""
    found, seen = {}, set()

    def walk(folder, kinds, depth=0):
        real = os.path.realpath(folder)
        if (real, len(kinds)) in seen or depth > 8:
            return
        seen.add((real, len(kinds)))
        try:
            entries = [e for e in os.scandir(folder) if not e.name.startswith(".")]
        except OSError:
            return
        for entry in entries:
            path = f"{folder}/{entry.name}"
            try:
                if entry.is_dir():
                    walk(path, kinds, depth + 1)
                elif os.path.splitext(entry.name)[1].lower() in kinds:
                    found[path] = entry.stat().st_mtime
            except OSError:
                continue

    walk(folder, PICTURES | VIDEOS)
    if videos:
        walk(videos, VIDEOS)
    if not found:
        return []  # (the folder is on a disk that is not there)
    first = {}
    for name in ("wallpaper-recent.txt", "wallpaper-favorites.txt"):
        for path in os.fsdecode((STATE / name).read_bytes() if (STATE / name).exists() else b"").splitlines():
            if path in found or (path.startswith("/") and os.path.isfile(path)):
                first[path] = True
    return list(first) + sorted(found.keys() - first.keys(), key=lambda path: (-found[path], path))


def tidy(sources, folders):
    """Deletes the cut-outs of wallpapers that are gone or changed. Kept: those of pictures elsewhere, and of a disk that is not there."""
    used = {out.name for out in map(cutout_of, sources) if out}
    for file in CACHE.glob("*.part"):
        if time.time() - file.stat().st_mtime > 3600:
            file.unlink(missing_ok=True)
    for file in CACHE.glob("*.png"):
        out = file.with_name(file.name.replace("-depth", ""))
        if out.name in used or not file.exists() or file.stat().st_size == 0:
            continue
        source = source_of(file)
        if not source:
            continue  # (from before the names were kept)
        there = os.path.isdir(os.path.dirname(source)) or any(source.startswith(folder + "/") for folder in folders if os.path.isdir(folder))
        if (cutout_of(source) != out) if os.path.exists(source) else there:
            out.unlink(missing_ok=True)
            depth_file(out).unlink(missing_ok=True)


def note(text):
    if read(PROGRESS) != text:
        PROGRESS.with_suffix(".part").write_text(text + "\n")
        PROGRESS.with_suffix(".part").rename(PROGRESS)


def prepare(folder, videos=""):
    held = open(DATA / "all.lock", "w")
    try:
        fcntl.flock(held, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except BlockingIOError:
        return 0  # one is at work
    os.nice(19)
    os.sched_setscheduler(0, os.SCHED_IDLE, os.sched_param(0))
    if ionice := shutil.which("ionice"):
        subprocess.run([ionice, "-c3", "-p", str(os.getpid())], stderr=subprocess.DEVNULL)
    signal.signal(signal.SIGTERM, lambda *_: sys.exit(0))
    CACHE.mkdir(parents=True, exist_ok=True)
    worker, skipped, died, tidied = None, set(), Counter(), False
    busy()
    time.sleep(1)
    try:
        while MODEL.exists():
            sources = wallpapers(folder, videos)
            if not tidied and sources:
                tidy(sources, [f for f in (folder, videos) if f])
            tidied = True
            todo = [s for s in sources if unfinished(s)]
            total, left, since = len(sources), len(todo), time.monotonic()
            todo = [s for s in todo if s not in skipped]
            if not todo:
                note(f"All {total:,} wallpapers are ready." if not left else f"{total - left:,} of {total:,} wallpapers are ready. The others could not be read.")
                break
            for source in todo:
                waited = 0
                while (reason := why_wait(worker)) or chosen_now():
                    note(f"{total - left:,} of {total:,} wallpapers are ready. {reason}".strip())
                    if waited and worker:  # give the memory back
                        worker.stop()
                        worker = None
                    time.sleep(PAUSE if reason else 0.3)
                    waited += 1 if reason else 0
                if not MODEL.exists() or time.monotonic() - since > 600 or (worker and worker.with_depth != DEPTH.exists()):
                    break  # look again: new wallpapers, another model
                note(f"{total - left:,} of {total:,} wallpapers are ready.")
                if not worker:
                    worker = Worker()
                    if not worker.works:
                        note("The Subject finder does not start. Remove it and download it again.")
                        return 1
                picture = source
                if Path(source).suffix.lower() in VIDEOS and os.path.exists(source):
                    picture = still_of(source)
                    if not os.path.exists(picture) and subprocess.run([str(VIDEO_SCRIPT), "still", source], stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode:
                        broken_video(source).touch()
                out = cutout_of(source)
                answer = worker.do(picture, out) if out else "skip"
                if answer == "done":
                    left -= 1
                elif answer:
                    skipped.add(source)
                else:
                    worker.stop()
                    worker = None
                    died[source] += 1
                    if died[source] > 1:  # twice: it is the picture
                        for file in missing(out):
                            file.touch()
            if worker and worker.with_depth != DEPTH.exists():
                worker.stop()
                worker = None
    except FileNotFoundError:
        if MODEL.exists():  # (otherwise: removed in Settings)
            raise
    finally:
        if worker:
            worker.stop()
    return 0


if __name__ == "__main__":
    match sys.argv[1:]:
        case ["setup"]:
            sys.exit(setup())
        case ["remove"]:
            sys.exit(remove())
        case ["cut", source, out]:
            sys.exit(cut(source, Path(out)))
        case ["all", folder, *videos] if len(videos) < 2:
            sys.exit(prepare(folder, *videos))
        case ["work"]:
            sys.exit(work())
    sys.exit(__doc__)
