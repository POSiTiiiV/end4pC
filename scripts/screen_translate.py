#!/usr/bin/env python3
"""Translates the text of a screenshot, for the shell's screen translator (src/parts/14ze_translate.inc).

  screen_translate.py IMAGE LANGUAGE      reads the picture, then deletes it

The text is read on this computer; only the text goes to Google Translate, without an account. Prints: stage TEXT | box X Y W H BACKGROUND INK TRANSLATION |
error TEXT, tab separated.
Models: PP-OCR (https://github.com/PaddlePaddle/PaddleOCR, Apache-2.0) as ONNX files from the RapidOCR project (https://github.com/RapidAI/RapidOCR, Apache-2.0),
downloaded the first time (45 MB). They read Latin letters, Chinese, Japanese and Korean.
"""
import fcntl
import json
import os
import re
import sys
import urllib.error
import urllib.parse
import urllib.request
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))  # (python -I leaves it out)
import cutout  # noqa: E402

FOLDER = cutout.DATA.parent / "translate"
FROM = "https://www.modelscope.cn/models/RapidAI/RapidOCR/resolve/v3.10.1/onnx/"
FIND, READ, KOREAN = FOLDER / "find.onnx", FOLDER / "read.onnx", FOLDER / "read-korean.onnx"
DOWNLOADS = [  # file, address, SHA-256, bytes
    (FIND, FROM + "PP-OCRv6/det/PP-OCRv6_det_small.onnx", "090f04abcd9d9a7498bc4ebf677e4cb9bdce1fe4197ddb7e529f1ef44e1ff94f", 9929594),
    (READ, FROM + "PP-OCRv6/rec/PP-OCRv6_rec_small.onnx", "6f327246b50388f3c176ae304bd95767ea6dc0c9ae92153ef8cbe210b3c14884", 21234383),
    (KOREAN, FROM + "PP-OCRv5/rec/korean_PP-OCRv5_rec_mobile.onnx", "cd6e2ea50f6943ca7271eb8c56a877a5a90720b7047fe9c41a2e541a25773c9b", 13488748),
]
TRANSLATE = "https://translate.googleapis.com/translate_a/t?"
SURE = 0.9  # how sure the first reader is of real text; below it the Korean one has a look too
NO_SPACES = r"[\u3040-\u30ff\u3400-\u9fff]"


def out(*fields):
    print("\t".join(re.sub(r"\s+", " ", str(f)) for f in fields), flush=True)


def language(name):
    """The locale or language of the shell as Google names it: "en_IN.UTF-8" is en, but Chinese and Portuguese keep their region."""
    lang, _, region = re.split(r"[.@]", name)[0].replace("_", "-").partition("-")
    if lang in ("", "C", "POSIX"):
        return "en"
    return f"{lang}-{region}" if lang in ("zh", "pt") and region else lang


def areas(mask):
    """[left, top, right, bottom] of every connected area of a mask."""
    import numpy as np
    boxes, joined = [], []

    def first(i):
        while joined[i] != i:
            joined[i] = i = joined[joined[i]]
        return i

    above, last = [], -2
    for y in np.flatnonzero(mask.any(1)):
        edges = np.flatnonzero(np.diff(np.concatenate(([0], mask[y].astype(np.int8), [0]))))
        row = []
        for a, b in zip(edges[::2].tolist(), edges[1::2].tolist()):
            i = len(boxes)
            boxes.append([a, int(y), b, int(y) + 1])
            joined.append(i)
            for a2, b2, j in above if last == y - 1 else []:
                if a2 < b and b2 > a and (one := first(i)) != (other := first(j)):
                    p, q = boxes[one], boxes[other]
                    joined[one] = other
                    boxes[other] = [min(p[0], q[0]), min(p[1], q[1]), max(p[2], q[2]), max(p[3], q[3])]
            row.append((a, b, i))
        above, last = row, y
    return [box for i, box in enumerate(boxes) if joined[i] == i]


def find(image, model):
    """The box of every line of text; what is not wider than it is high is an icon. shortcut: only upright lines, a manga's columns need the turned boxes of the original."""
    import numpy as np
    small = min(1, 2560 / max(image.size))
    w, h = (max(32, round(side * small / 32) * 32) for side in image.size)
    pixels = (np.asarray(image.resize((w, h)), np.float32)[:, :, ::-1] / 255 - [0.485, 0.456, 0.406]) / [0.229, 0.224, 0.225]
    found = model.run(None, {"x": pixels.astype(np.float32).transpose(2, 0, 1)[None]})[0][0, 0]
    lines, sx, sy = [], image.width / w, image.height / h
    for a, b, c, d in areas(found > 0.3):
        if c - a < 1.5 * (d - b) or d - b < 3 or found[b:d, a:c].max() < 0.6:
            continue
        grow = 0.8 * (c - a) * (d - b) / (c - a + d - b)  # (the model marks the middle of the letters)
        lines.append([max(0, round((a - grow) * sx)), max(0, round((b - grow) * sy)), min(image.width, round((c + grow) * sx)), min(image.height, round((d + grow) * sy))])
    return lines


