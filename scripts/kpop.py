#!/usr/bin/env python3
"""The wallpaper picker's Kpopping and YouTube sources: a port of end4-pC's services/Kpopping.qml.

  kpop.py chips SOURCE QUERY          the chip row, the status text and what plays
  kpop.py search SOURCE QUERY PAGE    the same, then one page of tiles (page 1 starts again)
  kpop.py do SOURCE VERB [ARG]        a click: ARG is a tile id or a chip type (see VERBS)

SOURCE is kpopping or youtube. The picker (src/parts/08_shapes_selector.inc) only draws what this prints, one tab separated line each:
  chip TYPE LABEL ACTIVE | status TEXT | progress DONE/TOTAL (albums, as they load) | playing TITLE | pages N | item ID THUMB LABEL BADGES FLAGS (s saved, p playlist, q queued, c autoplay)
  query TEXT (put it in the search box and search) | search (search again) | reload (same, keep the scroll) | badge ID BADGES FLAGS FILE | gone ID
  preview PATH | wallpaper PATH (apply it) | close | note TEXT | error TEXT
The work is done by kpopping_bridge.py. Lists, recent searches and caches are the ones end4-pC uses.
"""
import contextlib
import fcntl
import hashlib
import io
import json
import os
import random
import re
import shutil
import signal
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import kpopping_bridge as kp  # noqa: E402
import wallpaper_fit as fit  # noqa: E402
import widget_places as places  # noqa: E402
import wallpaper_online as online  # noqa: E402

HOME = Path.home()
RUN = Path(os.environ.get("XDG_RUNTIME_DIR") or "/tmp")
STATE = Path(os.environ.get("XDG_STATE_HOME") or HOME / ".local/state") / "end4pC"
CONF = Path(os.environ.get("XDG_CONFIG_HOME") or HOME / ".config") / "illogical-impulse"
DATA = Path(os.environ.get("XDG_DATA_HOME") or HOME / ".local/share") / "end4pC"
THUMBS = Path(os.environ.get("XDG_CACHE_HOME") or HOME / ".cache") / "end4pC" / "online-thumbs"
VIEW, SHOWN, PREVIEW = STATE / "kpop.json", RUN / "end4pC-kpop.json", RUN / "end4pC-kpop-preview.json"
OPTIONS, KP_RECENT = CONF / "kpopping-youtube.json", kp.CACHE / "recent.json"
UPNEXT, COMING, JUMP = RUN / "kpopping-upnext.json", RUN / "kpopping-coming.json", RUN / "kpopping-jump.json"
COMMANDS, RESUME = RUN / "kpopping-commands.jsonl", RUN / "kpopping-state.json"
PLAYERS = ["^mpvpaper .*kpopping-mpv.sock", "^python3 .*kpopping_bridge.py yt-player"]
FEEDER = PLAYERS[1]
PAGE = 48
WATCH = "https://www.youtube.com/watch?v="


def out(*fields):
    print("\t".join(re.sub(r"[\t\r\n]+", " ", str(f)) for f in fields), flush=True)


@contextlib.contextmanager
def edit(path, default):
    """Change a JSON file under a lock. A file that exists but can't be read is never overwritten."""
    path.parent.mkdir(parents=True, exist_ok=True)
    with open(RUN / "end4pC-kpop.lock", "w") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        data = json.loads(path.read_text()) if path.exists() else default
        yield data
        tmp = path.with_name(path.name + ".part")
        tmp.write_text(json.dumps(data, indent=2, ensure_ascii=False) + "\n")
        os.replace(tmp, path)


def view(source):
    v = {"filters": ["sort:hot", "fills"] if source == "kpopping" else [], "entity": "", "query": "", "tab": "search"}
    return {**v, **kp.load(VIEW, {}).get(source, {})}


def set_view(source, **change):
    with edit(VIEW, {}) as d:
        d[source] = {**view(source), **change}


def shown(source):
    return kp.load(SHOWN, {}).get(source, {})


def options():
    return {"playlist": [], "recent": [], "muted": False, "loop": False, "shuffle": False, "autoplay": True, **kp.load(OPTIONS, {})}


def notify(title, body="", ms=4000):
    subprocess.run(["notify-send", "-a", "Wallpaper", "-t", str(ms), "-h", "string:x-canonical-private-synchronous:kpop", title, body])


def remember(source, query):
    def front(old):
        return [query] + [q for q in old if q.lower() != query.lower()][:7]
    if source == "youtube":
        with edit(OPTIONS, options()) as d:
            d["recent"] = front(d.get("recent", []))
    else:
        with edit(KP_RECENT, []) as d:
            d[:] = front(d)


