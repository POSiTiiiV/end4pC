#!/usr/bin/env python3
"""The calendars of the dashboard: reads the .ics files and links and writes their events, repeats spelled out, for the shell to read.
usage: calendar_sync.py FOLDER [--force]      (FOLDER is <state>/calendar; --force: fetch the links even if they are fresh)
  sources.txt  id TAB colour TAB name TAB link or path   (written by the shell; a link is a secret: it is never printed, nor named in an error)
  own.ics      the events added in the shell
  ID.ics       the last good copy of a link
  google.txt   id TAB colour TAB name TAB file TAB when it was last fetched TAB what went wrong   (written by google_sync.py, with the files it names)
  google-pushed.txt, google-gone.txt   the events of own.ics that are in Google now; the ones that were removed in the shell and not yet there (id TAB uid)
  events.tsv   T|A TAB start TAB end TAB first day TAB last day TAB source TAB uid TAB join TAB link TAB place TAB title TAB removable
               (A: whole days; T: from start to end, epoch seconds; a day: yyyymmdd here, the last one included; removable: 1 for an event of Google that the shell may remove)
  status.txt   id TAB when it was last tried TAB what went wrong (empty: all is well)"""
import contextlib
import datetime as dt
import io
import os
import re
import resource
import signal
import sys
import time
import urllib.error
import urllib.request
from zoneinfo import ZoneInfo

MAX_BYTES = 10 << 20
FRESH = 30 * 60
BACK, AHEAD = 400, 800  # days around today that are spelled out
MAX_TIMES = 5000        # of one event
MAX_ROWS = 20000        # of one calendar
DAY = dt.timedelta(days=1)
WEEKDAYS = ["MO", "TU", "WE", "TH", "FR", "SA", "SU"]
# shortcut: only the common names of Outlook; another one counts as the local zone. Read VTIMEZONE if that is ever wrong for somebody.
WINDOWS_ZONES = {
    "W. Europe Standard Time": "Europe/Berlin", "Central Europe Standard Time": "Europe/Budapest", "Romance Standard Time": "Europe/Paris",
    "Central European Standard Time": "Europe/Warsaw", "GMT Standard Time": "Europe/London", "Greenwich Standard Time": "Atlantic/Reykjavik",
    "FLE Standard Time": "Europe/Kyiv", "GTB Standard Time": "Europe/Bucharest", "E. Europe Standard Time": "Europe/Chisinau", "Russian Standard Time": "Europe/Moscow",
    "Turkey Standard Time": "Europe/Istanbul", "Israel Standard Time": "Asia/Jerusalem", "Arabian Standard Time": "Asia/Dubai",
    "India Standard Time": "Asia/Kolkata", "Singapore Standard Time": "Asia/Singapore", "China Standard Time": "Asia/Shanghai", "Tokyo Standard Time": "Asia/Tokyo",
    "Korea Standard Time": "Asia/Seoul", "AUS Eastern Standard Time": "Australia/Sydney", "New Zealand Standard Time": "Pacific/Auckland",
    "Eastern Standard Time": "America/New_York", "Central Standard Time": "America/Chicago", "Mountain Standard Time": "America/Denver",
    "Pacific Standard Time": "America/Los_Angeles", "E. South America Standard Time": "America/Sao_Paulo", "UTC": "UTC"}
MEETING = re.compile(r"https://(?:[\w-]+\.)*(?:meet\.google\.com|zoom\.us|zoomgov\.com|teams\.microsoft\.com|teams\.live\.com|webex\.com|whereby\.com|meet\.jit\.si|gotomeeting\.com|bluejeans\.com|discord\.gg)/[^\s<>\"\\]+", re.I)
LINK = re.compile(r"https?://[^\s<>\"\\]+", re.I)
LINE = re.compile(r'([A-Za-z0-9-]+)((?:;[^=:;]+=(?:"[^"]*"|[^":;,]*)(?:,(?:"[^"]*"|[^":;,]*))*)*):(.*)', re.S)
KEEP = {"UID", "STATUS", "DTSTART", "DTEND", "DURATION", "RRULE", "RDATE", "EXDATE", "RECURRENCE-ID", "SUMMARY", "LOCATION", "DESCRIPTION", "URL", "X-GOOGLE-CONFERENCE", "X-END4PC-REMOVE"}
BROKEN = (ValueError, OverflowError, KeyError, IndexError, TypeError, OSError)  # what a made-up date or rule can raise


