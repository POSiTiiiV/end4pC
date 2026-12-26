import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "scripts"))
import wallpaper_online as w
assert w.kpopping_path("/w", "G/I/a.jpg") == "/w/kpopping/G/I/a.jpg"
for bad in ("", "../a.jpg", "/etc/a", "G//a"):
    try:
        w.kpopping_path("/w", bad); raise SystemExit("accepted " + bad)
    except w.ApiError:
        pass