# ---------------------------------------------------------------- kpopping: files and filters
def library():
    try:
        root = json.loads((DATA / "config.json").read_text())["wallpaperDir"]
    except (OSError, ValueError, KeyError):
        root = "~/Pictures/Wallpapers"
    return Path(root).expanduser() / "kpopping"


def photo_id(path):
    return str(path).rsplit("/", 1)[-1].rsplit("_", 1)[-1].rsplit(".", 1)[0]


def saved_index():
    """Photo id -> the file: saved names end in _<photo id>.<ext>."""
    return {photo_id(f): str(f) for f in library().rglob("*") if f.is_file() and f.suffix != ".part"}


def saved_path(photo, index):
    return photo.get("local") or index.get(photo_id(photo["save"]), "")


def save_target(root, rel):
    """Where a photo goes in the library; rel comes from the network."""
    parts = rel.split("/")
    if not rel or any(p in ("", ".", "..") for p in parts):
        raise ValueError("Unsafe file name.")
    return Path(root).joinpath(*parts)


def next_filters(old, chip, size=kp.DEFAULT_SCREEN):
    """Sort: one of three. Date range and category: one or none. The rest toggle, but a photo of another shape than the screen never fills it."""
    other = {"landscape", "portrait", "square"} - {kp.orientation(*size)}
    old = [f for f in old if not (chip == "fills" and f in other or chip in other and f == "fills")]
    prefix = next((p for p in ("sort:", "since:", "cat:") if chip.startswith(p)), None)
    rest = [f for f in old if f != chip and not (prefix and f.startswith(prefix))]
    return rest if chip in old and prefix != "sort:" else rest + [chip]


def one(filters, prefix):
    return next((f[len(prefix):] for f in filters if f.startswith(prefix)), "")


def monitors():
    try:
        return json.loads(subprocess.run(["hyprctl", "-j", "monitors"], capture_output=True, text=True, timeout=5).stdout)
    except (OSError, ValueError, subprocess.SubprocessError):
        return []


def screen():
    m = next((m for m in monitors() if m.get("focused")), None)
    return (m["width"], m["height"]) if m else kp.DEFAULT_SCREEN


class Progress(io.StringIO):
    """In place of stdout while the bridge searches: of what it prints, only the album count goes on to the picker."""
    def __init__(self):
        super().__init__()
        self.real = sys.stdout

    def write(self, text):
        if m := re.match(r'\{"progress": (\d+), "total": (\d+)', text):
            print("progress", f"{m[1]}/{m[2]}", sep="\t", file=self.real, flush=True)
        return len(text)


def load_kpopping(query, v, posts):
    f = v["filters"]
    with contextlib.redirect_stdout(Progress()):
        if "saved" in f:
            res = kp.saved_search(query, str(library()), v["entity"], one(f, "sort:"), one(f, "since:"))
        elif not query:
            return {"photos": [], "more": False}
        else:
            res = kp.search(query, posts, v["entity"], "tagged" in f, one(f, "sort:"), one(f, "cat:"), one(f, "since:"))
    if res["status"] != "ok":
        raise ValueError(res.get("message") or "The search failed.")
    size = screen()
    orient, buckets = {"landscape", "portrait", "square"} & set(f), {b for b, _ in kp.RES_BUCKETS} & set(f)
    photos = []
    for p in res["photos"]:
        w, h = p["width"], p["height"]
        if (not orient or kp.orientation(w, h) in orient) and (not buckets or kp.resolution(w, h) in buckets) and ("fills" not in f or kp.fills_screen(w, h, size)):
            photos.append({**p, "id": p["src"].rsplit("/", 1)[-1].rsplit(".", 1)[0], "fit": kp.auto_fit(w, h, size)})
    return {**res, "photos": photos}


# ---------------------------------------------------------------- youtube: lists
def coming_entries():
    entries = []
    for e in kp.load(COMING, []):
        vid = kp._vid(e.get("url"))
        if vid:
            entries.append({**e, "id": f"{vid}#{e['i']}", "vid": vid, "coming": True, "src": WATCH + vid})
    return entries


def list_entries(entries):
    return [{**e, "vid": e["id"], "src": WATCH + e["id"]} for e in entries]


