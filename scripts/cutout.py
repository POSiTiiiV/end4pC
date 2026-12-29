#!/usr/bin/env python3
"""Finds the subject (the person, the object) of a wallpaper, for the "subject first" transitions.

cutout.py setup          download the model and its runtime into ~/.local/share/end4pC/cutout (Settings > Desktop > Wallpaper > Subject finder)
cutout.py remove         delete that folder and the cut-outs
cutout.py cut IMAGE OUT  save the cut-out of IMAGE as a grey picture OUT (empty file: there is no clear subject). Run it with the Python of that folder.

Everything runs on this computer; no picture leaves it. A cut-out takes about 2 seconds of the processor and 0.8 GB of memory, one at a time.
Model: ISNet (DIS, https://github.com/xuebinqin/DIS, Apache-2.0) as an ONNX file from the rembg project (https://github.com/danielgatis/rembg, MIT).
"""
import fcntl
import hashlib
import os
import shutil
import subprocess
import sys
import urllib.request
from pathlib import Path

DATA = Path(os.environ.get("XDG_DATA_HOME") or Path.home() / ".local/share") / "end4pC/cutout"
CACHE = Path(os.environ.get("XDG_CACHE_HOME") or Path.home() / ".cache") / "end4pC/cutouts"
PYTHON, MODEL, STATUS = DATA / "venv/bin/python", DATA / "model.onnx", DATA / "status"
URL = "https://github.com/danielgatis/rembg/releases/download/v0.0.0/isnet-general-use.onnx"
SHA256 = "60920e99c45464f2ba57bee2ad08c919a52bbf852739e96947fbb4358c0d964a"
SIZE = 1024  # the model's input


def say(text):
    STATUS.write_text(text + "\n")
    print(text, flush=True)


def lock(name):
    file = open(DATA / name, "w")
    fcntl.flock(file, fcntl.LOCK_EX)
    return file


def setup():
    DATA.mkdir(parents=True, exist_ok=True)
    held = open(DATA / "setup.lock", "w")
    try:
        fcntl.flock(held, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except BlockingIOError:
        return 0  # one is at work
    try:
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
        part, digest, got, shown = MODEL.with_suffix(".part"), hashlib.sha256(), 0, -1
        with urllib.request.urlopen(URL, timeout=30) as answer, open(part, "wb") as out:
            total = int(answer.headers.get("Content-Length") or 178648008)
            while block := answer.read(1 << 18):
                out.write(block)
                digest.update(block)
                got += len(block)
                if (percent := min(100, got * 100 // total)) != shown:
                    shown = percent
                    say(f"Downloading the model... {percent}%")
        if digest.hexdigest() != SHA256:
            part.unlink()
            raise RuntimeError("the downloaded model is not the expected file")
        subprocess.run([str(PYTHON), "-I", "-c", "import onnxruntime, numpy, PIL"], check=True, capture_output=True)
        part.rename(MODEL)  # (last: the shell takes this file for "ready")
        STATUS.unlink()
        return 0
    except Exception as error:
        say(f"It did not work: {str(error)[:160]}")
        return 1


def remove():
    shutil.rmtree(DATA, ignore_errors=True)
    shutil.rmtree(CACHE, ignore_errors=True)
    return 0


def cut(source, out):
    held = lock("cut.lock")  # one at a time: each needs 0.8 GB
    if out.exists():
        return 0
    import numpy as np
    import onnxruntime
    from PIL import Image

    out.parent.mkdir(parents=True, exist_ok=True)
    part, mask = out.with_suffix(".part"), None
    try:
        image = Image.open(source)
        image.draft("RGB", (2048, 2048))  # (a large JPEG is read at a smaller size)
        image = image.convert("RGB")
        pixels = np.asarray(image.resize((SIZE, SIZE), Image.LANCZOS), dtype=np.float32) / 255 - 0.5
        options = onnxruntime.SessionOptions()
        options.intra_op_num_threads = max(1, min(6, (os.cpu_count() or 2) // 2))
        options.enable_cpu_mem_arena = False
        model = onnxruntime.InferenceSession(str(MODEL), options, providers=["CPUExecutionProvider"])
        found = model.run([model.get_outputs()[0].name], {model.get_inputs()[0].name: pixels.transpose(2, 0, 1)[None]})[0][0, 0]
        if 0.012 < float((found > 0.5).mean()) < 0.92:
            image.thumbnail((1600, 1600))
            mask = Image.fromarray((found * 255).clip(0, 255).astype(np.uint8)).resize(image.size, Image.LANCZOS)
    except (OSError, ValueError, Image.DecompressionBombError) as error:  # not a picture: remembered as one without a subject
        print(error, file=sys.stderr)
    if mask:
        mask.save(part, "PNG")
    else:
        part.touch()
    part.rename(out)
    held.close()
    return 0


if __name__ == "__main__":
    if sys.argv[1:] == ["setup"]:
        sys.exit(setup())
    if sys.argv[1:] == ["remove"]:
        sys.exit(remove())
    if len(sys.argv) == 4 and sys.argv[1] == "cut":
        sys.exit(cut(Path(sys.argv[2]), Path(sys.argv[3])))
    sys.exit(__doc__)
