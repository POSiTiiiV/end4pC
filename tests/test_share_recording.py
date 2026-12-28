#!/usr/bin/env python3
"""scripts/share_recording.sh: the recording itself goes to the clipboard as a file, and no other file is made."""
import os, pathlib, subprocess, tempfile

script = pathlib.Path(__file__).resolve().parent.parent / "scripts" / "share_recording.sh"
with tempfile.TemporaryDirectory() as tmp:
    tmp = pathlib.Path(tmp)
    videos, bin_ = tmp / "my vidéos", tmp / "bin"
    videos.mkdir(), bin_.mkdir()
    # (stand-ins: no real notification, and the clipboard of the user stays as it is)
    (bin_ / "notify-send").write_text(f'#!/bin/sh\necho "$*" > "{tmp}/said"\n')
    (bin_ / "wl-copy").write_text(f'#!/bin/sh\n[ "$*" = "-t text/uri-list" ] && [ ! -e "{tmp}/broken" ] && cat > "{tmp}/clip"\n')
    for f in bin_.iterdir():
        f.chmod(0o755)
    run = lambda f: subprocess.run([str(script), str(f)], env={**os.environ, "PATH": f"{bin_}:{os.environ['PATH']}"}).returncode

    f = videos / "a b.mp4"
    f.write_bytes(b"x")
    assert run(f) == 0 and (tmp / "clip").read_bytes() == f.as_uri().encode() + b"\r\n"
    assert "Copied" in (tmp / "said").read_text() and list(videos.iterdir()) == [f]
    (tmp / "broken").touch()
    assert run(f) == 0 and "could not" in (tmp / "said").read_text()
    (videos / "empty.mp4").touch()  # (a recording that never started leaves the clipboard alone)
    assert run(videos / "empty.mp4") == 1
print("ok")