def load_youtube(query, v, pages):
    if v["tab"] == "playlist":
        return {"photos": list_entries(options()["playlist"]), "more": False, "list": True}
    if v["tab"] == "queue":
        return {"photos": list_entries(kp.load(UPNEXT, [])) + coming_entries(), "more": False, "list": True}
    if not query:
        return {"photos": [], "more": False}
    res = kp.yt(query, pages)
    if res["status"] != "ok":
        raise ValueError(res.get("message") or "The search failed.")
    return {**res, "photos": [{**p, "vid": p["id"]} for p in res["photos"]]}


# ---------------------------------------------------------------- what the picker draws
def clock(sec):
    h, m, s = int(sec) // 3600, int(sec) % 3600 // 60, int(sec) % 60
    return f"{h}:{m:02}:{s:02}" if h else f"{m}:{s:02}"


def describe(source, p, ctx):
    """(label, badges, flags, saved file) of a tile."""
    if source == "youtube":
        mine, queued = p["vid"] in ctx["playlist"], p["vid"] in ctx["queue"] and not p.get("coming")
        badges = ([clock(p["duration"])] if p.get("duration") else []) + (["My playlist"] if mine else [])
        badges += ["Autoplay"] if p.get("coming") else ["Up next"] if queued else []
        label = p["title"] + (" · " + p["channel"] if p.get("channel") else "")
        return label, "|".join(badges), "p" * mine + "q" * queued + "c" * bool(p.get("coming")), ""
    path = saved_path(p, ctx["saved"])
    saved = bool(path)
    badges = ["Saved"] * saved + ["Fills" if p["fit"] == "fill" else "Whole", f"{p['width']}×{p['height']}"]
    label = f"{p['likes']} like{'' if p['likes'] == 1 else 's'} · {p['title']}" + (f" ({p['count']} photos)" if p.get("count", 0) > 1 else "")
    return label, "|".join(badges), "s" * saved, path


def context(source):
    if source == "youtube":
        return {"playlist": {e["id"] for e in options()["playlist"]}, "queue": {e["id"] for e in kp.load(UPNEXT, [])}}
    return {"saved": saved_index()}


def short_link(q):
    return re.sub(r"[/?#].*$", "", re.sub(r"^(https?://)?(www\.)?kpopping\.com/(kpics/|profiles/(idol|group)/)", "", q)) or q


KP_CHIPS = [("Hot", "sort:hot"), ("Newest", "sort:new"), ("Most liked", "sort:top"), None,
            ("Past week", "since:week"), ("Past month", "since:month"), ("Past year", "since:year"), None,
            ("SNS", "cat:sns"), ("Official", "cat:official"), ("Photoshoot", "cat:photoshoot"), ("Fan photos", "cat:fantaken"), ("Teasers", "cat:teaser"), None,
            ("Fills my screen", "fills"), ("Landscape", "landscape"), ("Portrait", "portrait"), ("Square", "square"),
            ("SD", "sd"), ("HD", "hd"), ("FHD", "fhd"), ("2K", "2k"), ("4K", "4k"), ("8K", "8k"), None, ("Saved only", "saved")]


def chips_kpopping(query):
    v, res = view("kpopping"), shown("kpopping")
    current = query and res.get("query") == query
    entity = (res.get("entity") or {}) if current else {}
    static, lead = KP_CHIPS, []
    if not query:
        lead = [(short_link(q), "recent:" + q) for q in kp.load(KP_RECENT, [])]
    elif entity.get("type") == "post":  # one post: who is in it
        lead = [("→ " + n, "recent:" + n) for n in res.get("related", [])]
        static = KP_CHIPS[KP_CHIPS.index(("Fills my screen", "fills")):]
    elif current:
        lead = [(c["label"], "entity:" + c["key"]) for c in res.get("candidates", [])]
    active = set(v["filters"]) | {"entity:" + entity.get("key", "")}
    tagged = [("+ Tagged", "tagged")] if entity.get("type") == "idol" else []
    return [(c and (*c, c[1] in active)) for c in lead + [None] * bool(lead) + static + tagged]


