#!/usr/bin/env python3
"""Google Calendar and Google Tasks for the dashboard and the widgets.
usage: google_sync.py login CLIENT.json              the main account: its calendars, and its default task list
       google_sync.py login CLIENT.json --calendars  one more account, only its calendars
       google_sync.py logout                         forgets every account; what is in the shell and at Google stays
       google_sync.py sync                           what the shell runs: reads its tasks, and prints what to change in them
CLIENT.json is the "Desktop app" client of your own Google Cloud project (docs/features.md). It goes into the system keyring with the login, never into a file.
sync reads   sync TAB number | task TAB id TAB d|p TAB due TAB text | gone TAB calendar TAB event       (due: yyyymmdd or 0; gone: an event to remove at Google)
and prints   set TAB id TAB old d|p, due, text TAB new d|p, due, text | del TAB id TAB d|p, due, text | new TAB id TAB d|p, due, text | gone TAB calendar TAB event
             | sync TAB number (these changes; the shell keeps it with its tasks, so that a lost answer is noticed) | wrong TAB what went wrong
<state>/google     accounts.txt (id TAB address, the main one first), state.json (what both sides had after the last sync), tasks-*.txt (the tasks of the shell before a first sync)
<state>/calendar   google.txt, google-pushed.txt and g*.ics, see calendar_sync.py"""
import base64
import datetime as dt
import email.utils
import fcntl
import hashlib
import http.client
import http.server
import json
import os
import re
import secrets
import subprocess
import sys
import time
import urllib.error
import urllib.parse
import urllib.request

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import calendar_sync as cal

AUTH = "https://accounts.google.com/o/oauth2/v2/auth"
TOKEN = "https://oauth2.googleapis.com/token"
REVOKE = "https://oauth2.googleapis.com/revoke"
CALENDAR = "https://www.googleapis.com/calendar/v3"
TASKS = "https://tasks.googleapis.com/tasks/v1/lists/@default/tasks"
SCOPES = ["https://www.googleapis.com/auth/calendar.events", "https://www.googleapis.com/auth/calendar.calendarlist.readonly"]
TASKS_SCOPE = "https://www.googleapis.com/auth/tasks"
FIELDS = "etag,nextPageToken,items(id,status,summary,location,description,start,end,hangoutLink,conferenceData/entryPoints(entryPointType,uri),attendees/self,eventType)"
SIGN_IN = "Sign in to Google again"
STATE = (os.environ.get("XDG_STATE_HOME") or os.path.expanduser("~/.local/state")) + "/end4pC"


class Failed(Exception):
    def __init__(self, text, code=0):
        super().__init__(text)
        self.code = code


# ---------------------------------------------------------------- the web and the keyring
def call(method, url, token="", body=None, form=None, headers=None, **query):
    """(the answer, its headers); Failed when it did not come, or not whole."""
    head = {"User-Agent": "end4pC", **(headers or {})}
    data = None
    if token:
        head["Authorization"] = "Bearer " + token
    if body is not None:
        data, head["Content-Type"] = json.dumps(body).encode(), "application/json"
    if form is not None:
        data = urllib.parse.urlencode(form).encode()
    try:
        with urllib.request.urlopen(urllib.request.Request(url + ("?" + urllib.parse.urlencode(query) if query else ""), data, head, method=method), timeout=30) as r:
            text = r.read()
            return json.loads(text) if text else {}, r.headers
    except urllib.error.HTTPError as e:
        try:
            said = e.read(100000).decode("utf-8", "replace")
        except (OSError, http.client.HTTPException):
            said = ""
        if e.code == 401 or "invalid_grant" in said or "ACCESS_TOKEN_SCOPE_INSUFFICIENT" in said:
            raise Failed(SIGN_IN, 401) from None
        if "invalid_client" in said or "deleted_client" in said:
            raise Failed("Google does not know this client any more", 401) from None
        if "accessNotConfigured" in said or "SERVICE_DISABLED" in said:
            raise Failed("Enable the Calendar and Tasks APIs", 429) from None
        if "LimitExceeded" in said or "quotaExceeded" in said or e.code >= 500:
            raise Failed("Google is busy", 429) from None
        raise Failed(f"Error {e.code}", e.code) from None
    except (OSError, ValueError, http.client.HTTPException):
        raise Failed("No connection") from None


