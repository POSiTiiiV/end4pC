"""scripts/calendar_sync.py with made-up calendars: folded lines, zones, repeats and their exceptions, links that fail. Run: python3 tests/test_calendar_sync.py"""
import datetime as dt
import importlib.util
import os
import tempfile
import time
import urllib.error
from pathlib import Path
from zoneinfo import ZoneInfo

os.environ["TZ"] = "Europe/Berlin"
time.tzset()
spec = importlib.util.spec_from_file_location("calendar_sync", Path(__file__).parent.parent / "scripts" / "calendar_sync.py")
cal = importlib.util.module_from_spec(spec)
spec.loader.exec_module(cal)
TODAY = dt.date(2026, 12, 26)


def rows(*lines):
    text = "\r\n".join(["BEGIN:VCALENDAR", "BEGIN:VEVENT", *lines, "END:VEVENT", "END:VCALENDAR", ""])
    return [r.split("\t") for r in cal.rows(text, "x", TODAY)]


def when(*lines, zone="Europe/Berlin"):
    return sorted(dt.datetime.fromtimestamp(int(r[1]), ZoneInfo(zone)).strftime("%m-%d %H:%M") if r[0] == "T" else r[3] for r in rows(*lines))


# one event: a folded line, escapes, a quoted parameter, an alarm inside, a length
r = rows("UID:a", "DTSTART;TZID=Europe/Berlin:20261227T150000", "DURATION:PT1H30M", 'SUMMARY;X="a:b;c":Den', " tist\\, floor 2\\n!", "LOCATION:Main st",
         "DESCRIPTION:join https://us02web.zoom.us/j/1?pwd=x now", "BEGIN:VALARM", "DESCRIPTION:no", "SUMMARY:no", "END:VALARM")