def chips_youtube(query, player):
    v, o = view("youtube"), options()
    n = len(kp.load(UPNEXT, [])) + len(kp.load(COMING, []))
    chips = []
    if player["up"]:
        chips += [("Play" if player["paused"] else "Pause", "yt:pause", False), ("Next", "yt:next", False), ("Stop", "yt:stop", False),
                  ("Muted" if o["muted"] else "Mute", "yt:mute", o["muted"]), None]
    else:
        r = kp.load(RESUME, {})
        if r.get("hidden") and (r.get("item") or {}).get("title"):
            chips += [("Resume: " + r["item"]["title"][:32], "yt:resume", False), None]
    tab = v["tab"]
    chips += [("Search", "yt:search", tab == "search"), ("My playlist" + (f" · {len(o['playlist'])}" if o["playlist"] else ""), "yt:playlist", tab == "playlist"),
              ("Up next" + (f" · {n}" if n else ""), "yt:queue", tab == "queue"), None]
    if tab == "queue" and player["up"]:
        chips += [("New Mix from this video", "yt:remix", False), None]
    elif tab == "playlist" and o["playlist"]:
        chips += [("Play My playlist", "yt:playall", False), None]
    elif tab == "search" and not query and o["recent"]:
        chips += [(q, "recent:" + q, False) for q in o["recent"][:5]] + [None]
    return chips + [("Loop video", "yt:loop", o["loop"]), ("Shuffle", "yt:shuffle", o["shuffle"]), ("Autoplay", "yt:autoplay", o["autoplay"])]


def status(source, query, v):
    if source == "youtube":
        if v["tab"] == "playlist":
            return "My playlist is empty. Shift+click a video to add it."
        if v["tab"] == "queue":
            return "Up next is empty. Ctrl+click a video to play it next."
        return "No videos found." if query else "Search YouTube or paste a video / playlist link."
    if "saved" in v["filters"]:
        return ("No saved photos of " + query if query else "No saved photos") + " match these filters."
    return "No photos match these filters." if query else "Type an idol or group name" + (", or pick a recent search above." if kp.load(KP_RECENT, []) else ".")


def print_chips(source, query):
    if source == "youtube":
        player = player_state()
        chips = chips_youtube(query, player)
        if player["up"]:
            out("playing", ("Loading: " if player["loading"] else "") + player["title"])
    else:
        chips = chips_kpopping(query)
    for c in chips:
        if c:
            out("chip", c[1], c[0], int(c[2]))
        else:
            out("chip", "sep", "", 0)
    out("status", status(source, query, view(source)))


# ---------------------------------------------------------------- search
def fresh_photos(photos, seen):
    seen, new = set(seen), []
    for p in photos:
        if p["id"] not in seen:
            seen.add(p["id"])
            new.append(p)
    return new


def thumb(source, p):
    """The tile's picture as a local file, "" when it can't be had."""
    try:
        if source == "youtube":
            return online.fetch_thumb("youtube", {"id": p["vid"], "thumb": f"https://i.ytimg.com/vi/{p['vid']}/mqdefault.jpg"}, str(THUMBS))["thumb"]
        if p["src"].startswith("https://"):
            url = kp.fetch_thumb(p["src"])[1]
            if url.startswith("file://"):
                return str(kp.thumb_file(p["src"]))
        if p.get("local"):
            small = THUMBS / (hashlib.sha1(p["local"].encode()).hexdigest()[:16] + ".jpg")
            if not small.exists():
                part = small.with_suffix(".part.jpg")  # (a newer search can stop this one half way)
                if subprocess.run(["ffmpeg", "-nostdin", "-v", "error", "-y", "-i", p["local"], "-vf", "scale=384:-2", str(part)], timeout=30, capture_output=True).returncode == 0:
                    part.replace(small)
            return str(small) if small.exists() else ""
    except (OSError, online.ApiError, subprocess.SubprocessError):
        pass
    return ""


def take_over(pidfile):
    """The picker searches as you type: the older search, and the yt-dlp it runs, stops."""
    with contextlib.suppress(OSError):  # (a process group of its own; started from a terminal it has one already)
        os.setsid()
    with contextlib.suppress(OSError, ValueError):
        old = int(pidfile.read_text())
        if b"kpop.py\0search\0" in Path(f"/proc/{old}/cmdline").read_bytes():
            os.killpg(old, signal.SIGTERM)
    pidfile.write_text(str(os.getpid()))


