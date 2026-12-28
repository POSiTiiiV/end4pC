"""scripts/google_sync.py against a made-up Google on this computer: first merge, lost and partial answers, an ended login, changes on both sides, a login. Run: python3 tests/test_google_sync.py"""
import datetime as dt
import http.server
import json
import os
import random
import re
import tempfile
import threading
import urllib.parse
import urllib.request
from pathlib import Path

ROOT = tempfile.TemporaryDirectory()
os.environ.update(XDG_STATE_HOME=ROOT.name, HOME=ROOT.name, TZ="Europe/Berlin")
import importlib.util
spec = importlib.util.spec_from_file_location("google_sync", Path(__file__).parent.parent / "scripts" / "google_sync.py")
gs = importlib.util.module_from_spec(spec)
spec.loader.exec_module(gs)
cal = gs.cal
STATE = Path(gs.STATE)
FOLDER = STATE / "calendar"


class Google:
    """What it holds, and what goes wrong: `trouble(method, path)` gives None, "lost" (done, but the answer does not come), "cut" (half of the answer) or a code."""
    def __init__(self):
        self.tasks, self.calendars, self.log, self.n, self.clock, self.login = {}, {}, [], 0, 0, True
        self.trouble = lambda method, path: None
        self.page = 100
        self.scope = None

    def tick(self):
        self.clock += 1
        return (dt.datetime(2026, 12, 28, tzinfo=dt.timezone.utc) + dt.timedelta(minutes=2 * self.clock)).strftime("%Y-%m-%dT%H:%M:%S.000Z")

    def task(self, title, done=False, due=0, **more):
        self.n += 1
        body = {"title": title, "status": "completed" if done else "needsAction", **({"due": gs.for_google({"due": due})["due"]} if due else {}), **more}
        self.tasks[f"T{self.n}"] = {"id": f"T{self.n}", "updated": self.tick(), **body}
        return f"T{self.n}"

    def change(self, gid, **more):
        self.tasks[gid] = {k: v for k, v in {**self.tasks[gid], **more, "updated": self.tick()}.items() if v is not None}

    def answer(self, method, path, query, body, form):
        if path == "/token":
            if form["grant_type"] == "authorization_code":
                assert form["code"] == "C0DE" and form["code_verifier"] and form["redirect_uri"].startswith("http://127.0.0.1:")
                return 200, {"access_token": "A", "refresh_token": "R", "scope": self.scope}
            return (200, {"access_token": "A"}) if self.login and form["refresh_token"] == "R" else (400, {"error": "invalid_grant"})
        if path == "/tasks":
            if method == "POST":
                return 200, self.tasks[self.task(**{"title": "", **{k: v for k, v in body.items() if k != "status"}}, done=body.get("status") == "completed")] if "due" not in body else \
                    self.tasks[self.task(body["title"], body.get("status") == "completed", int(body["due"][:10].replace("-", "")))]
            some = [t for t in self.tasks.values() if t["updated"] >= query.get("updatedMin", "")]
            at = int(query.get("pageToken", 0))
            return 200, {"items": some[at:at + self.page], **({"nextPageToken": str(at + self.page)} if at + self.page < len(some) else {})}
        if m := re.fullmatch(r"/tasks/(\w+)(/move)?", path):
            t = self.tasks.get(m[1])
            if not t or t.get("deleted"):
                return 404, {}
            self.change(m[1], **({"parent": None} if m[2] else {"deleted": True} if method == "DELETE" else body))
            return (204, None) if method == "DELETE" else (200, self.tasks[m[1]])
        if path == "/cal/users/me/calendarList":
            return 200, {"items": [c["entry"] for c in self.calendars.values()]}
        if path == "/cal/users/me/calendarList/primary":
            return 200, next(c["entry"] for c in self.calendars.values() if c["entry"].get("primary"))
        if m := re.fullmatch(r"/cal/calendars/([^/]+)/events(?:/(\w+))?", path):
            name = urllib.parse.unquote(m[1])
            events = next(c["events"] for c in self.calendars.values() if name == c["entry"]["id"] or name == "primary" and c["entry"].get("primary"))
            if method == "POST":
                if body["id"] in events:
                    return 409, {}
                events[body["id"]] = {"status": "confirmed", **body}
                return 200, events[body["id"]]
            if method == "DELETE":
                if events.get(m[2], {"status": "cancelled"})["status"] == "cancelled":
                    return 410, {}
                events[m[2]]["status"] = "cancelled"
                return 204, None
            if m[2]:
                return (200, events[m[2]]) if m[2] in events else (404, {})
            return 200, {"etag": f'"{hash(json.dumps(events, sort_keys=True))}"', "items": [e for e in events.values() if e["status"] != "cancelled"]}
        return 404, {}


