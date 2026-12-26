#!/usr/bin/env python3
"""The lines scripts/claude_sessions.py makes of `claude agents --json`. Run: python3 tests/test_claude_sessions.py"""
import importlib.util
from pathlib import Path

spec = importlib.util.spec_from_file_location("claude_sessions", Path(__file__).parent.parent / "scripts" / "claude_sessions.py")
m = importlib.util.module_from_spec(spec)
spec.loader.exec_module(m)

got = [r.split("\t") for r in m.rows([
    {"pid": 7, "cwd": "/home/a", "kind": "interactive", "startedAt": 1000000, "name": "old", "status": "idle"},
    {"pid": 8, "cwd": "/home/a/x\ty", "kind": "interactive", "startedAt": 2000000, "name": "two\nlines", "status": "busy"},
    {"id": "ab12", "cwd": "/home/ab", "kind": "background", "startedAt": 3000000, "name": "asks", "state": "blocked"},
    {"id": "x; rm", "cwd": "/srv/thing", "startedAt": None}, "rubbish"], "/home/a")]
assert got == [["waiting", "0", "ab12", "3000", "/home/ab", "asks"], ["working", "8", "-", "2000", "~/x y", "two lines"],
               ["ready", "7", "-", "1000", "~", "old"], ["ready", "0", "-", "0", "/srv/thing", "thing"]], got
assert m.rows({"error": 1}, "/home/a") == []
print("ok")