def read(crops, model):
    """(text, how sure) of every picture of a line."""
    import numpy as np
    letters = ["", *model.get_modelmeta().custom_metadata_map["character"].removesuffix("\n").split("\n"), " "]
    widths = [min(3200, max(16, round(48 * c.width / c.height))) for c in crops]
    order, found = sorted(range(len(crops)), key=widths.__getitem__), [("", 0.0)] * len(crops)

    def some_of(k):  # (lines of about the same length together)
        some = order[k:k + 8]
        pixels = np.zeros((len(some), 3, 48, max(96, widths[some[-1]])), np.float32)
        for n, i in enumerate(some):
            pixels[n, :, :, :widths[i]] = (np.asarray(crops[i].resize((widths[i], 48)), np.float32)[:, :, ::-1] / 127.5 - 1).transpose(2, 0, 1)
        answer = model.run(None, {"x": pixels})[0]
        for i, best, sure in zip(some, answer.argmax(2), answer.max(2)):
            keep = (best != 0) & np.concatenate(([True], best[1:] != best[:-1]))
            if keep.any():
                found[i] = "".join(letters[j] for j in best[keep]).strip(), float(sure[keep].mean())

    with ThreadPoolExecutor(4) as pool:
        list(pool.map(some_of, range(0, len(order), 8)))
    return found


def paragraphs(lines):
    """Lines that go on in the next one become one text, so that a sentence is translated as a whole. lines: (text, [left, top, right, bottom])"""
    done = []
    for text, box in sorted(lines, key=lambda line: (line[1][1], line[1][0])):
        high = box[3] - box[1]
        for p in done:
            up, h = p["last"], p["last"][3] - p["last"][1]
            if (abs(up[0] - box[0]) < h and -0.5 * h < box[1] - up[3] < 0.5 * h and box[1] > up[1] + h / 2 and 0.8 < high / h < 1.25 and len(p["text"]) > 12
                    and up[2] - up[0] > 0.75 * (max(p["box"][2], box[2]) - up[0])):
                p["text"] += ("" if re.search(NO_SPACES + "$", p["text"]) and re.match(NO_SPACES, text) else " ") + text
                p["box"] = [min(p["box"][0], box[0]), p["box"][1], max(p["box"][2], box[2]), max(p["box"][3], box[3])]
                p["last"] = box
                break
        else:
            done.append({"text": text, "box": box, "last": box})
    return [(p["text"], p["box"]) for p in done]


def translate(texts, lang):
    """The translation of every text, None where it is in that language already."""
    parts, size = [[]], 0
    for text in texts:
        if parts[-1] and (size + len(text) > 3000 or len(parts[-1]) == 60):
            parts.append([])
            size = 0
        parts[-1].append(text)
        size += len(text)

    def ask(part):
        address = TRANSLATE + urllib.parse.urlencode({"client": "gtx", "sl": "auto", "tl": lang, "format": "text"})
        with urllib.request.urlopen(address, urllib.parse.urlencode({"q": part}, doseq=True).encode(), timeout=20) as answer:
            got = json.load(answer)
        if len(got) != len(part):
            raise ValueError("Google Translate gave an unexpected answer")
        return got

    with ThreadPoolExecutor(4) as pool:
        got = [t for part in pool.map(ask, parts) for t in part]
    return [None if source.split("-")[0] == lang.split("-")[0] or done == text else done for text, (done, source) in zip(texts, got)]


def colours(crop):
    """The background (its corners) and the ink (the pixels furthest from it) of a piece of the picture."""
    import numpy as np
    back = np.median([crop[0, 0], crop[0, -1], crop[-1, 0], crop[-1, -1]], axis=0)
    crop = crop.reshape(-1, 3).astype(float)
    far = np.linalg.norm(crop - back, axis=1)
    ink = np.median(crop[far >= np.percentile(far, 95)], axis=0)
    return ["#%02x%02x%02x" % tuple(int(c) for c in colour) for colour in (back, ink)]


def main(file, lang):
    import numpy as np
    from PIL import Image
    image = Image.open(file).convert("RGB")
    os.unlink(file)
    out("stage", "Reading the screen")
    models = cutout.Models(max(2, (os.cpu_count() or 4) // 4))
    boxes = find(image, models[FIND])
    crops = [image.crop(b) for b in boxes]
    found = read(crops, models[READ])
    if unsure := [i for i, (_, sure) in enumerate(found) if sure < SURE]:
        for i, korean in zip(unsure, read([crops[i] for i in unsure], models[KOREAN])):
            found[i] = max(found[i], korean, key=lambda f: f[1])
    lines = paragraphs([(text, box) for (text, sure), box in zip(found, boxes) if sure > 0.6 and len(re.findall(r"[^\W\d_]", text)) > 1])
    if not lines:
        raise ValueError("No text found")
    out("stage", "Translating")
    pixels, some = np.asarray(image), False
    for (_, (a, b, c, d)), done in zip(lines, translate([text for text, _ in lines], language(lang))):
        if done:
            out("box", a, b, c - a, d - b, *colours(pixels[b:d, a:c]), done)
            some = True
    if not some:
        raise ValueError("Nothing to translate: the text is in your language already")


def start(args):
    """Gets what is missing, then goes on with the Python that has it."""
    out("stage", "Getting ready")
    FOLDER.mkdir(parents=True, exist_ok=True)
    cutout.DATA.mkdir(parents=True, exist_ok=True)
    held = open(FOLDER / "lock", "w")  # (closed and opened again while it downloads: the second one waits)
    fcntl.flock(held, fcntl.LOCK_EX)
    if wanted := [d for d in DOWNLOADS if not d[0].exists()]:
        cutout.download(wanted, lambda text: out("stage", text))
    cutout.runtime(lambda text: out("stage", text))
    os.execv(cutout.PYTHON, [str(cutout.PYTHON), "-I", os.path.abspath(__file__), "--ready", *args])


if __name__ == "__main__":
    try:
        if sys.argv[1] == "--ready":
            main(*sys.argv[2:4])
        else:
            start(sys.argv[1:3])
    except urllib.error.URLError:
        out("error", "No answer from the internet. Are you online?")
    except Exception as e:
        out("error", e if isinstance(e, (ValueError, RuntimeError)) and str(e) else "The translation failed: " + type(e).__name__)