G = Google()


class Handler(http.server.BaseHTTPRequestHandler):
    def handle_one(self):
        url = urllib.parse.urlsplit(self.path)
        data = self.rfile.read(int(self.headers["Content-Length"] or 0)).decode()
        form = "form" in (self.headers["Content-Type"] or "")
        G.log.append((self.command, url.path))
        trouble = G.trouble(self.command, url.path)
        if isinstance(trouble, int):
            return self.reply(trouble, {})
        code, said = G.answer(self.command, url.path, dict(urllib.parse.parse_qsl(url.query)), json.loads(data) if data and not form else {}, dict(urllib.parse.parse_qsl(data)) if form else {})
        if trouble == "lost":
            return self.connection.close()
        if said and self.headers["If-None-Match"] and self.headers["If-None-Match"] == said.get("etag"):
            code, said = 304, None
        self.reply(code, said, trouble == "cut")

    def reply(self, code, said, cut=False):
        text = json.dumps(said).encode() if said is not None else b""
        self.send_response_only(code)
        at = dt.datetime(2026, 12, 28, tzinfo=dt.timezone.utc) + dt.timedelta(minutes=2 * G.clock)
        self.send_header("Date", at.strftime("%a, %d %b %Y %H:%M:%S GMT"))
        self.send_header("Content-Length", str(len(text)))
        self.end_headers()
        self.wfile.write(text[:len(text) // 2] if cut else text)

    do_GET = do_POST = do_PATCH = do_DELETE = handle_one

    def log_message(self, *_): pass


server = http.server.HTTPServer(("127.0.0.1", 0), Handler)
threading.Thread(target=server.serve_forever, daemon=True).start()
BASE = f"http://127.0.0.1:{server.server_port}"
gs.TOKEN, gs.REVOKE, gs.CALENDAR, gs.TASKS = BASE + "/token", BASE + "/revoke", BASE + "/cal", BASE + "/tasks"
KEYS = {}


def keyring(command, account, text=None):
    if command == "store":
        KEYS[account] = text
    elif command == "clear":
        KEYS.pop(account, None)
    return type("R", (), {"stdout": KEYS.get(account, ""), "returncode": 0})


gs.keyring = keyring


class Shell:
    """The shell's side, with the rules of googleApply() in src/parts/14rf_google.inc."""
    def __init__(self):
        self.items, self.number, self.n, self.gone, self.wrong = {}, 0, 0, [], ""

    def add(self, text, done="p", due=0):
        self.n += 1
        self.items[f"t{self.n}"] = [done, due, text]
        return f"t{self.n}"

    def ask(self):
        return [f"sync\t{self.number}", *(f"task\t{i}\t{d}\t{due}\t{text}" for i, (d, due, text) in self.items.items()), *("gone\t" + g for g in self.gone)]

    def apply(self, lines):
        for p in (line.split("\t") for line in lines):
            it = self.items.get(p[1])
            if p[0] == "set" and it:
                for k in range(3):
                    if str(it[k]) == p[2 + k]:
                        it[k] = int(p[5 + k]) if k == 1 else p[5 + k]
            elif p[0] == "del" and it and [str(v) for v in it] == p[2:5]:
                del self.items[p[1]]
            elif p[0] == "new" and not it:
                self.items[p[1]] = [p[2], int(p[3]), p[4]]
            elif p[0] == "gone":
                self.gone.remove(p[1] + "\t" + p[2])
            elif p[0] == "sync":
                self.number = int(p[1])
            elif p[0] == "wrong":
                self.wrong = p[1]

    def sync(self, meanwhile=None):
        lines = gs.sync(self.ask())
        if meanwhile:
            meanwhile()
        self.apply(lines)
        cal.sync(str(FOLDER))
        return lines

    def texts(self):
        return sorted(v[2] for v in self.items.values())


def there(done=True):
    return sorted(t["title"] for t in G.tasks.values() if not t.get("deleted") and (done or t["status"] != "completed"))


def same(S):
    mine = sorted((v[2], v[0] == "d", v[1]) for v in S.items.values())
    gids = {gid for b in [json.loads((STATE / "google/state.json").read_text())] for gid in [e["gid"] for e in b["base"].values()]}
    assert mine == sorted((t["title"], t["status"] == "completed", gs.seen(t)["due"]) for gid, t in G.tasks.items() if gid in gids and not t.get("deleted")), (mine, G.tasks)
    assert not [t for gid, t in G.tasks.items() if gid not in gids and not t.get("deleted") and t["status"] != "completed"]


def fresh():
    """Everything from the start, with the main account connected."""
    global G
    G = Google()
    for f in [*STATE.glob("*/*")]:
        f.unlink()
    (STATE / "google").mkdir(parents=True, exist_ok=True)
    FOLDER.mkdir(exist_ok=True)
    KEYS.clear()
    KEYS["main"] = json.dumps({"client_id": "I", "client_secret": "S", "refresh_token": "R"})
    (STATE / "google/accounts.txt").write_text("main\tme@example.org\n")
    G.calendars = {"me": {"entry": {"id": "me@example.org", "summary": "Me", "primary": True, "selected": True, "accessRole": "owner", "backgroundColor": "#123456"}, "events": {}}}
    return Shell()


def fails(what, text):
    try:
        what()
    except gs.Failed as e:
        assert text in str(e), e
        return
    raise AssertionError("it did not fail")


# ---- the first merge: both sides have something, one of them the same; what is long done does not come in; in parts
S = fresh()
G.page = 2
S.add("milk"); S.add("bread", "d"); S.add("tax", due=20270115); S.add("milk")
G.task("milk"); G.task("Trip"); G.task("old", True); G.task("tax", due=20270115); G.task(""); G.task("two\nlines\tx")
S.sync()
assert S.texts() == ["Trip", "bread", "milk", "milk", "tax", "two lines x"] and there() == ["", "Trip", "bread", "milk", "milk", "old", "tax", "two\nlines\tx"], (S.texts(), there())
assert "bread" in next((STATE / "google").glob("tasks-*.txt")).read_text()
G.log.clear()
assert S.sync() == ["wrong\t"] and not [m for m, p in G.log if m != "GET" and p != "/token"]  # nothing left to do
# ---- changes on either side, on both, and while a sync runs
S = fresh()
a, b, c, d, e, f = (S.add(t) for t in "abcdef")
S.sync(); S.sync()
gid = {t["title"]: i for i, t in G.tasks.items()}
S.items[a][2] = "a2"; G.change(gid["a"], due="2027-01-02T00:00:00.000Z")           # different fields: both
S.items[b][2] = "b mine"; G.change(gid["b"], title="b theirs")                     # the same one: Google's
del S.items[c]; G.change(gid["d"], deleted=True)                                   # deleted on one side
del S.items[e]; G.change(gid["e"], title="e2"); S.items[f][0] = "d"; G.change(gid["f"], deleted=True)  # deleted here, changed there, and the other way round
S.sync(meanwhile=lambda: (S.items[a].__setitem__(2, "a3"), S.add("typed meanwhile")))
assert S.items[a] == ["p", 20270102, "a3"] and S.texts() == ["a3", "b theirs", "e2", "f", "typed meanwhile"], S.items
S.sync(); S.sync()
assert there() == S.texts()
same(S)
S.items[a][1] = 0; S.sync()
assert "due" not in G.tasks[gid["a"]]
# a subtask outlives its task; a task that is gone at Google without a word
sub = G.task("sub", parent=gid["b"]); S.sync(); S.sync()
del S.items[b]; S.sync()
assert G.tasks[gid["b"]]["deleted"] and "sub" in there() and "parent" not in G.tasks[sub]
del G.tasks[sub]; next(v for v in S.items.values() if v[2] == "sub")[2] = "sub2"; S.sync(); S.sync()
assert there().count("sub2") == 1
same(S)
# ---- nothing is deleted when an answer fails, comes in half, or the login has ended
S = fresh()
for n in range(5): S.add(f"t{n}"); G.task(f"g{n}")
G.page = 2
G.trouble = lambda m, p: 500 if G.log.count(("GET", "/tasks")) == 3 else None  # (the third part of the first merge)
S.sync()
assert len(S.items) == 5 == len(there()) and S.wrong
G.trouble = lambda m, p: None
S.sync(); S.sync()
for trouble in (lambda m, p: "cut" if p == "/tasks" else None, lambda m, p: 500 if p == "/tasks" else None, lambda m, p: 401 if p != "/token" else None, lambda m, p: "lost"):
    G.trouble = trouble
    G.change("T1", title="g0" if G.tasks["T1"]["title"] == "g0 new" else "g0 new")
    S.sync()
    assert len(S.items) == 10 and len(there()) == 10 and S.wrong, S.wrong
G.trouble = lambda m, p: None
G.login = False
S.sync()
assert S.wrong == gs.SIGN_IN and len(S.items) == 10
G.login = True
S.sync(); S.sync()
same(S)
# ---- the answer to a new task gets lost, then it is changed, or deleted, before the next try
S = fresh(); S.sync(); S.sync()
x, y = S.add("x"), S.add("y")
G.trouble = lambda m, p: "lost" if m == "POST" and p == "/tasks" and ("POST", p) in G.log[:-1] else None
G.log.clear(); S.sync()
assert there() == ["x", "y"] and S.wrong
G.trouble = lambda m, p: None
S.items[x][2] = "x2"; del S.items[y]
S.sync(); S.sync()
assert there() == ["x2"] == S.texts(), (there(), S.texts())
# ---- the shell never gets the answer (it was closed), and the tasks file is lost or older
S = fresh(); S.add("mine"); G.task("theirs")
for _ in range(2):
    gs.sync(S.ask())
assert there() == ["mine", "theirs"]
S.sync(); S.sync(); same(S)
G.task("late"); G.change("T1", deleted=True); gs.sync(S.ask()); gs.sync(S.ask()); S.sync(); S.sync()
assert S.texts() == there() == ["late", "mine"]
S = Shell()
S.sync(); S.sync()
assert S.texts() == there() == ["late", "mine"]
# ---- all of it by chance: whatever goes wrong, both sides end up the same, and no task is lost or doubled
for seed in range(int(os.environ.get("SEEDS", 60))):
    R = random.Random(seed)
    S = fresh()
    G.page = R.choice((1, 3, 100))
    G.trouble = lambda m, p: R.choice((None, None, None, None, None, None, "lost", "cut", 500)) if R.trouble else None
    alive = set()  # the names that were added and never deleted: each must be there at the end
    for step in range(25):
        R.trouble = True
        for _ in range(R.randrange(4)):
            name = f"n{seed}.{step}.{R.random()}"
            live = [i for i, t in G.tasks.items() if not t.get("deleted")]
            kind = R.randrange(8)
            if kind < 2: S.add(name); alive.add(name)
            elif kind < 4: G.task(name); alive.add(name)
            elif kind == 4 and S.items: S.items[R.choice(sorted(S.items))][R.choice((0, 0, 1))] = R.choice(("p", 0))
            elif kind == 5 and live: G.change(R.choice(live), due=R.choice((None, "2027-02-03T00:00:00.000Z")))
            elif kind == 6 and S.items: alive.discard(S.items.pop(R.choice(sorted(S.items)))[2])
            elif kind == 7 and live: i = R.choice(live); alive.discard(G.tasks[i]["title"]); G.change(i, deleted=True)
        for v in S.items.values():  # (the letter and the number, each in its place)
            v[0], v[1] = v[0] if v[0] in ("p", "d") else "p", v[1] if isinstance(v[1], int) else 0
        lines = gs.sync(S.ask())
        if R.random() < 0.8: S.apply(lines)
    R.trouble = False
    S.sync(); S.sync(); S.sync()
    same(S)
    assert alive <= set(S.texts()) and len(set(S.texts())) == len(S.texts()), (seed, alive - set(S.texts()), S.texts())

# ---- events: typed here, once at Google whatever gets lost; removed again; calendars that are not ticked
S = fresh()
day = dt.date.today() + dt.timedelta(days=1)
def own(*names): (FOLDER / "own.ics").write_text("BEGIN:VCALENDAR\r\n" + "".join(f"BEGIN:VEVENT\r\nUID:{n}@x\r\nDTSTART:{day:%Y%m%d}T150000\r\nSUMMARY:{n}\\, there\r\nEND:VEVENT\r\n" for n in names) + "END:VCALENDAR\r\n")
def shown(): return sorted((r[10], r[5][0], r[11]) for r in (line.split("\t") for line in (FOLDER / "events.tsv").read_text().splitlines()))
def row(title): return next(r for r in (line.split("\t") for line in (FOLDER / "events.tsv").read_text().splitlines()) if r[10] == title)
at = {"start": {"dateTime": f"{day}T10:00:00+05:30"}, "end": {"dateTime": f"{day}T11:00:00+05:30"}, "status": "confirmed"}
G.calendars["me"]["events"] = {
    "e1": {"id": "e1", "summary": "Call; now", "hangoutLink": "https://meet.google.com/abc", **at},
    "e2": {"id": "e2", "summary": "Party", "attendees": [{"self": True}, {}], **at},
    "e3": {"id": "e3", "summary": "Trip", "start": {"date": str(day)}, "end": {"date": str(day + dt.timedelta(days=2))}, "status": "confirmed"},
    "e4": {"id": "e4", "eventType": "workingLocation", "summary": "Home", **at}}
G.calendars["work"] = {"entry": {"id": "work", "summary": "Work", "accessRole": "reader", "selected": True}, "events": {"w1": {"id": "w1", "summary": "Meeting", **at}}}
G.calendars["off"] = {"entry": {"id": "off", "summary": "Off", "accessRole": "owner"}, "events": {"o1": {"id": "o1", "summary": "Hidden", **at}}}
own("dentist")
G.trouble = lambda m, p: 500 if m == "GET" and p.endswith("/events") else None
S.sync()
assert shown() == [("dentist, there", "o", "")] and S.wrong  # (it is at Google, but the shell could not read it there yet)
assert len(G.calendars["me"]["events"]) == 5
G.trouble = lambda m, p: "lost" if m == "POST" and "events" in p else None
own("dentist", "lunch")
S.sync()
assert [t for t, *_ in shown()].count("lunch, there") == 1 == [t for t, *_ in shown()].count("dentist, there") and S.wrong
G.trouble = lambda m, p: None
S.sync()
assert len(G.calendars["me"]["events"]) == 6 and [t for t, *_ in shown()].count("lunch, there") == 1 and not S.wrong
G.calendars["me"]["events"][gs.event_id("lunch@x")]["status"] = "cancelled"  # (deleted at Google: it stays deleted)
S.sync()
assert shown() == [("Call; now", "g", "1"), ("Meeting", "g", ""), ("Party", "g", ""), ("Trip", "g", "1"), ("dentist, there", "g", "1")], shown()
assert row("Trip")[3:5] == [f"{day:%Y%m%d}", f"{day + dt.timedelta(days=1):%Y%m%d}"] and row("Call; now")[7:9] == ["1", "https://meet.google.com/abc"]
assert int(row("dentist, there")[1]) == int(dt.datetime(day.year, day.month, day.day, 15).timestamp()) and int(row("Call; now")[1]) == int(dt.datetime.fromisoformat(at["start"]["dateTime"]).timestamp())
G.log.clear(); before = (FOLDER / f"{row('Trip')[5]}.ics").stat().st_mtime_ns
S.sync()
assert before == (FOLDER / f"{row('Trip')[5]}.ics").stat().st_mtime_ns  # as it was: not written again
# removed in the shell: hidden at once, and it goes at Google as soon as that works
S.gone = ["\t".join(row("Trip")[5:7]), "\t".join(row("dentist, there")[5:7])]
(FOLDER / "google-gone.txt").write_text("\n".join(S.gone))
cal.sync(str(FOLDER))
assert [t for t, *_ in shown()] == ["Call; now", "Meeting", "Party"]
G.trouble = lambda m, p: "lost" if m == "DELETE" else None
S.sync()
assert len(S.gone) == 2
G.trouble = lambda m, p: None
S.sync()
(FOLDER / "google-gone.txt").write_text("\n".join(S.gone)); cal.sync(str(FOLDER))
assert not S.gone and [t for t, *_ in shown()] == ["Call; now", "Meeting", "Party"] and G.calendars["me"]["events"]["e3"]["status"] == "cancelled"
# removed while it is on its way, then undone
S.sync()
G.trouble = lambda m, p: own("dentist") if m == "POST" and "events" in p else None
own("dentist", "quick"); S.sync()
assert "quick, there" not in [t for t, *_ in shown()]
G.trouble = lambda m, p: None
own("dentist", "quick"); S.sync()
assert [t for t, *_ in shown()].count("quick, there") == 1
# no connection, an ended login, a calendar that is not ticked any more
kept = shown()
for trouble in (lambda m, p: 500, lambda m, p: "cut", lambda m, p: 400 if p == "/token" else None):
    G.trouble = trouble; S.sync()
    assert shown() == kept and S.wrong and all(line.split("\t")[2] for line in (FOLDER / "status.txt").read_text().splitlines())
G.trouble = lambda m, p: None
G.calendars["work"]["entry"]["selected"] = False
S.sync()
assert "Meeting" not in [t for t, *_ in shown()] and len([*FOLDER.glob("g*.ics")]) == 1 and not S.wrong

# ---- the login: PKCE, a strange answer, too little allowed, a second account, and forgetting them
S = fresh(); KEYS.clear(); (STATE / "google/accounts.txt").unlink()
client = Path(ROOT.name) / "client.json"
client.write_text(json.dumps({"installed": {"client_id": "I", "client_secret": "S"}}))
def browser(url, code="C0DE"):
    q = dict(urllib.parse.parse_qsl(urllib.parse.urlsplit(url).query))
    assert q["code_challenge_method"] == "S256"
    def visit():
        try: urllib.request.urlopen(q["redirect_uri"] + "/?code=EVIL&state=no")
        except urllib.error.HTTPError as e: assert e.code == 404
        urllib.request.urlopen(q["redirect_uri"] + f"/?code={code}&state={q['state']}").read()
    threading.Thread(target=visit).start()
G.scope = " ".join(gs.SCOPES)
fails(lambda: gs.login(str(client), False, browser), "tick every box")
assert not KEYS
fails(lambda: gs.login(str(client), True, browser), "main account first")
G.scope += " " + gs.TASKS_SCOPE
gs.login(str(client), False, browser)
assert (STATE / "google/accounts.txt").read_text() == "main\tme@example.org\n" and json.loads(KEYS["main"])["refresh_token"] == "R"
S.add("kept"); S.sync(); S.sync()
fails(lambda: gs.login(str(client), True, browser), "main account")
G.calendars["me"]["entry"]["id"] = "college@example.org"
fails(lambda: gs.login(str(client), False, browser), "logout first")
gs.login(str(client), True, browser)
assert len(gs.accounts()) == 2 and len(KEYS) == 2
G.log.clear(); S.sync()
assert G.log.count(("GET", "/tasks")) == 1 and len((FOLDER / "google.txt").read_text().splitlines()) == 2 and G.log.count(("POST", "/token")) == 2
client.write_text("{}")
fails(lambda: gs.login(str(client), False, browser), "Desktop app")
gs.logout()
assert not KEYS and not (FOLDER / "google.txt").exists() and S.texts() == ["kept"] and there() == ["kept"]
print("ok")
