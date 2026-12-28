#!/usr/bin/env python3
"""scripts/share_recording.sh: never a second file next to the recording; a copy in the cache only when phones need one."""
import os, pathlib, subprocess, tempfile, urllib.parse

script = pathlib.Path(__file__).resolve().parent.parent / "scripts" / "share_recording.sh"
with tempfile.TemporaryDirectory() as tmp:
    tmp = pathlib.Path(tmp)
    videos, bin_, cache = tmp / "my videos", tmp / "bin", tmp / "cache" / "end4pC" / "share"
    videos.mkdir(), bin_.mkdir(), cache.mkdir(parents=True)
    # (stand-ins: no real notification, and the clipboard of the user stays as it is)
    (bin_ / "notify-send").write_text('#!/bin/sh\ncase "$*" in *share=Share*) echo share;; esac\n')
    (bin_ / "wl-copy").write_text(f'#!/bin/sh\ncat > "{tmp}/clip"\n')
    for f in bin_.iterdir():
        f.chmod(0o755)
    old = cache / "old.mp4"
    old.write_text("x")
    os.utime(old, (1, 1))

    def share(profile):
        f = videos / f"{profile}.mp4"
        subprocess.run(["ffmpeg", "-v", "error", "-f", "lavfi", "-i", "testsrc=d=1:s=320x240:r=60", "-c:v", "libx264", "-pix_fmt", "yuv420p",
                        "-profile:v", profile, "-bf", "0", str(f)], check=True)
        subprocess.run([str(script), str(f)], check=True,
                       env={**os.environ, "PATH": f"{bin_}:{os.environ['PATH']}", "XDG_CACHE_HOME": str(tmp / "cache")})
        return f, pathlib.Path(urllib.parse.unquote((tmp / "clip").read_text().strip().removeprefix("file://")))

    f, shared = share("main")
    assert shared == f and old.exists(), shared
    f, shared = share("high")
    assert shared == cache / "high.mp4" and shared.stat().st_size > 0 and not old.exists(), shared
    assert sorted(p.name for p in videos.iterdir()) == ["high.mp4", "main.mp4"]
    assert [p.name for p in cache.iterdir()] == ["high.mp4"]
print("ok")
