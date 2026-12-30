#!/usr/bin/env python3
"""The song finder with a fake recorder and a fake songrec: what it says about a song, a silence and an unknown song."""
import os
import subprocess
import sys
import tempfile
from pathlib import Path

script = Path(__file__).resolve().parent.parent / "scripts/find_song.py"


def run(sound, answer, source="desktop"):
    with tempfile.TemporaryDirectory() as d:
        for name, text in {"parec": f"#!/bin/sh\necho \"$2\" > {d}/device\nexec {sys.executable} -c \"import sys,time\nwhile 1: sys.stdout.buffer.write({sound!r} * 800); sys.stdout.flush(); time.sleep(.05)\"\n",
                           "songrec": f"#!/bin/sh\ncat <<'E'\n{answer}\nE\n"}.items():
            Path(d, name).write_text(text)
            os.chmod(Path(d, name), 0o755)
        code = f"import sys; sys.path.insert(0, {str(script.parent)!r}); sys.dont_write_bytecode = True\nimport find_song as f; f.ASK_AT, f.END = (0.3, 0.6), 1.5; f.main({source!r})"
        got = subprocess.run([sys.executable, "-c", code], env={**os.environ, "PATH": d + ":" + os.environ["PATH"]}, capture_output=True, text=True, timeout=20).stdout.splitlines()
        assert got[0].startswith("pid\t") and any(line.startswith("level\t") for line in got), got
        return got[-1], Path(d, "device").read_text().strip()


assert run(b"\x00\x40", '{"track": {"title": "Delulu", "subtitle": "KiiiKiii", "url": "https://x/1"}}') == ("song\tDelulu\tKiiiKiii\thttps://x/1\t", "@DEFAULT_MONITOR@")
assert run(b"\x00\x40", '{"matches": []}', "mic") == ("error\tShazam does not know this one", "@DEFAULT_SOURCE@")
assert run(b"\x00\x00", "{}")[0] == "error\tIt is silent: play something first"
assert run(b"\x00\x40", "")[0] == "error\tNo answer from Shazam. Are you online?"