assert len(r) == 1 and r[0][10] == "Dentist, floor 2 !" and r[0][9] == "Main st" and r[0][7:9] == ["1", "https://us02web.zoom.us/j/1?pwd=x"], r
assert int(r[0][2]) - int(r[0][1]) == 5400
# zones: UTC, a named one, an Outlook name, no zone at all
assert when("DTSTART:20261227T140000Z") == ["12-27 15:00"]
assert when("DTSTART;TZID=America/New_York:20261227T090000") == ["12-27 15:00"]
assert when("DTSTART;TZID=Eastern Standard Time:20261227T090000") == ["12-27 15:00"]
assert when("DTSTART:20261227T150000") == ["12-27 15:00"]
# whole days: the end is not part of it
assert rows("DTSTART;VALUE=DATE:20261224", "DTEND;VALUE=DATE:20261227", "SUMMARY:x")[0][3:5] == ["20261224", "20261226"]
assert rows("DTSTART;VALUE=DATE:20261224")[0][3:5] == ["20261224", "20261224"]
assert rows("DTSTART:20261227T220000", "DTEND:20261228T000000")[0][3:5] == ["20261227", "20261227"]  # (midnight is not the next day yet)
assert rows("DTSTART:20261227T220000", "DTEND:20261228T010000")[0][3:5] == ["20261227", "20261228"]
# repeats
assert when("DTSTART:20261227T080000", "RRULE:FREQ=DAILY;INTERVAL=2;COUNT=3") == ["12-27 08:00", "12-29 08:00", "12-31 08:00"]
assert when("DTSTART:20261221T080000", "RRULE:FREQ=WEEKLY;BYDAY=MO,WE;UNTIL=20261230T070000Z") == ["12-21 08:00", "12-23 08:00", "12-28 08:00", "12-30 08:00"]
assert when("DTSTART:20261221T080000", "RRULE:FREQ=WEEKLY;INTERVAL=2;BYDAY=MO,SU;WKST=MO;COUNT=4") == ["01-04 08:00", "01-10 08:00", "12-21 08:00", "12-27 08:00"]
assert when("DTSTART;VALUE=DATE:20261224", "RRULE:FREQ=MONTHLY;BYDAY=-1TH;COUNT=3") == ["20261224", "20261231", "20270128"]
assert when("DTSTART;VALUE=DATE:20261031", "RRULE:FREQ=MONTHLY;COUNT=3") == ["20261031", "20261231", "20270131"]  # (no 31 November)
assert when("DTSTART;VALUE=DATE:20261026", "RRULE:FREQ=MONTHLY;BYDAY=MO,TU,WE,TH,FR;BYSETPOS=-1;COUNT=3") == ["20261026", "20261030", "20261130"]
assert when("DTSTART;VALUE=DATE:19900301", "RRULE:FREQ=YEARLY") == ["20260301", "20270301", "20280301", "20290301"]
assert when("DTSTART;VALUE=DATE:20251127", "RRULE:FREQ=YEARLY;BYMONTH=11;BYDAY=4TH") == ["20251127", "20261126", "20271125", "20281123"]
assert len(when("DTSTART:20100101T080000", "RRULE:FREQ=DAILY")) == cal.BACK + cal.AHEAD + 1
assert when("DTSTART;VALUE=DATE:20261230", "RRULE:FREQ=YEARLY;BYMONTH=2;BYMONTHDAY=30") == ["20261230"]  # (it never comes, and that is found out)
# the clock of the zone, across summer time (29 March 2026 in Berlin, 8 March in New York)
assert when("DTSTART;TZID=Europe/Berlin:20260328T090000", "RRULE:FREQ=DAILY;COUNT=2") == ["03-28 09:00", "03-29 09:00"]
assert when("DTSTART;TZID=America/New_York:20260307T090000", "RRULE:FREQ=DAILY;COUNT=2") == ["03-07 15:00", "03-08 14:00"]
# exceptions
assert when("DTSTART;TZID=Europe/Berlin:20261221T080000", "RRULE:FREQ=DAILY;COUNT=4", "EXDATE;TZID=Europe/Berlin:20261222T080000", "EXDATE:20261223T070000Z") == ["12-21 08:00", "12-24 08:00"]
assert when("DTSTART;VALUE=DATE:20261221", "RRULE:FREQ=DAILY;COUNT=3", "EXDATE;VALUE=DATE:20261222") == ["20261221", "20261223"]
weekly = ("UID:w", "SUMMARY:old", "DTSTART;TZID=Europe/Berlin:20261221T080000", "RRULE:FREQ=WEEKLY;COUNT=3", "END:VEVENT", "BEGIN:VEVENT")
r = {x[10]: x[1] for x in rows(*weekly, "UID:w", "SUMMARY:moved", "RECURRENCE-ID;TZID=Europe/Berlin:20261228T080000", "DTSTART;TZID=Europe/Berlin:20261229T100000")}
assert dt.datetime.fromtimestamp(int(r["moved"])).strftime("%d %H") == "29 10"
assert len(rows(*weekly, "UID:w", "SUMMARY:moved", "RECURRENCE-ID:20261228T070000Z", "DTSTART:20261229T100000")) == 3
assert when(*weekly, "UID:w", "STATUS:CANCELLED", "RECURRENCE-ID:20261228T070000Z", "DTSTART:20261228T080000") == ["01-04 08:00", "12-21 08:00"]
# rubbish does not take the rest along
assert when("DTSTART:yesterday", "END:VEVENT", "BEGIN:VEVENT", "DTSTART:20261227T080000", "RRULE:FREQ=WEEKLY;BYDAY=XX", "END:VEVENT", "BEGIN:VEVENT", "DTSTART:20261228T080000") == ["12-27 08:00", "12-28 08:00"]  # (a repeat it cannot read: the first time stays)
assert len(rows("DTSTART;VALUE=DATE:20261224", "DTEND:20261225T100000", "END:VEVENT", "BEGIN:VEVENT", "DTSTART:20261228T080000")) == 1  # (a day that ends at a time)
# made to hang or to fill the memory
began = time.monotonic()
assert rows("DTSTART;X=" + "," * 5000, "DTSTART:20261228T080000") and time.monotonic() - began < 2
assert len(cal.rows("BEGIN:VEVENT\nDTSTART:20200101T080000\nRRULE:FREQ=DAILY\nEND:VEVENT\n" * 300, "x", TODAY)) == cal.MAX_ROWS
real, cal.limit = cal.limit, lambda _: real(1)
assert cal.listed("BEGIN:VEVENT\nDTSTART;VALUE=DATE:00010101\nRRULE:FREQ=DAILY;BYMONTH=13;COUNT=9\nEND:VEVENT\n" * 3000, "x", TODAY) == ([], "Too big")
cal.limit = real