def pages(url, token, **query):
    """The answers to a question that Google gives in parts: all of them, or Failed."""
    while True:
        answer, headers = call("GET", url, token, **query)
        yield answer, headers
        if not answer.get("nextPageToken"):
            return
        query = {**query, "pageToken": answer["nextPageToken"]}
        query.pop("headers", None)


def keyring(command, account, text=None):
    label = ["--label=end4pC Google"] if command == "store" else []
    try:
        return subprocess.run(["secret-tool", command, *label, "application", "end4pC", "provider", "google", "account", account], input=text, capture_output=True, text=True, timeout=60)
    except (OSError, subprocess.SubprocessError):
        raise Failed("No access to the keyring (secret-tool)") from None


def access(account):
    """A token for the next hour."""
    try:
        login = json.loads(keyring("lookup", account).stdout)
    except ValueError:
        raise Failed("The keyring has no Google login") from None
    return call("POST", TOKEN, form={**login, "grant_type": "refresh_token"})[0]["access_token"]


# ---------------------------------------------------------------- files
def load_state():
    try:
        with open(f"{STATE}/google/state.json", encoding="utf-8") as f:
            return json.load(f)
    except (OSError, ValueError):
        return {}


def save_state(state):
    cal.save(f"{STATE}/google/state.json", json.dumps(state))


def accounts():
    return [line.split("\t") for line in (cal.read(f"{STATE}/google/accounts.txt") or "").splitlines() if line.count("\t") == 1]