def search(source, query, page):
    query = query.strip()
    v = view(source)
    if source == "youtube" and v["tab"] != "search" and query and query != v["query"]:
        v["tab"] = "search"  # typing in My playlist goes back to searching
    if source == "kpopping" and query != v["query"]:
        v["entity"] = ""
    v["query"] = query
    set_view(source, **v)
    load = load_youtube if source == "youtube" else load_kpopping
    res = shown(source) if page > 1 else {}
    if res.get("query") != query:
        res = {}
    last = shown(source)
    again = page == 1 and query and last.get("view") == v and v["tab"] == "search" and "saved" not in v["filters"] and time.time() - last["time"] < 1800
    if again:  # the picker was closed and opened again: the same results, at once
        res = {**last, "seen": []}
    seen = res.get("seen", [])
    try:
        new = fresh_photos(res.get("photos", []), seen)
        for _ in range(4):  # a strict filter can leave a page nearly empty: look a few pages further
            if again and new or res and (len(new) >= PAGE or not res.get("more")):
                break
            loaded = res.get("loaded", 0) + 1
            res = {**load(query, v, loaded), "loaded": loaded}
            new = fresh_photos(res["photos"], seen)
    except Exception as e:
        print_chips(source, query)
        out("error", e if isinstance(e, ValueError) and str(e) else "No connection to the service.")
        return
    if view(source) != v:
        return  # another search or filter was picked meanwhile
    batch, rest = new[:PAGE], len(new) > PAGE or bool(res.get("more"))
    with edit(SHOWN, {}) as d:
        d[source] = {**res, "query": query, "seen": seen + [p["id"] for p in batch], "view": v, "time": last["time"] if again else time.time()}
    if query and page == 1 and v["tab"] == "search":
        remember(source, query)
    print_chips(source, query)
    THUMBS.mkdir(parents=True, exist_ok=True)
    with ThreadPoolExecutor(max_workers=16) as pool:
        thumbs = list(pool.map(lambda p: thumb(source, p), batch))
    if page == 1:
        online.prune(str(THUMBS))
        kp.prune(kp.CACHE / "thumbs", 30)
        kp.prune(kp.CACHE / "full", 7, keep=in_use())
    ctx = context(source)
    out("pages", page + 1 if rest else page)
    for p, t in zip(batch, thumbs):
        out("item", p["id"], t, *describe(source, p, ctx))


def in_use():
    """The wallpapers of both shells: a cached photo one of them shows must survive the prune."""
    try:
        return kp.in_use() | {(STATE / "wallpaper.txt").read_text().strip()}
    except OSError:
        return kp.in_use()


# ---------------------------------------------------------------- the player
def prop(name):
    try:
        return json.loads(kp.mpv(["get_property", name])).get("data")
    except (OSError, ValueError):
        return None


def feeder_up():
    try:
        pid = int(kp.YT_PID.read_text())
        return b"yt-player" in Path(f"/proc/{pid}/cmdline").read_bytes()
    except (OSError, ValueError):
        return False


def player_state():
    if not feeder_up():
        return {"up": False}
    job = kp.load(kp.CACHE / "yt-queue.json", {})
    playing = prop("pid") is not None
    title = prop("media-title") if playing else (job.get("first_item") or (job.get("queue") or [{}])[job.get("start") or 0]).get("title")
    return {"up": True, "title": title or "", "paused": bool(prop("pause")), "loading": not playing or bool(prop("user-data/kpopping/loading"))}


def yt_format(quality, sizes):
    """At most the screen's height (auto) or the cap, VP9 then H.264 before AV1: many GPUs can't decode AV1."""
    cap = max((min(s) for s in sizes), default=0) if quality == "auto" else 0 if quality == "best" else int(quality)
    h = f"[height<=?{cap}]" if cap else ""
    return "/".join([f"bestvideo{h}[vcodec^=vp09]+bestaudio", f"bestvideo{h}[vcodec^=avc1]+bestaudio", f"bestvideo{h}+bestaudio", f"best{h}", "best"])


def kill_players():
    for sig, wait in (("-TERM", 0.3), ("-KILL", 0)):
        for p in PLAYERS:
            subprocess.run(["pkill", sig, "-f", p])
        time.sleep(wait)


