#!/usr/bin/env python3
"""The open Claude Code sessions for Dashboard > AI, one line each: state, pid (0: it runs in the background), id, start time, folder, name.

Asks `claude agents --json`, which only looks at this computer and spends no tokens. Those that wait for an answer come first.
"""
import json
import os
import shutil
import subprocess
import sys

STATES = {"blocked": "waiting", "waiting": "waiting", "busy": "working", "working": "working", "running": "working"}
ORDER = ["waiting", "working", "ready"]


def rows(sessions, home):
    out = []
    for s in sessions if isinstance(sessions, list) else []:
        if not isinstance(s, dict):
            continue
        state = STATES.get(s.get("state")) or STATES.get(s.get("status")) or "ready"
        cwd = str(s.get("cwd") or "")
        folder = "~" + cwd[len(home):] if cwd == home or cwd.startswith(home + "/") else cwd
        started, pid = s.get("startedAt"), s.get("pid")
        ident = str(s.get("id") or "")
        out.append([state, str(pid if isinstance(pid, int) else 0), ident if ident.isalnum() else "-",
                    str(int(started / 1000) if isinstance(started, (int, float)) else 0), folder, str(s.get("name") or os.path.basename(cwd) or "Claude")])
    out.sort(key=lambda r: (ORDER.index(r[0]), -int(r[3])))
    return ["\t".join(" ".join(field.split()) for field in r) for r in out]


if __name__ == "__main__":
    exe = shutil.which("claude") or os.path.expanduser("~/.local/bin/claude")
    try:
        got = subprocess.run([exe, "agents", "--json"], stdin=subprocess.DEVNULL, capture_output=True, text=True, timeout=15)
        print("\n".join(rows(json.loads(got.stdout), os.path.expanduser("~"))))
    except (OSError, ValueError, subprocess.SubprocessError):
        sys.exit(1)
