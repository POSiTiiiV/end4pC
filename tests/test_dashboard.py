#!/usr/bin/env python3
"""Every tab of the dashboard draws, and nothing that can be clicked lies outside the card. Needs the built shell (build/end4pC)."""
import os, pathlib, subprocess, sys, tempfile

exe = pathlib.Path(os.environ.get("END4PC", pathlib.Path(__file__).resolve().parent.parent / "build" / "end4pC"))
with tempfile.TemporaryDirectory() as home:
    env = {k: v for k, v in os.environ.items() if not k.startswith("XDG_") and k not in ("WAYLAND_DISPLAY", "DISPLAY")}
    out = pathlib.Path(home, "out")
    out.mkdir()
    run = subprocess.run([str(exe), "dashboard-png", "all", str(out)], env={**env, "HOME": home, "XDG_RUNTIME_DIR": home}, capture_output=True, text=True, timeout=60)
    assert run.returncode == 0, run.stderr
    names = {p.stem for p in out.glob("*.png")}
    assert {"home", "calendar", "weather", "system", "phone", "ai"} <= names and all(p.stat().st_size > 1500 for p in out.glob("*.png")), names
print("ok")