SECRET = "https://example.org/private-abc/basic.ics"
with tempfile.TemporaryDirectory() as folder:
    os.umask(0o077)
    here = Path(folder)
    day = dt.date.today().strftime("%Y%m%d")
    good = f"BEGIN:VCALENDAR\nBEGIN:VEVENT\nDTSTART;VALUE=DATE:{day}\nSUMMARY:party\nEND:VEVENT\nEND:VCALENDAR\n"
    (here / "own.ics").write_text(good.replace("party", "mine"))
    (here / "c17.ics").write_text(good)
    (here / "mine too.ics").write_text(good)
    (here / "file.txt").write_text(good.replace("party", "from a file"))
    (here / "sources.txt").write_text(f"a1\tprimary\tWork\t{SECRET}\nb2\ttertiary\tFile\t{here}/file.txt\nc3\tprimary\tPlain\thttp://example.org/x.ics\n")
    asked, answer = [], [good.encode()]

    class Reply:
        def __init__(self, req, timeout):
            asked.append(req.full_url)
            if isinstance(answer[0], Exception):
                raise answer[0]
            self.data = answer[0]
        def __enter__(self): return self
        def __exit__(self, *_): return False
        def read(self, n):
            part, self.data = self.data[:n], self.data[n:]
            return part
    cal.urllib.request.build_opener = lambda *_: type("O", (), {"open": staticmethod(Reply)})

    def titles(): return sorted(line.split("\t")[10] for line in (here / "events.tsv").read_text().splitlines())
    def wrong(): return [line.split("\t")[2] for line in (here / "status.txt").read_text().splitlines()]
    cal.sync(folder)
    assert titles() == ["from a file", "mine", "party"] and wrong() == ["", "", "Only https links"] and asked == [SECRET], (titles(), wrong(), asked)
    assert not (here / "c17.ics").exists() and (here / "mine too.ics").exists() and all(p.stat().st_mode & 0o77 == 0 for p in here.iterdir())  # (only the copy of a calendar that is gone)
    cal.sync(folder)
    assert len(asked) == 1  # fresh: not asked again
    for bad, text in ((urllib.error.URLError(SECRET), "No connection"), (urllib.error.HTTPError(SECRET, 404, "", {}, None), "Not found"), (b"<html>", "Not a calendar"), (b"x" * (cal.MAX_BYTES + 1), "Too big")):
        answer[0] = bad
        cal.sync(folder, True)
        assert titles() == ["from a file", "mine", "party"] and wrong()[0] == text, wrong()  # the last good copy stays
    (here / "status.txt").write_text("a1\tx\t\n")
    cal.sync(folder)  # (a broken status file: it is asked again)
    assert wrong()[0] == "Too big"
    os.mkfifo(here / "pipe")
    (here / "sources.txt").write_text(f"p1\tprimary\tPipe\t{here}/pipe\n")
    cal.sync(folder)
    assert wrong() == ["File not found"] and titles() == ["mine"]
    assert "example" not in (here / "status.txt").read_text() + (here / "events.tsv").read_text()
print("ok")