def launch(queue, start=0, mix=False, **extra):
    conf = kp.load(CONF / "config.json", {}).get("wallpaperSelector", {})
    fmt = yt_format(str(conf.get("kpoppingYtQuality") or "auto"), [(m["width"], m["height"]) for m in monitors()])
    muted = "yes" if options()["muted"] else "no"
    job = {"fifo": str(RUN / "kpopping-stream"), "format": fmt, "options": str(OPTIONS), "upnext": str(UPNEXT), "state": str(RESUME), "coming": str(COMING),
           "jump": str(JUMP), "commands": str(COMMANDS), "output": "", "start": start, "mix": mix, "queue": queue, "cache_gb": conf.get("kpoppingYtCacheGb") or 2,
           "mpv_opts": "hwdec=auto-safe video-sync=display-resample interpolation tscale=oversample no-osc panscan=1.0 keep-open=yes keep-open-pause=no "
                       f"load-scripts=no input-ipc-server={kp.MPV_SOCKET} ytdl=no idle=yes mute={muted}", **extra}
    kill_players()
    JUMP.unlink(missing_ok=True)
    COMMANDS.unlink(missing_ok=True)
    COMING.write_text("[]")
    file = kp.CACHE / "yt-queue.json"
    file.parent.mkdir(parents=True, exist_ok=True)
    file.write_text(json.dumps(job))
    subprocess.Popen(["python3", "-I", str(HERE / "kpopping_bridge.py"), "yt-player", str(file)], start_new_session=True,
                     stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    first = extra.get("first_item") or queue[start]
    cached = f"{kp._vid(first['url'])}.{hashlib.sha1(fmt.encode()).hexdigest()[:8]}.*"
    if not any(f.name.count(".") == 2 and f.suffix not in (".part", ".ytdl") for f in kp.YT_CACHE.glob(cached)):
        notify("YouTube wallpaper", f"Loading {first['title']}. It starts playing when it is ready.")
    out("close")


def entry(p):
    return {"url": WATCH + p["vid"], "title": p["title"], "channel": p.get("channel", "")}


def play_job(p, tab, res, upcoming, autoplay):
    """What a clicked video plays: (queue, start, mix, topup). A list plays on from it; a search result is followed by YouTube's Mix with Autoplay."""
    if tab == "queue":  # now, and the autoplay videos after it (what is queued stays queued)
        rest = [entry(e) for e in upcoming]
        return [entry(p)] + rest, 0, autoplay and not rest, bool(rest) and autoplay
    if res.get("list"):
        return [entry(x) for x in res["photos"]], next(i for i, x in enumerate(res["photos"]) if x["id"] == p["id"]), False, False
    return [entry(p)], 0, autoplay, False


def play(p):
    tab = view("youtube")["tab"]
    if tab == "queue":
        with edit(UPNEXT, []) as q:
            q[:] = [e for e in q if e["id"] != p["vid"]]
    queue, start, mix, topup = play_job(p, tab, shown("youtube"), coming_entries(), options()["autoplay"])
    launch(queue, start, mix, topup=topup)


def signal_feeder(sig):
    subprocess.run(["pkill", sig, "-f", FEEDER])


def stop():
    """The feeder saves the video, its position and the list (Resume), then closes; whatever is stuck is killed."""
    signal_feeder("-HUP")
    for _ in range(15):
        if not feeder_up():
            break
        time.sleep(0.1)
    kill_players()


def command(**c):
    if feeder_up():
        with open(COMMANDS, "a") as f:
            f.write(json.dumps(c) + "\n")
        time.sleep(1)  # the feeder applies it within half a second, then the list is right


def queue_toggle(p):
    if not feeder_up():
        return play(p)  # nothing playing: "play next" means now
    with edit(UPNEXT, []) as q:
        if any(e["id"] == p["vid"] for e in q):
            q[:] = [e for e in q if e["id"] != p["vid"]]
        else:
            q.append({"id": p["vid"], "title": p["title"], "channel": p.get("channel", ""), "duration": p.get("duration", 0), "url": WATCH + p["vid"]})


def queue_move(p, delta):
    """Queued videos stay ahead of the autoplay ones; the first autoplay one, moved up, joins the queue."""
    if p.get("coming"):
        if delta < 0 and p["i"] == next(iter(coming_entries()), {}).get("i"):
            queue_toggle(p)
            command(remove=p["i"], id=p["vid"])
        else:
            command(move=p["i"], delta=delta, id=p["vid"])
        return
    with edit(UPNEXT, []) as q:
        a = next((i for i, e in enumerate(q) if e["id"] == p["vid"]), None)
        if a is not None and 0 <= a + delta < len(q):
            q[a], q[a + delta] = q[a + delta], q[a]


def playlist_toggle(p):
    with edit(OPTIONS, options()) as d:
        old = d.setdefault("playlist", [])
        d["playlist"] = [e for e in old if e["id"] != p["vid"]]
        if len(d["playlist"]) == len(old):
            d["playlist"].append({"id": p["vid"], "title": p["title"], "channel": p.get("channel", ""), "duration": p.get("duration", 0)})


def do_youtube(verb, arg, query):
    tab = view("youtube")["tab"]
    if verb == "chip":
        name = arg.partition(":")[2]
        if arg.startswith("recent:"):
            set_view("youtube", tab="search")
            return out("query", name)
        if name in ("search", "playlist", "queue"):
            set_view("youtube", tab="search" if name == tab else name)
            return out("search")
        if name in ("loop", "shuffle", "autoplay", "mute"):
            key = "muted" if name == "mute" else name
            with edit(OPTIONS, options()) as d:
                d[key] = not d.get(key, key == "autoplay")
                on = d[key]
            if name == "mute" and feeder_up():
                kp.mpv(["set_property", "mute", on])
        elif name == "resume":
            r = kp.load(RESUME, {})
            if r.get("queue"):
                return launch(r["queue"], r.get("i") or 0, first_item=None if r.get("from_list") else r.get("item"), from_list=bool(r.get("from_list")),
                              seek=r.get("seek") or 0, topup=bool(r.get("topup")))
        elif name == "playall":
            mine = [entry(e) for e in list_entries(options()["playlist"])]
            if mine:
                return launch(mine, random.randrange(len(mine)) if options()["shuffle"] else 0)
        elif name == "pause":
            kp.mpv(["cycle", "pause"])
        elif name == "next":
            signal_feeder("-USR1")
            time.sleep(0.5)
        elif name == "stop":
            stop()
        elif name == "remix":
            command(remix=True)
        if tab == "queue":
            out("reload")
        return print_chips("youtube", query)
    if verb == "stop":
        return stop()
    if verb == "poll":  # while the picker is open: what plays, and Up next as the feeder changes it
        if tab == "queue" and [p["id"] for p in load_youtube("", view("youtube"), 1)["photos"]] != [p["id"] for p in shown("youtube").get("photos", [])]:
            out("reload")
        return print_chips("youtube", query)
    p = next((p for p in shown("youtube").get("photos", []) if p["id"] == arg), None)
    if not p:
        return None
    if verb == "click":
        if p.get("coming") and feeder_up():  # an autoplay video: the list goes on from it
            JUMP.write_text(json.dumps({"i": p["i"]}))
            signal_feeder("-USR1")
            return out("close")
        return play(p)
    if verb == "shift" and (tab != "queue" or p.get("coming")) or verb == "playlist":
        playlist_toggle(p)
        if tab == "playlist":
            with edit(SHOWN, {}) as d:
                d["youtube"]["photos"] = [q for q in d["youtube"]["photos"] if q["id"] != p["id"]]
            print_chips("youtube", query)
            return out("gone", p["id"])
    elif verb == "remove" and p.get("coming"):
        command(remove=p["i"], id=p["vid"])
    elif verb in ("up", "down"):
        queue_move(p, -1 if verb == "up" else 1)
    else:  # Ctrl+click, the Up next button, and Remove on a queued video
        queue_toggle(p)
        if p.get("coming"):
            command(remove=p["i"], id=p["vid"])
    if tab == "queue":
        return out("reload")
    print_chips("youtube", query)
    out("badge", p["id"], *describe("youtube", p, context("youtube"))[1:])


# ---------------------------------------------------------------- kpopping: preview and save
def hypr(what):
    return json.loads(subprocess.run(["hyprctl", "-j", what], capture_output=True, text=True, timeout=5).stdout)


def focus(workspace):
    subprocess.run(["hyprctl", "dispatch", f"hl.dsp.focus({{ workspace = {int(workspace)} }})"], capture_output=True)


def empty_workspace(here, used):
    """The current workspace if it has no windows, else the lowest-numbered empty one."""
    if here > 0 and here not in used:
        return here
    return next(n for n in range(1, len(used) + 2) if n not in used)


def fetch_full(p):
    """The full-size photo in the cache (kept 7 days)."""
    if p["src"].startswith("file://"):
        return Path(p["local"])
    file = kp.CACHE / "full" / p["src"].rsplit("/", 1)[-1]
    if not (file.exists() and file.stat().st_size):
        file.parent.mkdir(parents=True, exist_ok=True)
        data, _ = online.http_get(p["src"], binary=True)
        part = file.with_name(file.name + ".part")
        part.write_bytes(data)
        os.replace(part, file)
    os.utime(file)
    return file


def save_photo(p):
    have = saved_path(p, saved_index())
    if have:
        return have
    target = save_target(library(), p["save"])
    full = fetch_full(p)
    target.parent.mkdir(parents=True, exist_ok=True)
    part = target.with_name(target.name + ".part")
    shutil.copyfile(full, part)
    os.replace(part, target)
    return str(target)


def preview(p):
    here = hypr("activeworkspace").get("id", 0)
    empty = empty_workspace(here, {c["workspace"].get("id") for c in hypr("clients")})  # (special workspaces have no id)
    last = kp.load(PREVIEW, {})
    back = here if empty != here else last.get("back") if last.get("on") == here else None  # a second preview keeps the way back
    PREVIEW.write_text(json.dumps({"photo": p, "on": empty, "back": back, "path": ""}))
    for _ in range(3):  # (something may take you back: check again)
        if not PREVIEW.exists() or hypr("activeworkspace").get("id") == empty:
            break
        focus(empty)
        time.sleep(0.25)
    path = saved_path(p, saved_index()) or str(fetch_full(p))
    if not PREVIEW.exists():
        return  # Back was pressed while it loaded
    PREVIEW.write_text(json.dumps({"photo": p, "on": empty, "back": back, "path": path}))
    out("preview", path)


def end_preview(keep):
    d = kp.load(PREVIEW, {})
    PREVIEW.unlink(missing_ok=True)
    try:
        cached = d.get("path", "") if d.get("path", "").startswith(str(kp.CACHE)) else ""
        path = save_photo(d["photo"]) if keep and d.get("photo") else ""
        if cached:
            places.move(str(cached), str(path))
            fit.move(cached, path)  # the fit picked while previewing goes with the saved photo; Back forgets it
        if path:
            out("wallpaper", path)
    finally:
        if d.get("back") and hypr("activeworkspace").get("id") == d["on"]:  # only if you are still there
            focus(d["back"])


def file_url(path):
    return Path(path).as_uri()


def do_kpopping(verb, arg, query):
    if verb == "chip":
        kind, _, name = arg.partition(":")
        if kind == "recent":
            return out("query", name)
        if kind == "entity":
            set_view("kpopping", entity=name)
        else:
            set_view("kpopping", filters=next_filters(view("kpopping")["filters"], arg, screen()))
        print_chips("kpopping", query)
        return out("search")
    if verb in ("keep", "back"):
        return end_preview(verb == "keep")
    p = next((p for p in shown("kpopping").get("photos", []) if p["id"] == arg), None)
    if not p:
        return out("error", "This photo is not in the list any more: search again.")
    if verb == "click":
        return preview(p)
    if verb == "shift":
        out("wallpaper", save_photo(p))
        return out("badge", p["id"], *describe("kpopping", p, context("kpopping"))[1:])
    if verb == "download":
        path = save_photo(p)
        notify("Download complete", path)
        return out("badge", p["id"], *describe("kpopping", p, context("kpopping"))[1:])
    if verb == "post" and p.get("post"):
        return out("query", "https://kpopping.com/kpics/" + p["post"])
    if verb == "web" and p.get("post"):
        subprocess.Popen(["xdg-open", "https://kpopping.com/kpics/" + p["post"]], start_new_session=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        return out("close")
    path = saved_path(p, saved_index())
    if path and verb == "open":
        subprocess.Popen(["xdg-open", path], start_new_session=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        out("close")
    elif path and verb == "folder":
        shown_in = subprocess.run(["busctl", "--user", "call", "org.freedesktop.FileManager1", "/org/freedesktop/FileManager1", "org.freedesktop.FileManager1",
                                   "ShowItems", "ass", "1", file_url(path), ""], capture_output=True)
        if shown_in.returncode:
            subprocess.Popen(["xdg-open", os.path.dirname(path)], start_new_session=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        out("close")


VERBS = {"youtube": do_youtube, "kpopping": do_kpopping}


def main(a):
    if len(a) < 2 or a[1] not in VERBS:
        print(__doc__)
        return 2
    cmd, source, rest = a[0], a[1], a[2:] + ["", ""]
    try:
        if cmd == "chips":
            print_chips(source, rest[0])
        elif cmd == "last":  # the picker opens this source: its last search comes back
            if view(source)["tab"] == "queue" and not kp.load(UPNEXT, []) + kp.load(COMING, []):
                set_view(source, tab="search")  # nothing is queued any more
            print_chips(source, view(source)["query"])
            out("query", view(source)["query"])
        elif cmd == "search":
            take_over(RUN / "end4pC-kpop-search.pid")
            search(source, rest[0], int(rest[1] or 1))
        elif cmd == "do":
            VERBS[source](rest[0], rest[1], (a[4:] + [""])[0] or view(source)["query"])
    except Exception as e:  # (the picker waits for an answer, whatever went wrong)
        out("error", e if isinstance(e, (OSError, ValueError, online.ApiError)) else f"{type(e).__name__}: {e}")
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
