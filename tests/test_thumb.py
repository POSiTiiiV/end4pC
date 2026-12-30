"""thumb.sh all: a list that is replaced while it runs is worked through too, and deleting the list ends it."""
import os, shutil, subprocess, sys, tempfile, time
from pathlib import Path

if not shutil.which("magick") or not shutil.which("chrt"):
    sys.exit(77)
script = Path(__file__).parent.parent / "scripts/thumb.sh"
if any(Path("/sys/class/power_supply").glob("*/online")) and not any(f.read_text().strip() == "1" for f in Path("/sys/class/power_supply").glob("*/online")):
    sys.exit(77)  # (on battery it waits)
with tempfile.TemporaryDirectory() as name:
    d = Path(name)
    subprocess.run(["magick", "-size", "1600x900", "plasma:", d / "a b.png"], check=True)
    outs = [d / f"{i}.whole.png" for i in range(12)]
    big = [d / f"{i}.hero.jpg" for i in range(3)]
    lines = lambda files: "".join(f"{d}/a b.png\t{f}\n" for f in files) + f"{d}/gone.png\t{d}/gone.whole.png\n"
    (d / "list").write_text(lines(outs))
    first = subprocess.Popen([script, "all", d / "list"])
    while not outs[0].exists():
        time.sleep(0.01)
    (d / "new").write_text(lines(big))
    os.rename(d / "new", d / "list")
    subprocess.run([script, "all", d / "list"], check=True, timeout=5)  # the job of the restarted shell: ends at the lock
    assert not big[0].exists() and first.poll() is None, "the first list was too short for this test"
    assert first.wait(60) == 0
    assert all(f.exists() for f in outs + big), "not all previews were made"
    assert not (d / "list").exists() and not (d / "list.now").exists()

    for f in outs:
        f.unlink()
    (d / "list").write_text(lines(outs))
    job = subprocess.Popen([script, "all", d / "list"])
    while not outs[0].exists():
        time.sleep(0.01)
    (d / "list").unlink()
    assert job.wait(20) == 0 and not outs[-1].exists(), "it goes on without its list"
print("previews: a new list is worked through too, without one it ends")