class TooLong(Exception):
    pass


@contextlib.contextmanager
def limit(seconds):
    """TooLong after that time, whatever it works on or waits for."""
    def stop(*_):
        raise TooLong
    signal.signal(signal.SIGALRM, stop)
    signal.alarm(seconds)
    try:
        yield
    finally:
        signal.alarm(0)


def zone(name):
    """The zone of a TZID; None (local time) when it is unknown."""
    name = name.strip('"')
    name = WINDOWS_ZONES.get(name, name)
    for key in (name, "/".join(name.split("/")[-2:])):  # (/citadel.org/20070227_1/Europe/Berlin)
        try:
            return ZoneInfo(key)
        except (KeyError, ValueError, OSError):
            pass
    return None


def moment(value, params):
    """A DATE as a date; a DATE-TIME as a datetime with its zone (without one: local time)."""
    value = value.strip()
    if params.get("VALUE") == "DATE" or "T" not in value:
        return dt.datetime.strptime(value[:8], "%Y%m%d").date()
    at = dt.datetime.strptime(value[:15], "%Y%m%dT%H%M%S")
    return at.replace(tzinfo=dt.timezone.utc if value.endswith("Z") else zone(params["TZID"]) if "TZID" in params else None)


def epoch(at):
    return int(at.timestamp()) if isinstance(at, dt.datetime) else int(dt.datetime(at.year, at.month, at.day).timestamp())


def duration(value):
    m = re.fullmatch(r"\+?P(?:(\d+)W)?(?:(\d+)D)?(?:T(?:(\d+)H)?(?:(\d+)M)?(?:(\d+)S)?)?", value.strip())
    if not m:
        return dt.timedelta(0)
    w, d, h, mi, s = (int(x or 0) for x in m.groups())
    return dt.timedelta(weeks=w, days=d, hours=h, minutes=mi, seconds=s)


def plain(value):
    return re.sub(r"\\(.)", lambda m: "\n" if m[1] in "nN" else m[1], value, flags=re.S)


def events(text):
    """The VEVENTs: a dict of name -> [(params, value)], what is nested in them (alarms) left out."""
    out, now, inner = [], None, 0
    for line in io.StringIO(re.sub(r"\r?\n[ \t]", "", text)):
        m = LINE.fullmatch(line.rstrip("\r\n"))
        if not m:
            continue
        name, params, value = m[1].upper(), m[2], m[3]
        if name == "BEGIN" and value.strip().upper() == "VEVENT":
            now, inner = {}, 0
        elif now is None:
            continue
        elif name == "BEGIN":
            inner += 1
        elif name == "END" and inner:
            inner -= 1
        elif name == "END":
            out.append(now)
            now = None
        elif not inner and name in KEEP:
            now.setdefault(name, []).append(({k.upper(): v for k, v in re.findall(r';([^=]+)=((?:"[^"]*"|[^";])*)', params)}, value))
    return out


