#!/usr/bin/env python3
"""The parts of the screen translator that need neither its models nor the internet."""
import contextlib
import io
import json
import sys
from pathlib import Path

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "scripts"))
import screen_translate as t

assert [t.language(n) for n in ("en_IN.UTF-8", "C.UTF-8", "", "pt_BR.UTF-8", "zh_CN.UTF-8", "ko")] == ["en", "en", "en", "pt-BR", "zh-CN", "ko"]

# a sentence over two lines is one text; a menu, another column and a heading are not joined
line = lambda text, x, y, w, h=20: (text, [x, y, x + w, y + h])
texts = [text for text, _ in t.paragraphs([
    line("The first line of a long sentence", 10, 100, 300), line("goes on here.", 10, 125, 120), line("Another column of the same page", 400, 100, 300),
    line("Open", 10, 300, 50), line("Save as", 10, 322, 70), line("A heading that is long enough", 10, 400, 300, 40), line("and the text below", 10, 445, 280, 18),
    line("このアプリを終了しますか保存していない", 700, 100, 300), line("変更は失われます", 700, 125, 200)])]
assert sorted(texts) == sorted(["The first line of a long sentence goes on here.", "Another column of the same page", "Open", "Save as", "A heading that is long enough",
                                "and the text below", "このアプリを終了しますか保存していない変更は失われます"]), texts

asked = []


def answer(address, body, timeout):
    q = t.urllib.parse.parse_qs(body.decode())["q"]
    asked.append(len(q))
    return contextlib.closing(io.BytesIO(json.dumps([["Settings", "en"] if x == "Settings" else ["T " + x, "ko"] for x in q]).encode()))


t.urllib.request.urlopen = answer
many = ["Settings"] + ["text %d" % i for i in range(99)]
done = t.translate(many, "en")
assert sorted(asked) == [40, 60] and done[0] is None and done[1:] == ["T " + x for x in many[1:]], asked

try:
    import numpy as np
except ImportError:
    sys.exit(0)
mask = np.zeros((20, 30), bool)
mask[2:5, 3:12] = mask[10:14, 1:4] = mask[10:14, 8:11] = mask[13, 1:11] = True  # a bar, and a U whose arms meet in the last row
assert sorted(t.areas(mask)) == [[1, 10, 11, 14], [3, 2, 12, 5]], t.areas(mask)