def lock():
    """One at a time; None when another one is at work."""
    os.makedirs(f"{STATE}/google", exist_ok=True)
    os.makedirs(f"{STATE}/calendar", exist_ok=True)
    f = open(f"{STATE}/google/lock", "w")
    try:
        fcntl.flock(f, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except OSError:
        return None
    return f


# ---------------------------------------------------------------- tasks
def one_line(text):
    return re.sub(r"[\x00-\x1f\x7f]+", " ", text).strip()[:1024]  # (the most Google takes)


def seen(task, before=None):
    """What the shell knows of a task of Google. Without a title it keeps the one it had."""
    return {"title": one_line(task.get("title") or "") or (before or {}).get("title", ""), "done": task.get("status") == "completed",
            "due": int(re.sub(r"\D", "", (task.get("due") or "0")[:10]))}


def fields(entry):
    return {k: entry[k] for k in ("title", "done", "due")}


def for_google(new):
    out = {}
    if "title" in new:
        out["title"] = new["title"]
    if "done" in new:
        out["status"] = "completed" if new["done"] else "needsAction"
    if "due" in new:
        day = f"{new['due']:08d}"
        out["due"] = f"{day[:4]}-{day[4:6]}-{day[6:]}T00:00:00.000Z" if new["due"] else None
    return out


def tsv(entry):
    return f"{'d' if entry['done'] else 'p'}\t{entry['due']}\t{entry.get('raw', entry['title'])}"


def sync_tasks(token, state, number, local):
    """Brings both sides together; gives the lines for the shell. Nothing counts as done before the shell has said that it has them.
    state: base (id -> what both sides had, and its id there), since (changes from then on are asked for), number, sending (tasks on their way to Google), waiting (what the shell must confirm)."""
    waiting = state.pop("waiting", None)
    if waiting and number == waiting["number"]:
        state.update(base=waiting["base"], since=waiting["since"], number=number)
    elif waiting and number == state.get("number", 0):  # the shell never got them
        state["waiting"] = waiting
        return waiting["lines"]
    known = "since" in state and number == state["number"]  # (else: the first time, or not the tasks of the last time. Then nothing is deleted, on either side)
    if not known and local:
        cal.save(f"{STATE}/google/tasks-{int(time.time())}.txt", "".join(tsv(t) + "\n" for t in local.values()))

    remote, since = {}, ""
    for answer, headers in pages(TASKS, token, maxResults=100, showCompleted="true", showHidden="true", showDeleted="true", **({"updatedMin": state["since"]} if known else {})):
        if not since:  # by the clock of Google
            at = email.utils.parsedate_to_datetime(headers["Date"]) if headers["Date"] else dt.datetime.now(dt.timezone.utc) - dt.timedelta(hours=1)
            since = (at - dt.timedelta(minutes=1)).astimezone(dt.timezone.utc).strftime("%Y-%m-%dT%H:%M:%S.000Z")
        for t in answer.get("items", []):
            remote[t["id"]] = t

    base = {i: b for i, b in state.get("base", {}).items() if known or i in local}
    ids = {b["gid"] for b in base.values()}
    fresh = {gid: t for gid, t in remote.items() if gid not in ids and not t.get("deleted")}
    late = set()
    for i, sent in state.get("sending", {}).items():  # sent the last time, and the answer got lost
        twin = next((gid for gid, t in fresh.items() if seen(t) == sent or seen(t)["title"] == sent["title"] and not seen(t)["done"]), None)  # (its day may have changed there already)
        if twin and (known or i in local):
            base[i] = {**sent, "gid": twin}
            late.add(i)
            del fresh[twin]

    new, lines, create = {}, [], []
    for i in [*base, *(i for i in local if i not in base)]:
        mine, b = local.get(i), base.get(i)
        if b is None:
            twin = next((gid for gid, t in fresh.items() if seen(t) == fields(mine)), None)
            if twin:
                new[i] = {**fields(mine), "gid": twin, "parent": fresh.pop(twin).get("parent")}
            else:
                create.append(i)
            continue
        gid, there = b["gid"], remote.get(b["gid"])
        had = fields(b) if known or i in late else fields(mine)  # (not known: what Google says counts)
        theirs = None if there and there.get("deleted") or not there and not known else seen(there, b) if there else had
        parent = there.get("parent") if there else b.get("parent")
        if mine is None:
            if theirs is None:
                continue
            if theirs != had:  # changed there, deleted here: it stays
                lines.append(f"new\t{i}\t{tsv(theirs)}")
                new[i] = {**theirs, "gid": gid, "parent": parent}
                continue
            children = [c["gid"] for j, c in base.items() if j in local and remote.get(c["gid"], c).get("parent") == gid] + [c for c, t in fresh.items() if t.get("parent") == gid]
            for url in [*(f"{TASKS}/{c}/move" for c in children), f"{TASKS}/{gid}"]:  # its subtasks are tasks of their own here: they do not go with it
                try:
                    call("POST" if url.endswith("/move") else "DELETE", url, token)
                except Failed as e:
                    if e.code not in (404, 410):
                        raise
        elif theirs is None:
            if known and fields(mine) == had:
                lines.append(f"del\t{i}\t{tsv(mine)}")
            else:
                create.append(i)
        else:
            both = {k: theirs[k] if mine[k] == had[k] or theirs[k] != had[k] else mine[k] for k in had}
            change = {k: v for k, v in both.items() if v != theirs[k]}
            if change:
                try:
                    call("PATCH", f"{TASKS}/{gid}", token, for_google(change))
                except Failed as e:
                    if e.code == 404:
                        create.append(i)
                    elif e.code == 400:
                        new[i] = b
                    if e.code not in (400, 404):
                        raise
                    continue
            if both != fields(mine):
                lines.append(f"set\t{i}\t{tsv(mine)}\t{tsv({**both, 'raw': mine['raw'] if both['title'] == mine['title'] else both['title']})}")
            new[i] = {**both, "gid": gid, "parent": parent}

    if create:
        state["sending"] = {**state.get("sending", {}), **{i: fields(local[i]) for i in create}}
        save_state(state)
    for i in create:
        try:
            new[i] = {**fields(local[i]), "gid": call("POST", TASKS, token, {k: v for k, v in for_google(local[i]).items() if v})[0]["id"]}
        except Failed as e:
            if e.code != 400:
                raise
    for gid, t in fresh.items():
        if seen(t)["title"] and not seen(t)["done"]:  # (what was done long ago does not come in)
            i = "g" + hashlib.sha256(gid.encode()).hexdigest()[:16]
            new[i] = {**seen(t), "gid": gid, "parent": t.get("parent")}
            lines.append(f"new\t{i}\t{tsv(seen(t))}")

    if lines or not known:
        lines.append(f"sync\t{max(number, state.get('number', 0)) + 1}")
        state["waiting"] = {"number": max(number, state.get("number", 0)) + 1, "lines": lines, "base": new, "since": since}
        state["number"] = number
    else:
        state.update(base=new, since=since)
    state.pop("sending", None)
    save_state(state)
    return lines


# ---------------------------------------------------------------- calendars
def event_id(uid, n=0):
    """Made from the id in own.ics: sent twice, it is still one event."""
    return hashlib.sha256(f"{uid} {n}".encode()).hexdigest()[:32]


def push_events(token, state):
    """The events that were typed in the shell. They stay in own.ics too: calendar_sync.py leaves out the ones that are at Google."""
    path = f"{STATE}/calendar/own.ics"
    pushed = state.setdefault("pushed", [])
    for ev in cal.events(cal.read(path) or ""):
        uid = cal.field(ev, "UID")
        if not uid or uid in pushed or ev.keys() & {"RRULE", "RDATE", "RECURRENCE-ID"}:  # (the shell makes no repeats)
            continue
        try:
            first = cal.moment(ev["DTSTART"][0][1], ev["DTSTART"][0][0])
            whole = not isinstance(first, dt.datetime)
            last = cal.moment(ev["DTEND"][0][1], ev["DTEND"][0][0]) if "DTEND" in ev else first + (cal.DAY if whole else dt.timedelta(hours=1))  # (Google wants an end)
            body = {"summary": cal.plain(cal.field(ev, "SUMMARY")), "location": cal.plain(cal.field(ev, "LOCATION")), "description": cal.plain(cal.field(ev, "DESCRIPTION")),
                    **{k: {"date": at.isoformat()} if whole else {"dateTime": at.astimezone().isoformat()} for k, at in (("start", first), ("end", last))}}
        except cal.BROKEN:
            continue
        for n in range(20):
            event = event_id(uid, n)
            try:
                call("POST", f"{CALENDAR}/calendars/primary/events", token, {**body, "id": event})
            except Failed as e:
                if e.code != 409:
                    if e.code == 400:
                        break
                    raise
                if call("GET", f"{CALENDAR}/calendars/primary/events/{event}", token)[0].get("status") == "cancelled":  # (removed there once, and undone here)
                    continue
            now = cal.read(path)
            if now and f"UID:{uid}" not in now.splitlines():  # removed here in the meantime
                call("DELETE", f"{CALENDAR}/calendars/primary/events/{event}", token)
            else:
                pushed.append(uid)
                save_state(state)
            break


def ics(items, writable):
    """The events of Google, as calendar_sync.py reads them."""
    out = ["BEGIN:VCALENDAR"]
    for e in items:
        if e.get("status") == "cancelled" or e.get("eventType") == "workingLocation" or not e.get("start"):
            continue
        out += ["BEGIN:VEVENT", "UID:" + e["id"]]
        for name, at in (("DTSTART", e["start"]), ("DTEND", e.get("end") or {})):
            if "date" in at:
                out.append(f"{name};VALUE=DATE:{at['date'].replace('-', '')}")
            elif "dateTime" in at:
                out.append(f"{name}:{dt.datetime.fromisoformat(at['dateTime']).astimezone(dt.timezone.utc):%Y%m%dT%H%M%SZ}")
        video = next((p.get("uri", "") for p in e.get("conferenceData", {}).get("entryPoints", []) if p.get("entryPointType") == "video"), e.get("hangoutLink", ""))
        for name, text in (("SUMMARY", e.get("summary")), ("LOCATION", e.get("location")), ("DESCRIPTION", e.get("description"))):
            if text:
                out.append(f"{name}:" + re.sub(r"([\\;,])", r"\\\1", re.sub(r"[\x00-\x09\x0b-\x1f\x7f]+", " ", text)).replace("\n", "\\n"))
        if video:
            out.append("X-GOOGLE-CONFERENCE:" + one_line(video))
        # with guests, removing it is a message to other people: that is done in Google Calendar
        if writable and e.get("eventType", "default") == "default" and all(a.get("self") for a in e.get("attendees", [])):
            out.append("X-END4PC-REMOVE:1")
        out.append("END:VEVENT")
    return "\n".join([*out, "END:VCALENDAR", ""])


def fetch(token, sid, calendar, writable, etags):
    """The events of a calendar into its file; the file of the last time stays when anything goes wrong."""
    day = dt.datetime.now(dt.timezone.utc).replace(hour=0, minute=0, second=0, microsecond=0)
    window = {"timeMin": (day - cal.BACK * cal.DAY).isoformat(), "timeMax": (day + cal.AHEAD * cal.DAY).isoformat()}
    path, (when, etag) = f"{STATE}/calendar/{sid}.ics", etags.get(sid, ("", ""))
    items, etag_now = [], ""
    try:
        for answer, _ in pages(f"{CALENDAR}/calendars/{urllib.parse.quote(calendar, safe='')}/events", token, singleEvents="true", maxResults=2500, fields=FIELDS, **window,
                               headers={"If-None-Match": etag} if when == window["timeMin"] and os.path.exists(path) else None):
            items += answer.get("items", [])
            etag_now = etag_now or answer.get("etag", "")
    except Failed as e:
        if e.code == 304:  # as it was
            return
        raise
    try:
        cal.save(path, ics(items, writable))
    except (KeyError, TypeError, ValueError, AttributeError):
        raise Failed("Google said something odd") from None
    etags[sid] = (window["timeMin"], etag_now)


def sync_calendars(token, account, state, old):
    """The lines of google.txt for the ticked calendars of an account."""
    now, out = int(time.time()), []
    for c in [c for answer, _ in pages(f"{CALENDAR}/users/me/calendarList", token, maxResults=250) for c in answer.get("items", [])]:
        if not (c.get("selected") or c.get("primary")) or c.get("accessRole") == "freeBusyReader":
            continue
        sid = "g" + hashlib.sha256(f"{account} {c['id']}".encode()).hexdigest()[:10]
        tried, wrong = now, ""
        try:
            fetch(token, sid, c["id"], c.get("accessRole") in ("owner", "writer"), state.setdefault("etags", {}))
        except Failed as e:
            tried, wrong = old[sid][4] if sid in old else now, str(e)
        state.setdefault("calendars", {})[sid] = {"account": account, "id": c["id"], "primary": bool(c.get("primary"))}
        colour = c.get("backgroundColor", "")
        out.append([sid, colour if re.fullmatch("#[0-9a-fA-F]{6}", colour) else "#5b8def", one_line(c.get("summaryOverride") or c.get("summary") or "Google"), f"{STATE}/calendar/{sid}.ics", str(tried), wrong])
    return out


def sync(lines):
    """What to print for the shell."""
    folder = f"{STATE}/calendar"
    number, local, gone, out, wrongs = 0, {}, [], [], []
    for p in (line.split("\t", 4) for line in lines):
        if p[0] == "sync":
            number = int(p[1])
        elif p[0] == "task":
            local[p[1]] = {"done": p[2] == "d", "due": int(p[3]), "title": one_line(p[4]), "raw": p[4]}
        elif p[0] == "gone":
            gone.append(p[1:3])
    state = load_state()
    old = {p[0]: p for p in (line.split("\t") for line in (cal.read(f"{folder}/google.txt") or "").splitlines()) if len(p) == 6}
    listed, removed = [], []

    def tried(what, *args):
        try:
            return what(*args)
        except Failed as e:
            wrongs.append(str(e))

    for n, (account, _) in enumerate(accounts()):
        token = tried(access, account)
        if token and not n:
            out += tried(sync_tasks, token, state, number, local) or []
            tried(push_events, token, state)
        for sid, event in gone if token else []:
            c = state.get("calendars", {}).get(sid)
            if c and c["account"] == account:
                try:
                    call("DELETE", f"{CALENDAR}/calendars/{urllib.parse.quote(c['id'], safe='')}/events/{urllib.parse.quote(event, safe='')}", token)
                except Failed as e:
                    if e.code not in (400, 403, 404, 410):  # (gone already, or not allowed: then it shows again)
                        wrongs.append(str(e))
                        continue
                removed.append([sid, event])
        mine = tried(sync_calendars, token, account, state, old) if token else None
        if mine is None:
            mine = [[*p[:5], wrongs[-1]] for p in old.values() if state.get("calendars", {}).get(p[0], {}).get("account") == account]
        wrongs += [p[5] for p in mine if p[5]]
        listed += mine
    fine = {p[0] for p in listed if not p[5]}
    cal.save(f"{folder}/google.txt", "".join("\t".join(p) + "\n" for p in listed))
    for sid in fine:
        if state["calendars"][sid]["primary"] and state["calendars"][sid]["account"] == "main":  # its file has them now, also one whose answer got lost
            there = (cal.read(f"{folder}/{sid}.ics") or "").splitlines()
            typed = [cal.field(ev, "UID") for ev in cal.events(cal.read(f"{folder}/own.ics") or "")]
            cal.save(f"{folder}/google-pushed.txt", "\n".join({*state.get("pushed", []), *(uid for uid in typed if f"UID:{event_id(uid)}" in there)}))
    for name in os.listdir(folder):
        if re.fullmatch(r"g[0-9a-f]{10}\.ics", name) and name[:-4] not in {p[0] for p in listed}:
            os.remove(f"{folder}/{name}")
    save_state(state)
    return out + [f"gone\t{sid}\t{event}" for sid, event in removed if sid in fine or sid not in {p[0] for p in listed}] + [f"wrong\t{SIGN_IN if SIGN_IN in wrongs else wrongs[0] if wrongs else ''}"]


# ---------------------------------------------------------------- login
def ask(client, scopes, show):
    """The browser asks the user; Google sends the answer to an address on this computer. Gives the tokens."""
    verifier, mark, got = secrets.token_urlsafe(64), secrets.token_urlsafe(24), {}

    class Answer(http.server.BaseHTTPRequestHandler):
        timeout = 10

        def do_GET(self):
            q = dict(urllib.parse.parse_qsl(urllib.parse.urlsplit(self.path).query))
            good = secrets.compare_digest(q.get("state", "").encode(), mark.encode())
            if good:
                got.update(q)
            self.send_response(200 if good else 404)
            self.send_header("Content-Type", "text/plain; charset=utf-8")
            self.end_headers()
            self.wfile.write(b"Done. Close this page and go back to the terminal." if good else b"")

        def log_message(self, *_):
            pass

    with http.server.HTTPServer(("127.0.0.1", 0), Answer) as server:
        server.timeout, back = 5, f"http://127.0.0.1:{server.server_port}"
        show(AUTH + "?" + urllib.parse.urlencode({
            "client_id": client["client_id"], "redirect_uri": back, "response_type": "code", "scope": " ".join(scopes), "state": mark, "prompt": "select_account consent",
            "code_challenge": base64.urlsafe_b64encode(hashlib.sha256(verifier.encode()).digest()).rstrip(b"=").decode(), "code_challenge_method": "S256"}))
        until = time.monotonic() + 600
        while not got and time.monotonic() < until:
            server.handle_request()
    if "code" not in got:
        raise Failed("Google said no: " + got["error"] if "error" in got else "No answer from the browser")
    tokens = call("POST", TOKEN, form={**client, "code": got["code"], "code_verifier": verifier, "redirect_uri": back, "grant_type": "authorization_code"})[0]
    if "refresh_token" not in tokens or not set(scopes) <= set(tokens.get("scope", "").split()):
        raise Failed("Not everything was allowed. Run it again and tick every box")
    return tokens


def in_browser(url):
    print("Your browser asks for your permission now. If it does not open, open this address yourself:\n\n" + url + "\n")
    subprocess.Popen(["xdg-open", url], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def login(path, extra, show=in_browser):
    try:
        with open(os.path.expanduser(path), encoding="utf-8") as f:
            told = json.load(f)["installed"]
            client = {k: told[k] for k in ("client_id", "client_secret")}
    except (OSError, ValueError, KeyError, TypeError):
        raise Failed(f"{path} is not the JSON file of a \"Desktop app\" client") from None
    if extra and not accounts():
        raise Failed("Connect the main account first (without --calendars)")
    tokens = ask(client, SCOPES if extra else [*SCOPES, TASKS_SCOPE], show)
    address = call("GET", f"{CALENDAR}/users/me/calendarList/primary", tokens["access_token"])[0]["id"]
    if not extra:
        call("GET", TASKS, tokens["access_token"], maxResults=1)  # (is that API on?)
    known, ident = accounts(), "main"
    if extra:
        if known[0][1] == address:
            raise Failed("That is the main account, it is connected already")
        ident = "a" + hashlib.sha256(address.encode()).hexdigest()[:10]
    elif known and known[0][1] != address:
        raise Failed("Another account is the main one. Run logout first, or add this one with --calendars")
    held = lock()
    if not held:
        raise Failed("A sync is running, try again in a minute")
    if not extra and load_state().get("address", address) != address:
        os.remove(f"{STATE}/google/state.json")  # (what was in step with another account)
    if keyring("store", ident, json.dumps({**client, "refresh_token": tokens["refresh_token"]})).returncode:
        raise Failed("The keyring did not take the login")
    if not extra:
        save_state({**load_state(), "address": address})
    if [ident, address] not in known:
        cal.save(f"{STATE}/google/accounts.txt", "".join("\t".join(a) + "\n" for a in [*known, [ident, address]]))
    print("Connected. The shell starts to sync within a minute.")


def logout():
    held = lock()
    if not held:
        raise Failed("A sync is running, try again in a minute")
    for account, _ in accounts():
        try:
            call("POST", REVOKE, form={"token": json.loads(keyring("lookup", account).stdout)["refresh_token"]})
        except (Failed, ValueError, KeyError):
            pass  # (no connection, or it is over already: it is forgotten here all the same)
        keyring("clear", account)
    folder = f"{STATE}/calendar"
    for path in [f"{STATE}/google/accounts.txt", f"{folder}/google.txt", *(f"{folder}/{n}" for n in os.listdir(folder) if re.fullmatch(r"g[0-9a-f]{10}\.ics", n))]:
        if os.path.exists(path):
            os.remove(path)
    print("Forgotten. Your tasks and the events you typed are still in the shell.")


def main(args):
    os.umask(0o077)
    try:
        if args[:1] == ["login"] and len(args) in (2, 3) and args[2:] in ([], ["--calendars"]):
            login(args[1], len(args) == 3)
        elif args == ["logout"]:
            logout()
        elif args == ["sync"]:
            sys.stdin.reconfigure(encoding="utf-8", errors="replace")
            sys.stdout.reconfigure(encoding="utf-8", errors="replace")
            lines = [line for line in sys.stdin.read().split("\n") if line]
            held = lock()
            if held:
                print("\n".join(sync(lines)))
        else:
            sys.exit(__doc__)
    except Failed as e:
        sys.exit(f"error: {e}")


if __name__ == "__main__":
    main(sys.argv[1:])