def month_days(year, month, rule, first):
    """The days of a month a MONTHLY or YEARLY rule names."""
    length = ((dt.date(year + month // 12, month % 12 + 1, 1)) - dt.date(year, month, 1)).days
    days = None
    if "BYMONTHDAY" in rule:
        days = {d if d > 0 else length + 1 + d for d in map(int, rule["BYMONTHDAY"].split(","))}
    if "BYDAY" in rule:
        named = set()
        for item in rule["BYDAY"].split(","):
            nth, wd = int(item[:-2] or 0), WEEKDAYS.index(item[-2:])
            hits = [d for d in range(1, length + 1) if dt.date(year, month, d).weekday() == wd]
            named.update(hits if not nth else hits[nth - 1:nth] if nth > 0 else hits[nth:len(hits) + nth + 1])
        days = named if days is None else days & named
    if days is None:
        days = {first.day}
    return [dt.date(year, month, d) for d in sorted(days) if 1 <= d <= length]


def periods(first, rule, since, until):
    """The days of a rule, one list for each day, week, month or year up to `until`; it may start later than `first` (never when they are counted)."""
    freq, step = rule["FREQ"], max(1, int(rule.get("INTERVAL", 1)))
    skip = "COUNT" not in rule and since > first
    months = [int(m) for m in rule["BYMONTH"].split(",")] if "BYMONTH" in rule else None
    wds = {WEEKDAYS.index(d[-2:]) for d in rule["BYDAY"].split(",")} if "BYDAY" in rule else None
    if freq == "DAILY":
        at = first + ((since - first).days // step * step if skip else 0) * DAY
        while at <= until:
            yield [at] if (not months or at.month in months) and (not wds or at.weekday() in wds) else []
            at += step * DAY
    elif freq == "WEEKLY":
        week = first - ((first.weekday() - WEEKDAYS.index(rule.get("WKST", "MO"))) % 7) * DAY
        week += ((since - week).days // (7 * step) * 7 * step if skip else 0) * DAY
        while week <= until:
            days = [week + i * DAY for i in range(7)]
            yield [d for d in days if d.weekday() in (wds or {first.weekday()}) and (not months or d.month in months)]
            week += 7 * step * DAY
    elif freq == "MONTHLY":
        n = first.year * 12 + first.month - 1
        n += (since.year * 12 + since.month - 1 - n) // step * step if skip else 0
        while n < until.year * 12 + until.month:
            yield month_days(n // 12, n % 12 + 1, rule, first) if not months or n % 12 + 1 in months else []
            n += step
    elif freq == "YEARLY":
        year = first.year + ((since.year - first.year) // step * step if skip else 0)
        if not months:  # (a day of the month or the week alone goes through the whole year)
            months = range(1, 13) if "BYDAY" in rule or "BYMONTHDAY" in rule else [first.month]
        while year <= until.year:
            if "BYDAY" in rule and "BYMONTH" not in rule and re.search(r"\d", rule["BYDAY"]):  # (20MO: the 20th Monday of the year)
                days = []
                for item in rule["BYDAY"].split(","):
                    nth, wd = int(item[:-2] or 0), WEEKDAYS.index(item[-2:])
                    hits = [d for d in (dt.date(year, 1, 1) + i * DAY for i in range(366)) if d.year == year and d.weekday() == wd]
                    days += hits if not nth else hits[nth - 1:nth] if nth > 0 else hits[nth:len(hits) + nth + 1]
                yield sorted(days)
            else:
                yield [d for m in sorted(months) for d in month_days(year, m, rule, first)]
            year += step


def starts(first, rule_text, since, until):
    """When a repeating event starts, from `since` to `until` (days), its first time included."""
    day = first.date() if isinstance(first, dt.datetime) else first
    rule = dict(part.split("=", 1) for part in rule_text.strip().upper().split(";") if "=" in part)
    if rule.get("FREQ") not in ("DAILY", "WEEKLY", "MONTHLY", "YEARLY"):
        return [first]
    count, last = int(rule.get("COUNT", 0)), rule.get("UNTIL")
    last = moment(last, {}) if last else None
    out, seen = [first], 1  # (the first time counts, whether the rule names it or not)
    turns = periods(day, rule, since, until)
    while True:
        try:
            days = next(turns, None)
        except (ValueError, OverflowError):  # (a rule it cannot read, or past the year 9999)
            return out
        if days is None:
            return out
        if "BYSETPOS" in rule and days:
            picks = {int(p) for p in rule["BYSETPOS"].split(",")}
            days = [d for i, d in enumerate(days) if i + 1 in picks or i - len(days) in picks]
        for d in days:
            if d <= day:
                continue
            at = first.replace(year=d.year, month=d.month, day=d.day) if isinstance(first, dt.datetime) else d
            if last is not None and (epoch(at) > epoch(last) if isinstance(last, dt.datetime) else d > last):
                return out
            seen += 1
            if (count and seen > count) or d > until or len(out) >= MAX_TIMES:
                return out
            if d >= since:
                out.append(at)


def field(ev, name):
    return ev[name][0][1] if name in ev else ""


def rows(text, source, today):
    """The lines of events.tsv for one calendar."""
    since, until = today - BACK * DAY, today + AHEAD * DAY
    out, changed, masters = [], {}, []
    for ev in events(text):
        if "DTSTART" not in ev:
            continue
        if "RECURRENCE-ID" in ev:
            try:
                changed.setdefault(field(ev, "UID"), {})[epoch(moment(ev["RECURRENCE-ID"][0][1], ev["RECURRENCE-ID"][0][0]))] = ev
            except BROKEN:
                continue
        masters.append(ev)
    for ev in masters:
        try:
            if field(ev, "STATUS").strip().upper() == "CANCELLED":
                continue
            uid = field(ev, "UID")
            first = moment(ev["DTSTART"][0][1], ev["DTSTART"][0][0])
            whole = not isinstance(first, dt.datetime)
            if "DTEND" in ev:
                end = moment(ev["DTEND"][0][1], ev["DTEND"][0][0])
                length = end - first if whole or (end.tzinfo is None) == (first.tzinfo is None) and end.tzinfo == first.tzinfo else dt.timedelta(seconds=epoch(end) - epoch(first))
            else:
                length = duration(field(ev, "DURATION"))
            length = max(length, DAY if whole else dt.timedelta(0))
            once = "RECURRENCE-ID" in ev
            times = [first] if once or "RRULE" not in ev else starts(first, ev["RRULE"][0][1], since - length, until)
            if not once:
                for params, value in ev.get("RDATE", []):
                    times += [moment(v.split("/")[0], params) for v in value.split(",")]
            gone, gone_days = set(), set()
            for params, value in [] if once else ev.get("EXDATE", []):
                for v in value.split(","):
                    at = moment(v, params)
                    (gone if isinstance(at, dt.datetime) or whole else gone_days).add(epoch(at) if isinstance(at, dt.datetime) or whole else at)
            if not once:
                gone |= changed.get(uid, {}).keys()
            title = plain(field(ev, "SUMMARY"))
            place, notes = plain(field(ev, "LOCATION")), plain(field(ev, "DESCRIPTION"))
            conference = field(ev, "X-GOOGLE-CONFERENCE")
            meeting = LINK.match(conference) or MEETING.search(place) or MEETING.search(notes) or MEETING.search(field(ev, "URL"))
            link = meeting or LINK.search(place) or LINK.match(field(ev, "URL"))
            tail = [re.sub(r"[\x00-\x1f\x7f]+", " ", s).strip()[:n] for s, n in ((uid, 300), ("1" if meeting else "", 1), (link[0] if link else "", 2000), (place, 200), (title, 300), (field(ev, "X-END4PC-REMOVE"), 1))]
            if len(out) >= MAX_ROWS:
                break
            for at in {epoch(t): t for t in times if (isinstance(t, dt.datetime)) != whole}.values():
                day = at if whole else at.date()
                if epoch(at) in gone or day in gone_days or day + length < since or day > until:
                    continue
                begin = epoch(at)
                end = epoch(at + length) if whole or length >= DAY else begin + int(length.total_seconds())  # (whole days by the clock of its zone, as calendars do)
                span = [str(begin), str(end), *(dt.datetime.fromtimestamp(t).strftime("%Y%m%d") for t in (begin, max(begin, end - 1)))]
                out.append("\t".join(["A" if whole else "T", *span, source, *tail]))
        except BROKEN:  # one broken event does not take the others along
            continue
    return out[:MAX_ROWS]


def listed(text, source, today):
    """(its lines, "") or (none, what went wrong)."""
    try:
        with limit(10):
            return rows(text, source, today), ""
    except (TooLong, MemoryError):
        return [], "Too big"


class HttpsOnly(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, req, fp, code, msg, headers, newurl):
        if not newurl.lower().startswith("https://"):
            raise urllib.error.URLError("not https")
        return super().redirect_request(req, fp, code, msg, headers, newurl)


def fetch(link):
    """(text, "") or (None, what went wrong). The link itself is never part of the answer."""
    link = re.sub(r"^webcals?://", "https://", link, flags=re.I)
    if not link.lower().startswith("https://"):
        return None, "Only https links"
    try:
        with limit(20), urllib.request.build_opener(HttpsOnly).open(urllib.request.Request(link, headers={"User-Agent": "end4pC"}), timeout=15) as r:
            data = b""
            while part := r.read(65536):
                data += part
                if len(data) > MAX_BYTES:
                    return None, "Too big"
    except urllib.error.HTTPError as e:
        return None, "Not found" if e.code in (404, 410) else "No access" if e.code in (401, 403) else f"Error {e.code}"
    except Exception:  # (whatever it says may name the link)
        return None, "No connection"
    text = data.decode("utf-8", "replace")
    return (text, "") if "BEGIN:VCALENDAR" in text[:4096] else (None, "Not a calendar")


def save(path, text):
    with open(path + ".tmp", "w", encoding="utf-8") as f:
        f.write(text)
    os.replace(path + ".tmp", path)


def read(path):
    try:
        with open(path, encoding="utf-8", errors="replace") as f:
            return f.read(MAX_BYTES)
    except OSError:
        return None


def sync(folder, force=False):
    now = int(time.time())
    status = {p[0]: p for p in (line.split("\t") for line in (read(f"{folder}/status.txt") or "").split("\n")) if len(p) == 3 and p[1].isdecimal()}
    sources = [p for p in (line.split("\t") for line in (read(f"{folder}/sources.txt") or "").split("\n")) if len(p) == 4 and re.fullmatch(r"\w+", p[0])]
    today, states = dt.date.today(), []
    google = [p for p in (line.split("\t") for line in (read(f"{folder}/google.txt") or "").split("\n")) if len(p) == 6]
    pushed = (read(f"{folder}/google-pushed.txt") or "").split("\n") if google else []
    gone = (read(f"{folder}/google-gone.txt") or "").split("\n")
    out = [line for line in listed(read(f"{folder}/own.ics") or "", "own", today)[0] if line.split("\t")[6] not in pushed]
    for ident, _, _, where, tried, wrong in google:
        lines, bad = listed(read(where) or "", ident, today)
        out += [line for line in lines if "\t".join(line.split("\t")[5:7]) not in gone]
        states.append(f"{ident}\t{tried}\t{wrong or bad}")
    for ident, _, _, where in sources:
        copy, tried, wrong = f"{folder}/{ident}.ics", now, ""
        if re.match(r"\w+://", where):
            old = status.get(ident)
            if old and not force and 0 <= now - int(old[1]) < FRESH:
                tried, wrong = int(old[1]), old[2]
            else:
                text, wrong = fetch(where)
                if text is not None:
                    save(copy, text)
            text = read(copy)
        else:
            with contextlib.suppress(TooLong), limit(5):  # (a pipe, a dead network folder)
                text = None
                text = read(os.path.expanduser(where))
            wrong = "File not found" if text is None else "" if "BEGIN:VCALENDAR" in text[:4096] else "Not a calendar"
        lines, bad = listed(text or "", ident, today)
        out += lines
        wrong = wrong or bad
        states.append(f"{ident}\t{tried}\t{wrong}")
    save(f"{folder}/events.tsv", "".join(line + "\n" for line in out))
    save(f"{folder}/status.txt", "".join(line + "\n" for line in states))
    known = {f"{p[0]}.ics" for p in sources}
    for name in os.listdir(folder):  # the copy of a calendar that was removed (c + digits: named by the shell)
        if re.fullmatch(r"c\d+\.ics", name) and name not in known:
            os.remove(f"{folder}/{name}")


if __name__ == "__main__":
    os.umask(0o077)
    resource.setrlimit(resource.RLIMIT_AS, (768 << 20, 768 << 20))  # (a calendar made to fill the memory)
    sync(sys.argv[1], "--force" in sys.argv[2:])
