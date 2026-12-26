"""The limits of Claude Code in scripts/ai-usage.py: read from its own file, refreshed when old, empty after a reset. Run: python3 tests/test_ai_usage.py"""
import importlib.util
import json
import os
import tempfile
import time
from pathlib import Path

spec = importlib.util.spec_from_file_location("ai_usage", Path(__file__).parent.parent / "scripts" / "ai-usage.py")
ai = importlib.util.module_from_spec(spec)
spec.loader.exec_module(ai)


def iso(t):
    return time.strftime("%Y-%m-%dT%H:%M:%S+00:00", time.gmtime(t))


with tempfile.TemporaryDirectory() as home:
    os.environ.update(HOME=home, XDG_CACHE_HOME=home + "/cache", PATH=home + "/bin:" + os.environ["PATH"])
    asked = Path(home, "asked")
    Path(home, "bin").mkdir()
    Path(home, "bin/claude").write_text(f"#!/bin/sh\necho x >> {asked}\n")
    Path(home, "bin/claude").chmod(0o755)
    now = int(time.time())

    def write(read, reset=now + 3600):
        Path(home, ".claude.json").write_text(json.dumps({"cachedUsageUtilization": {"fetchedAtMs": read * 1000, "utilization": {
            "five_hour": {"utilization": 20, "utilization_precise": 19.4, "resets_at": iso(reset)},
            "seven_day": {"utilization": 13, "resets_at": iso(now + 90000)}}}}))

    assert ai.claude() == {"available": False}  # no Claude Code here
    Path(home, ".claude").mkdir()
    write(now)
    got = ai.claude()
    assert got["available"] and abs(got["percentage"] - 0.194) < 1e-9 and got["resetsAt"] == now + 3600, got
    assert got["weeklyAvailable"] and got["weeklyPercentage"] == 0.13 and got["weeklyResetsAt"] == now + 90000, got
    assert not asked.exists()  # fresh numbers: nothing is asked

    write(now - 4000)
    assert ai.claude()["available"] and ai.claude()["available"]
    assert asked.read_text() == "x\n"  # old ones: asked once, not on every read

    write(now, reset=now - 5)
    assert ai.claude()["percentage"] == 0  # the window has started over

    Path(home, ".claude.json").write_text("{}")
    assert ai.claude()["available"] is False
print("ok")
