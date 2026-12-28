// Dashboard > Calendar: the month, and the agenda of the day that is picked. The events come from .ics files and links: scripts/calendar_sync.py
// fetches and reads them (see there for the files in <state>/calendar; the ones of Google come from scripts/google_sync.py, see 14rf_google.inc) and spells the repeats out in events.tsv; the shell reads that in a thread.

void dashSelect(App& app, const std::string& id, int dir);
double dashBodyX(const App& app);
double dashBodyY(const App& app);
void focusView(App& app, int view);
void focusStart(App& app, const std::string& name);
bool dashOpen(App& app, const std::string& tab, Bar* bar);
void googleNow();

// ---- what the Calendar, Tasks and Focus tabs draw with
// A text that ends in "…" where it does not fit (`lines`: it wraps first).
int planFit(const DashCtx& X, const std::string& s, double px, bool bold, double x, double cy, double w, const char* role, double alpha = 1, int align = 0, int lines = 1) {
    pango_layout_set_width(X.L, static_cast<int>(std::max(1.0, w) * PANGO_SCALE));
    pango_layout_set_wrap(X.L, PANGO_WRAP_WORD_CHAR);
    pango_layout_set_height(X.L, -lines);
    pango_layout_set_ellipsize(X.L, PANGO_ELLIPSIZE_END);
    const int tw = X.text(s, px, bold, x, cy, role, alpha, w, align);
    pango_layout_set_width(X.L, -1);
    pango_layout_set_height(X.L, -1);
    pango_layout_set_ellipsize(X.L, PANGO_ELLIPSIZE_NONE);
    return tw;
}
// A pill with an icon, a text or both; it gets squarer while it is pressed.
void planButton(const DashCtx& X, int id, double x, double y, double w, double h, const char* icon, const std::string& label, const char* bg, const char* ink, double alpha = 1) {
    X.hit(id, x, y, w, h);
    roundedRect(X.cr, x, y, w, h, X.down(id) ? h * 0.3 : h / 2);
    setSource(X.cr, X.app.color(bg), alpha);
    cairo_fill_preserve(X.cr);
    setSource(X.cr, X.app.color(ink), X.down(id) ? 0.14 : X.hot(id) ? 0.08 : 0);
    cairo_fill(X.cr);
    const double px = h >= 48 ? 15 : 13;
    const int is = !icon ? 0 : h >= 56 ? 26 : h >= 40 ? 20 : 17;
    const double tw = label.empty() ? 0 : clkTextWidth(X.L, label, px, true), gap = icon && !label.empty() ? 7 : 0;
    const double at = x + (w - is - gap - tw) / 2;
    if (icon) drawIcon(X.cr, icon, at, y + (h - is) / 2, is, X.app.color(ink), true);
    if (!label.empty()) X.text(label, px, true, at + is + gap, y + h / 2, ink);
}
// Views to choose from, as connected buttons: the chosen one is a filled pill.
void planChoice(const DashCtx& X, int id, const std::vector<std::pair<const char*, const char*>>& items, int on, double x, double y, double w, double h = 40) {
    const double seg = (w - 4 * (items.size() - 1.0)) / items.size();
    for (size_t i = 0; i < items.size(); i++) {
        const int me = id + static_cast<int>(i);
        const double sx = x + i * (seg + 4), r = static_cast<int>(i) == on ? h / 2 : 10;
        X.hit(me, sx, y, seg, h);
        X.card(sx, y, seg, h, static_cast<int>(i) == on ? "primary" : "surface_container_high", r);
        roundedRect(X.cr, sx, y, seg, h, r);
        const char* ink = static_cast<int>(i) == on ? "on_primary" : "on_surface_variant";
        setSource(X.cr, X.app.color(ink), X.down(me) ? 0.16 : X.hot(me) ? 0.08 : 0);
        cairo_fill(X.cr);
        const std::string name = i18n::tr(items[i].second);
        const double tw = std::min<double>(clkTextWidth(X.L, name, 13, true), seg - 45), at = sx + (seg - tw - 25) / 2;
        drawIcon(X.cr, items[i].first, at, y + (h - 18) / 2, 18, X.app.color(ink), static_cast<int>(i) == on);
        planFit(X, name, 13, true, at + 25, y + h / 2, tw + 2, ink);
    }
}
// A time whose digits are all as wide as the widest, so that it does not wobble.
double planTime(const DashCtx& X, const std::string& s, double px, double x, double cy, double w, const char* role, int align = 1, double alpha = 1) {
    double digit = 0, total = 0;
    for (char c = '0'; c <= '9'; c++) digit = std::max<double>(digit, clkTextWidth(X.L, std::string(1, c), px, true));
    const auto wide = [&](char c) { return c >= '0' && c <= '9' ? digit : clkTextWidth(X.L, std::string(1, c), px, true); };
    for (const char c : s) total += wide(c);
    double at = align == 1 ? x + (w - total) / 2 : align == 2 ? x + w - total : x;
    for (const char c : s) { X.text(std::string(1, c), px, true, at, cy, role, alpha, wide(c), 1); at += wide(c); }
    return total;
}

// ---- the events
struct CalEvent { bool whole = false, join = false, removable = false; long long start = 0, end = 0; int day = 0, last = 0; std::string source, uid, title, place, link; };
struct CalData {
    std::vector<CalEvent> events;            // whole days first, then by time
    std::map<int, std::vector<size_t>> days;
    std::map<std::string, std::pair<long long, std::string>> status;  // of a source: when it was tried, what went wrong
};
struct CalSource { std::string id, color, name, where; };
std::mutex& g_calMx = *new std::mutex;
std::shared_ptr<const CalData>& g_calData = *new std::shared_ptr<const CalData>(std::make_shared<CalData>());
std::atomic<int> g_calVersion{0}, g_calWanted{0};  // wanted: 1 read what there is, 2 bring it up to date, 3 fetch the links again
std::atomic<bool> g_calBusy{false};

std::string calDir() { return stateDir() + "/calendar"; }
std::shared_ptr<const CalData> calData() { std::lock_guard<std::mutex> lk(g_calMx); return g_calData; }

void calRead() {
    auto D = std::make_shared<CalData>();
    std::ifstream in(calDir() + "/events.tsv");
    for (std::string line; std::getline(in, line);) {
        std::vector<std::string> f;
        std::stringstream ss(line);
        for (std::string part; std::getline(ss, part, '\t');) f.push_back(part);
        if (f.size() < 7) continue;
        f.resize(12);
        CalEvent e;
        e.whole = f[0] == "A"; e.start = std::atoll(f[1].c_str()); e.end = std::atoll(f[2].c_str());
        e.day = std::atoi(f[3].c_str()); e.last = std::atoi(f[4].c_str());  // (this runs in a thread, where the local zone cannot be asked: the world clock changes it for a moment)
        e.source = f[5]; e.uid = f[6]; e.join = f[7] == "1"; e.link = f[8]; e.place = f[9]; e.title = f[10]; e.removable = f[11] == "1";
        D->events.push_back(std::move(e));
    }
    std::sort(D->events.begin(), D->events.end(), [](const CalEvent& a, const CalEvent& b) { return std::tie(b.whole, a.start, a.title) < std::tie(a.whole, b.start, b.title); });
    for (size_t i = 0; i < D->events.size(); i++) {
        int day = D->events[i].day;
        for (int n = 0; n < 400 && day <= D->events[i].last && day > 19000000; n++, day = whentext::addDays(day, 1))
            if (std::vector<size_t>& on = D->days[day]; on.size() < 200) on.push_back(i);  // (a calendar full of rubbish must not make the drawing slow)
    }
    std::ifstream st(calDir() + "/status.txt");
    for (std::string line; std::getline(st, line);) {
        std::stringstream ss(line);
        std::string id, at, wrong;
        std::getline(ss, id, '\t'); std::getline(ss, at, '\t'); std::getline(ss, wrong, '\t');
        D->status[id] = {std::atoll(at.c_str()), wrong};
    }
    { std::lock_guard<std::mutex> lk(g_calMx); g_calData = D; }
    g_calVersion++;
}
void calSync(int want) {
    if (want > g_calWanted) g_calWanted = want;
    if (g_calBusy.exchange(true)) return;
    std::thread([dir = calDir(), script = assetsDir() + "/../scripts/calendar_sync.py"] {
        do {
            while (const int now = g_calWanted.exchange(0)) {
                if (now == 1 || !g_calVersion) calRead();  // (what is there shows at once)
                if (now > 1) {
                    captureArgv({"timeout", "1500", "python3", "-I", script, dir, now == 3 ? "--force" : "--"});
                    calRead();
                }
            }
            g_calBusy = false;
        } while (g_calWanted && !g_calBusy.exchange(true));
        g_calVersion++;
    }).detach();
}

// A file that only the user can read, replaced in one go.
bool calWrite(const std::string& name, const std::string& text) {
    std::error_code ec;
    std::filesystem::create_directories(calDir(), ec);
    std::filesystem::permissions(calDir(), std::filesystem::perms::owner_all, ec);
    const std::string path = calDir() + "/" + name, tmp = path + ".new";
    if (access(path.c_str(), F_OK) == 0 && access(path.c_str(), R_OK) != 0) return false;  // (what is in it was not read: it would be lost)
    const int fd = open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd < 0) return false;
    bool ok = fchmod(fd, 0600) == 0;
    for (size_t at = 0; ok && at < text.size();) {
        const ssize_t n = write(fd, text.data() + at, text.size() - at);
        if (n <= 0) ok = false; else at += static_cast<size_t>(n);
    }
    ok = close(fd) == 0 && ok;
    return ok && rename(tmp.c_str(), path.c_str()) == 0;
}
std::string calSlurp(const std::string& name) {
    std::ifstream in(calDir() + "/" + name, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

struct CalTab {
    ClockPanel month;
    std::vector<CalSource> sources;
    bool setup = false;  // setup: the list of calendars instead of the agenda
    DashField add, where, name;
    std::string note;                  // what is wrong with the link that is typed
    std::string undo, undoFile;        // own.ics or google-gone.txt as it was before the last removal
    std::chrono::steady_clock::time_point undoUntil{};
    int scroll = 0, rows = 0, fits = 1, version = -1;
    std::vector<std::string> links;    // of the rows that show, for their buttons
    std::vector<std::string> uids;
    std::vector<char> kinds;
};
CalTab g_cal;
constexpr const char* kCalColors[8] = {"#5b8def", "#3fa96b", "#d99a2b", "#e0655c", "#a27be0", "#2ba3b3", "#dd6ba4", "#8a8f98"};

bool calIsGoogle(const CalSource& s) { return s.id[0] == 'g'; }  // (the ones that are typed here start with a c)
void calReadSources() {
    g_cal.sources.clear();
    std::istringstream in(calSlurp("sources.txt") + calSlurp("google.txt"));
    for (std::string line; std::getline(in, line);) {
        CalSource s;
        std::stringstream ss(line);
        std::getline(ss, s.id, '\t'); std::getline(ss, s.color, '\t'); std::getline(ss, s.name, '\t'); std::getline(ss, s.where, '\t');
        if (!s.id.empty() && !s.where.empty()) g_cal.sources.push_back(std::move(s));
    }
}
bool calWriteSources() {
    std::string out;
    for (const CalSource& s : g_cal.sources) if (!calIsGoogle(s)) out += s.id + "\t" + s.color + "\t" + s.name + "\t" + s.where + "\n";
    return calWrite("sources.txt", out);
}
bool calIsLink(const std::string& where) { return where.find("://") != std::string::npos; }
std::string calPath(const std::string& where) { return where.rfind("~/", 0) == 0 ? homeDir() + where.substr(1) : where; }
// Half an hour old, or one of its files has changed since.
bool calStale() {
    const auto changed = [](const std::string& p) { struct stat st{}; return stat(p.c_str(), &st) == 0 ? static_cast<long long>(st.st_mtime) : 0; };
    const long long at = changed(calDir() + "/events.tsv");
    if (g_cal.sources.empty()) return changed(calDir() + "/own.ics") > at;
    if (std::time(nullptr) - at > 1800 || changed(calDir() + "/own.ics") > at || changed(calDir() + "/sources.txt") > at) return true;
    for (const CalSource& s : g_cal.sources) if (!calIsLink(s.where) && changed(calPath(s.where)) > at) return true;
    return false;
}

std::string calEscape(const std::string& s) {
    std::string out;
    for (const char c : s) { if (c == '\\' || c == ',' || c == ';') out += '\\'; out += c; }
    return out;
}
bool calAddOwn(const whentext::When& W) {
    std::string text = calSlurp("own.ics");
    const size_t end = text.rfind("END:VCALENDAR");
    if (end == std::string::npos) {
        if (!text.empty()) return false;  // (not ours to write over)
        text = "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:-//end4pC//Calendar//EN\r\n";
    } else text.erase(end);
    const std::time_t now = std::time(nullptr);
    std::tm utc{};
    gmtime_r(&now, &utc);
    char stamp[32], b[64];
    std::strftime(stamp, sizeof stamp, "%Y%m%dT%H%M%SZ", &utc);
    text += "BEGIN:VEVENT\r\nUID:" + std::to_string(epochMs()) + "@end4pC\r\nDTSTAMP:" + stamp + "\r\n";
    const auto line = [&](const char* name, int minutes) { std::snprintf(b, sizeof b, "%s:%08dT%02d%02d00\r\n", name, W.day, minutes / 60, minutes % 60); text += b; };
    if (W.from < 0) { std::snprintf(b, sizeof b, "DTSTART;VALUE=DATE:%08d\r\n", W.day); text += b; }
    else { line("DTSTART", W.from); if (W.to > 0) line("DTEND", W.to); }
    text += "SUMMARY:" + calEscape(W.title) + "\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n";
    if (!calWrite("own.ics", text)) return false;
    g_cal.undo.clear();  // (that would take the new one away again)
    googleSoon();
    return true;
}
void calUndoable(const char* file, const std::string& before) {
    g_cal.undo = before;
    g_cal.undoFile = file;
    g_cal.undoUntil = std::chrono::steady_clock::now() + std::chrono::seconds(8);
    googleSoon();
}
bool calRemoveOwn(const std::string& uid) {
    const std::string text = calSlurp("own.ics");
    const std::string line = "\nUID:" + uid;
    size_t at = uid.empty() ? std::string::npos : text.find(line);
    while (at != std::string::npos && at + line.size() < text.size() && text[at + line.size()] != '\r' && text[at + line.size()] != '\n') at = text.find(line, at + 1);
    const size_t from = at == std::string::npos ? at : text.rfind("BEGIN:VEVENT", at), to = at == std::string::npos ? at : text.find("END:VEVENT", at);
    if (from == std::string::npos || to == std::string::npos) return false;
    size_t next = text.find('\n', to);
    next = next == std::string::npos ? text.size() : next + 1;
    if (!calWrite("own.ics", text.substr(0, from) + text.substr(next))) return false;
    calUndoable("own.ics", text);
    return true;
}
// An event of Google ("calendar<TAB>event"): it is hidden from now on, and removed there with the next sync.
bool calRemoveGoogle(const std::string& what) {
    const std::string text = calSlurp("google-gone.txt");
    if (!calWrite("google-gone.txt", text + what + "\n")) return false;
    calUndoable("google-gone.txt", text.empty() ? "\n" : text);
    return true;
}

// ---- a day: the whole-day things, then by time. Events, the reminders of the shell and the tasks that are due.
struct CalRow { char kind = 'e'; int day = 0, at = -1, until = -1; std::string time, title, place, link, uid; bool join = false, over = false; Color color; };  // kind: event, own, google (it can be removed), reminder, task
std::vector<CalRow> calDay(const App& app, const CalData& D, int day) {
    std::vector<CalRow> out;
    const std::time_t now = std::time(nullptr);
    const std::tm nowTm = clkLocalTm(now);
    const int today = clkDayKey(nowTm);
    const auto stamp = [&](long long t) { const std::tm tm = clkLocalTm(static_cast<time_t>(t)); return clockTimeString(app, tm) + (app.cfg.clock24 ? "" : tm.tm_hour < 12 ? " am" : " pm"); };
    if (const auto it = D.days.find(day); it != D.days.end())
        for (const size_t i : it->second) {
            const CalEvent& e = D.events[i];
            CalRow r;
            r.kind = e.source == "own" ? 'o' : e.removable ? 'g' : 'e';
            r.day = day; r.title = e.title.empty() ? i18n::tr("(no title)") : e.title; r.place = e.place.rfind("http", 0) == 0 ? "" : e.place; r.link = e.link; r.join = e.join; r.uid = e.removable ? e.source + "\t" + e.uid : e.uid;
            r.color = app.color("primary");
            for (const CalSource& s : g_cal.sources) if (s.id == e.source && hexColorText(s.color)) { unsigned rgb = 0; std::sscanf(s.color.c_str(), "#%x", &rgb); r.color = {(rgb >> 16 & 255) / 255.0, (rgb >> 8 & 255) / 255.0, (rgb & 255) / 255.0}; }
            const std::tm from = clkLocalTm(static_cast<time_t>(e.start)), to = clkLocalTm(static_cast<time_t>(e.end));
            if (e.whole || (day > e.day && day < e.last)) r.time = i18n::tr("All day");
            else if (day == e.day) { r.at = from.tm_hour * 60 + from.tm_min; r.time = stamp(e.start) + (e.end <= e.start ? "" : e.last > day ? " →" : " – " + stamp(e.end)); }
            else { r.at = 0; r.time = "→ " + stamp(e.end); }
            if (!e.whole && e.last == day) r.until = e.end > e.start ? (to.tm_hour * 60 + to.tm_min + 1439) % 1440 + 1 : r.at;
            r.over = e.whole ? e.last < today : std::max(e.end, e.start + 60) <= now;
            out.push_back(std::move(r));
        }
    if (day >= today) {
        const std::tm d = whentext::noon(day);
        for (const ReminderItem& m : g_timers.reminders) {
            const int at = m.hour * 60 + m.minute, clock = nowTm.tm_hour * 60 + nowTm.tm_min;
            if (!m.enabled || !reminderOn(m, d.tm_wday) || (day == today && at <= clock)) continue;
            if (m.date ? m.date != day : m.repeat == 0 && day != (at > clock ? today : whentext::addDays(today, 1))) continue;
            CalRow r;
            r.kind = 'r'; r.day = day; r.at = r.until = at; r.title = m.label.empty() ? i18n::tr("Reminder") : m.label; r.place = i18n::tr("Reminder"); r.color = app.color("tertiary");
            std::tm t = d;
            t.tm_hour = m.hour; t.tm_min = m.minute;
            r.time = stamp(std::mktime(&t));
            out.push_back(std::move(r));
        }
    }
    for (const TodoItem& t : app.todo.items) {
        if (t.due != day) continue;
        CalRow r;
        r.kind = 't'; r.day = day; r.title = t.text; r.time = i18n::tr("Task"); r.over = t.done; r.color = app.color("secondary");
        out.push_back(std::move(r));
    }
    std::stable_sort(out.begin(), out.end(), [](const CalRow& a, const CalRow& b) { return a.at < b.at; });
    return out;
}
// The colours of what a day has, three at most (here and on the desktop widget).
std::vector<Color> calDots(const App& app, int day) {
    std::vector<Color> dots;
    for (const CalRow& r : calDay(app, *calData(), day)) {
        const auto same = [&](const Color& c) { return c.r == r.color.r && c.g == r.color.g && c.b == r.color.b; };
        if (dots.size() < 3 && std::none_of(dots.begin(), dots.end(), same)) dots.push_back(r.color);
    }
    return dots;
}
// What comes next, from a day on.
std::vector<CalRow> calNext(const App& app, const CalData& D, int day, size_t most) {
    std::vector<CalRow> out;
    for (int n = 0; n < 62 && out.size() < most; n++, day = whentext::addDays(day, 1))
        for (CalRow& r : calDay(app, D, day)) if (!r.over && out.size() < most) out.push_back(std::move(r));
    return out;
}

int calPicked() {
    const ClockPanel& P = g_cal.month;
    return P.selY > 0 ? P.selY * 10000 + (P.selM + 1) * 100 + P.selD : clkDayKey(clkLocalTm());
}
void calPick(int day) {
    ClockPanel& P = g_cal.month;
    P.selY = P.year = day / 10000; P.selM = P.month = day / 100 % 100 - 1; P.selD = day % 100;
    g_cal.scroll = 0;
}
// The typed line, with the day that is meant when it names none: the picked one, or the next time the clock says it.
whentext::When calTyped() {
    const std::tm now = clkLocalTm();
    whentext::When W = whentext::parse(g_cal.add.text, now);
    if (!W.day) W.day = g_cal.month.selY <= 0 && W.from >= 0 && W.from <= now.tm_hour * 60 + now.tm_min ? whentext::addDays(clkDayKey(now), 1) : calPicked();
    return W;
}
std::string calDayName(int day) {
    const int today = clkDayKey(clkLocalTm());
    return day == today ? i18n::tr("Today") : day == whentext::addDays(today, 1) ? i18n::tr("Tomorrow") : clkFormat("%a %-d %b", whentext::noon(day));
}

enum { kCalSetup = 600, kCalBack, kCalForce, kCalAdd, kCalWhere, kCalName, kCalAddSource, kCalUndo, kCalList, kCalRow = 700, kCalJoin = 800, kCalDrop = 900, kCalColor = 1000, kCalSrcDrop = 1100 };

void calPaintRow(DashCtx& X, const CalRow& r, int i, double x, double y, double w, double h, bool withDay) {
    const char* ink = "on_primary_container";
    const bool own = r.kind == 'o' || r.kind == 'g', go = r.kind == 't' || r.kind == 'r';
    X.hit(kCalRow + i, x, y, w, h);
    const bool hot = X.hot(kCalRow + i) || X.hot(kCalDrop + i) || X.hot(kCalJoin + i);
    roundedRect(X.cr, x, y, w, h, 18);
    setSource(X.cr, X.app.color(ink), X.down(kCalRow + i) && go ? 0.18 : hot ? 0.13 : 0.08);
    cairo_fill(X.cr);
    const double a = r.over ? 0.5 : 1;
    roundedRect(X.cr, x + 12, y + 12, 5, h - 24, 2.5);
    setSource(X.cr, r.color, a);
    cairo_fill(X.cr);
    double right = x + w - 12;
    if (!r.link.empty()) {
        const std::string label = i18n::tr(r.join ? "Join" : "Open");
        const double bw = clkTextWidth(X.L, label, 13, true) + 48;
        planButton(X, kCalJoin + i, right - bw, y + (h - 32) / 2, bw, 32, r.join ? "videocamera" : "link-minimalistic", label, "primary", "on_primary");
        right -= bw + 8;
    }
    if (own && hot) {
        planButton(X, kCalDrop + i, right - 32, y + (h - 32) / 2, 32, 32, "trash-bin-minimalistic", "", "error_container", "on_error_container");
        right -= 40;
    }
    planFit(X, r.title, 14, true, x + 28, y + h / 2 - 9, right - x - 28, ink, a);
    planFit(X, (withDay ? calDayName(r.day) + " · " : "") + r.time + (r.place.empty() ? "" : " · " + r.place), 12, false, x + 28, y + h / 2 + 10, right - x - 28, ink, 0.8 * a);
}

void calPaintAgenda(DashCtx& X, double x, double w) {
    CalTab& T = g_cal;
    const auto D = calData();
    const int day = calPicked(), today = clkDayKey(clkLocalTm());
    std::tm d = whentext::noon(day), t0 = whentext::noon(today);
    const char* ink = "on_primary_container";
    shapePath(X.cr, "Cookie9Sided", x + 14, 12, 60);
    setSource(X.cr, X.app.color("primary"));
    cairo_fill(X.cr);
    X.text(std::to_string(d.tm_mday), 24, true, x + 14, 42, "on_primary", 1, 60, 1);
    planFit(X, clkFormat("%A", d), 20, true, x + 88, 32, w - 88 - 60, ink);
    const long away = std::lround((std::mktime(&d) - std::mktime(&t0)) / 86400.0);
    const std::string sub = clkFormat("%B %Y", d) + (away == 0 ? std::string(" · ") + i18n::tr("Today") : away == 1 ? std::string(" · ") + i18n::tr("Tomorrow") : std::string(" · ") + (away > 0 ? "+" : "") + std::to_string(away) + " " + i18n::tr("days"));
    planFit(X, sub, 13, false, x + 88, 55, w - 88 - 60, ink, 0.8);
    planButton(X, kCalSetup, x + w - 54, 22, 40, 40, "calendar-add", "", "primary_container", ink);

    std::vector<CalRow> rows = calDay(X.app, *D, day);
    const bool next = rows.empty();
    const double rowH = 56, gap = 6;
    double y = 86;
    const bool undo = !T.undo.empty();
    if (next) {
        rows = calNext(X.app, *D, std::max(day, today), 4);
        X.text(i18n::tr("Nothing on this day"), 14, true, x + 20, y + 10, ink);
        y += 24;
        if (!rows.empty()) { X.text(i18n::tr("Next up"), 13, false, x + 20, y + 8, ink, 0.8); y += 24; }
        else {
            planFit(X, i18n::tr(T.sources.empty() ? "Add your calendars with the button above, or type an event on the left" : "Nothing in the next two months"), 13, false, x + 20, y + 18, w - 40, ink, 0.8, 0, 2);
            shapePath(X.cr, "Cookie12Sided", x + (w - 120) / 2, y + 66, 120);
            setSource(X.cr, X.app.color(ink), 0.09);
            cairo_fill(X.cr);
            drawIcon(X.cr, "calendar-minimalistic", x + (w - 48) / 2, y + 102, 48, X.app.color(ink));
        }
    }
    const double bottom = X.h - (undo ? 58 : 12);
    T.fits = std::max(1, static_cast<int>((bottom - y + gap) / (rowH + gap)));
    T.rows = static_cast<int>(rows.size());
    T.scroll = std::clamp(T.scroll, 0, std::max(0, T.rows - T.fits));
    T.links.clear(); T.uids.clear(); T.kinds.clear();
    for (int i = 0; i < T.fits && i + T.scroll < T.rows; i++, y += rowH + gap) {
        const CalRow& r = rows[static_cast<size_t>(i + T.scroll)];
        T.links.push_back(r.link); T.uids.push_back(r.uid); T.kinds.push_back(r.kind);
        calPaintRow(X, r, i, x + 12, y, w - 24, rowH, next);
    }
    if (T.rows > T.fits) {  // where in the list it is
        const double len = T.fits * (rowH + gap) - gap, part = len * T.fits / T.rows, top = y - gap - len;
        roundedRect(X.cr, x + w - 8, top + (len - part) * T.scroll / (T.rows - T.fits), 4, part, 2);
        setSource(X.cr, X.app.color(ink), 0.35);
        cairo_fill(X.cr);
    }
    if (undo) {
        X.text(i18n::tr("Event removed"), 13, false, x + 24, X.h - 32, ink, 0.9);
        planButton(X, kCalUndo, x + w - 112, X.h - 50, 100, 36, "undo-left-round", i18n::tr("Undo"), "primary", "on_primary");
    }
}

void calPaintSetup(DashCtx& X, double x, double w) {
    CalTab& T = g_cal;
    const auto D = calData();
    const char* ink = "on_secondary_container";
    planButton(X, kCalBack, x + 12, 14, 40, 40, "alt-arrow-left", "", "surface_container_highest", "on_surface");
    X.text(i18n::tr("Calendars"), 20, true, x + 64, 34, ink);
    if (!T.sources.empty()) planButton(X, kCalForce, x + w - 52, 14, 40, 40, "refresh", "", "surface_container_highest", "on_surface", g_calBusy ? 0.4 : 1);
    const double rowH = 48, gap = 6;
    double y = 66;
    T.fits = 3;
    T.rows = static_cast<int>(T.sources.size());
    T.scroll = std::clamp(T.scroll, 0, std::max(0, T.rows - T.fits));
    if (T.sources.empty()) planFit(X, i18n::tr("Google: Settings > your calendar > \"Secret address in iCal format\". Nextcloud and holiday calendars have such a link too, and a file works as well."), 13, false, x + 20, y + 44, w - 40, ink, 0.85, 0, 5);
    for (int i = T.scroll; i < T.rows && i < T.scroll + T.fits; i++, y += rowH + gap) {
        const CalSource& s = T.sources[static_cast<size_t>(i)];
        roundedRect(X.cr, x + 12, y, w - 24, rowH, 18);
        setSource(X.cr, X.app.color("surface_container_highest"));
        cairo_fill(X.cr);
        const bool google = calIsGoogle(s);  // (its name, colour and whether it shows are changed in Google Calendar)
        if (!google) X.hit(kCalColor + i, x + 16, y + 4, 40, 40);
        unsigned rgb = 0;
        std::sscanf(s.color.c_str(), "#%x", &rgb);
        shapePath(X.cr, X.hot(kCalColor + i) ? "Cookie9Sided" : "Circle", x + 24, y + 12, 24);
        setSource(X.cr, Color{(rgb >> 16 & 255) / 255.0, (rgb >> 8 & 255) / 255.0, (rgb & 255) / 255.0});
        cairo_fill(X.cr);
        std::string sub = google ? "Google" : i18n::tr(calIsLink(s.where) ? "Link" : "File");
        bool wrong = false;
        if (const auto it = D->status.find(s.id); it == D->status.end()) sub += std::string(" · ") + i18n::tr("Loading…");
        else if (!it->second.second.empty()) { sub = i18n::tr(it->second.second.c_str()); wrong = true; }
        else {
            const long mins = std::max(0L, static_cast<long>(std::time(nullptr) - it->second.first) / 60);
            sub += std::string(" · ") + (mins < 1 ? i18n::tr("just now") : mins < 120 ? std::to_string(mins) + " min" : std::to_string(mins / 60) + " h");
        }
        planFit(X, s.name, 14, true, x + 64, y + 16, w - 128, "on_surface");
        planFit(X, sub, 12, false, x + 64, y + 34, w - 128, wrong ? "error" : "on_surface_variant");
        if (!google) planButton(X, kCalSrcDrop + i, x + w - 54, y + 8, 32, 32, "trash-bin-minimalistic", "", "surface_container_highest", X.hot(kCalSrcDrop + i) ? "error" : "on_surface_variant");
    }
    y = X.h - 146;
    planFit(X, T.note, 12, true, x + 24, y + 6, w - 48, "error");
    dashFieldPaint(X, T.where, kCalWhere, "link-minimalistic", i18n::tr("Link or file (.ics)"), x + 12, y + 20, w - 24, 44);
    dashFieldPaint(X, T.name, kCalName, "pen", i18n::tr("Name"), x + 12, y + 72, w - 24 - 108, 44);
    planButton(X, kCalAddSource, x + w - 112, y + 72, 100, 44, "add-circle", i18n::tr("Add"), "primary", "on_primary");
}

void dashCalPaint(DashCtx& X) {
    CalTab& T = g_cal;
    ClockPanel& P = T.month;
    const std::tm now = clkLocalTm();
    if (!P.year) { P.year = now.tm_year + 1900; P.month = now.tm_mon; }
    P.lastMin = now.tm_min;
    P.hits.clear();
    P.hover = std::max(0, X.app.ic.hover);
    ClkCtx C{X.app, P, X.cr, X.L};
    const double mw = 388;
    clkCalendar(C, 0, 0, mw, now);
    const auto D = calData();
    const std::tm first = whentext::noon(P.year * 10000 + (P.month + 1) * 100 + 1);
    const int cell0 = whentext::addDays(clkDayKey(first), -((first.tm_wday - (X.app.cfg.calendarMonday ? 1 : 0) + 7) % 7)), today = clkDayKey(now);
    for (const auto& h : P.hits) {
        X.hit(h.first, h.second.x, h.second.y, h.second.w, h.second.h);
        if (h.first < ClkDay || h.first >= ClkDay + 42) continue;
        const int day = whentext::addDays(cell0, h.first - ClkDay);
        const std::vector<Color> dots = calDots(X.app, day);
        for (size_t i = 0; i < dots.size(); i++) {
            cairo_arc(X.cr, h.second.x + h.second.w / 2 + (i - (dots.size() - 1) / 2.0) * 6, h.second.y + h.second.h / 2 + 11.5, 2.1, 0, 2 * M_PI);
            setSource(X.cr, day == today ? X.app.color("on_primary") : dots[i], day / 100 % 100 == P.month + 1 ? 1 : 0.4);
            cairo_fill(X.cr);
        }
    }
    dashFieldPaint(X, T.add, kCalAdd, "calendar-add", i18n::tr("tomorrow 15:00 dentist"), 0, kClkBodyH + 12, mw, 48);
    const whentext::When W = calTyped();
    std::string say = i18n::tr("Type a day, a time and a name");
    if (!T.add.text.empty()) {
        std::tm t = whentext::noon(W.day);
        const auto clock = [&](int m) { t.tm_hour = m / 60; t.tm_min = m % 60; return clockTimeString(X.app, t) + (X.app.cfg.clock24 ? "" : m < 720 ? " am" : " pm"); };
        say = calDayName(W.day) + " · " + (W.from < 0 ? std::string(i18n::tr("All day")) : clock(W.from) + (W.to < 0 ? "" : " – " + clock(W.to))) + (W.title.empty() ? "" : " · " + W.title);
    }
    planFit(X, say, 12, !T.add.text.empty(), 18, kClkBodyH + 74, mw - 36, T.add.text.empty() ? "on_surface_variant" : "primary");

    const double x = mw + 20, w = X.w - x;
    X.hit(kCalList, x, 0, w, X.h);
    X.card(x, 0, w, X.h, T.setup ? "secondary_container" : "primary_container", 28);
    if (T.setup) calPaintSetup(X, x, w); else calPaintAgenda(X, x, w);
}

void calAddSource() {
    CalTab& T = g_cal;
    std::string where = T.where.text;
    where.erase(0, std::min(where.size(), where.find_first_not_of(' ')));
    while (!where.empty() && where.back() == ' ') where.pop_back();
    if (where.rfind("webcal://", 0) == 0) where.replace(0, 6, "https");
    const bool link = calIsLink(where);
    if (link && where.rfind("https://", 0) != 0) { T.note = i18n::tr("Only https links"); return; }
    std::error_code ec;
    if (!link && !std::filesystem::is_regular_file(calPath(where), ec)) { T.note = i18n::tr("No such file, and not a link"); return; }
    if (T.sources.size() >= 40) return;
    CalSource s;
    s.id = "c" + std::to_string(epochMs());
    s.where = where;
    s.name = T.name.text;
    if (s.name.empty()) s.name = link ? where.substr(8, where.find_first_of("/?", 8) - 8) : std::filesystem::path(where).stem().string();
    for (const char* c : kCalColors) if (s.color.empty() && std::none_of(T.sources.begin(), T.sources.end(), [&](const CalSource& o) { return o.color == c; })) s.color = c;
    if (s.color.empty()) s.color = kCalColors[T.sources.size() % 8];
    T.sources.push_back(s);
    if (!calWriteSources()) { T.sources.pop_back(); T.note = i18n::tr("Could not save"); return; }
    T.where = T.name = {};
    T.note.clear();
    T.scroll = static_cast<int>(T.sources.size());
    calSync(2);
}
void calAddTyped() {
    const whentext::When W = calTyped();
    if (W.title.empty() || !calAddOwn(W)) return;
    g_cal.add.text.clear();
    calPick(W.day);
    calSync(2);
}
void dashCalClick(App& app, int id, double, double, uint32_t button) {
    CalTab& T = g_cal;
    ClockPanel& P = T.month;
    if (button != 0x110) return;
    const std::tm now = clkLocalTm();
    T.add.focus = id == kCalAdd;
    T.where.focus = id == kCalWhere;
    T.name.focus = id == kCalName;
    if (id == ClkPrev) clkShiftMonth(P, -1);
    else if (id == ClkNext) clkShiftMonth(P, 1);
    else if (id == ClkToday) { P.year = now.tm_year + 1900; P.month = now.tm_mon; P.selY = -1; T.scroll = 0; }
    else if (id >= ClkDay && id < ClkDay + 42) { clkPickDay(app, P, id - ClkDay); T.scroll = 0; T.setup = false; }
    else if (id == kCalSetup) { T.setup = true; T.scroll = 0; }
    else if (id == kCalBack) { T.setup = false; T.scroll = 0; T.note.clear(); }
    else if (id == kCalForce) { g_google.due = {}; calSync(3); }
    else if (id == kCalAddSource) calAddSource();
    else if (id == kCalUndo) { if (calWrite(T.undoFile, T.undo)) { T.undo.clear(); calSync(2); } }
    else if (id >= kCalSrcDrop && id < kCalSrcDrop + 100) {
        const size_t i = static_cast<size_t>(id - kCalSrcDrop);
        if (i < T.sources.size()) { T.sources.erase(T.sources.begin() + static_cast<long>(i)); if (!calWriteSources()) calReadSources(); calSync(2); }
    }
    else if (id >= kCalColor && id < kCalColor + 100) {
        const size_t i = static_cast<size_t>(id - kCalColor);
        if (i >= T.sources.size()) return;
        size_t c = 0;
        while (c < 8 && T.sources[i].color != kCalColors[c]) c++;
        T.sources[i].color = kCalColors[(c + 1) % 8];
        calWriteSources();
    }
    else if (id >= kCalDrop && id < kCalDrop + 100) {
        const size_t i = static_cast<size_t>(id - kCalDrop);
        if (i < T.uids.size() && (T.kinds[i] == 'g' ? calRemoveGoogle(T.uids[i]) : calRemoveOwn(T.uids[i]))) calSync(2);
    }
    else if (id >= kCalJoin && id < kCalJoin + 100) {
        const size_t i = static_cast<size_t>(id - kCalJoin);
        if (i < T.links.size() && (T.links[i].rfind("https://", 0) == 0 || T.links[i].rfind("http://", 0) == 0)) { runDetached({"xdg-open", T.links[i].c_str()}); retractIslandCard(app); }
    }
    else if (id >= kCalRow && id < kCalRow + 100) {
        const size_t i = static_cast<size_t>(id - kCalRow);
        if (i < T.kinds.size() && T.kinds[i] == 't') dashSelect(app, "tasks", 1);
        else if (i < T.kinds.size() && T.kinds[i] == 'r') focusView(app, 3);
    }
}
bool dashCalScroll(App& app, int id, int dir) {
    if (dashBodyX(app) > 400) g_cal.scroll = std::clamp(g_cal.scroll + dir, 0, std::max(0, g_cal.rows - g_cal.fits));
    else if (id != kCalAdd) clkShiftMonth(g_cal.month, dir);
    return true;
}
bool dashCalKey(App& app, uint32_t key) {
    CalTab& T = g_cal;
    if (T.add.focus) { const bool took = dashFieldKey(app, T.add, key); if (T.add.entered) { T.add.entered = false; calAddTyped(); } return took; }
    if (T.where.focus) {
        if (key == KEY_TAB) { T.where.focus = false; T.name.focus = true; return true; }
        const bool took = dashFieldKey(app, T.where, key);
        T.note.clear();
        if (T.where.entered) { T.where.entered = T.where.focus = false; T.name.focus = true; }
        return took;
    }
    if (T.name.focus) { const bool took = dashFieldKey(app, T.name, key); if (T.name.entered) { T.name.entered = false; calAddSource(); } return took; }
    if (T.setup && key == KEY_ESC) { T.setup = false; return true; }
    return false;
}
void calRefresh() {
    calReadSources();
    if (const bool old = calStale(); old || !g_calVersion) calSync(old ? 2 : 1);
}
// The desktop widget: its dots, and the day that is clicked.
void calWidgetTick(App& app, CalW& X, std::chrono::steady_clock::time_point now, int& timeoutMs) {
    if (now >= X.nextCheck) { X.nextCheck = now + std::chrono::minutes(1); calRefresh(); }
    if (const int v = g_calVersion + g_todoSaves; v != X.shown) { X.shown = v; deskDraw(app, X); }
    if (g_calBusy) timeoutMs = timeoutMs < 0 ? 300 : std::min(timeoutMs, 300);
}
void calOpenDay(App& app, int day) {
    calPick(day);
    g_cal.setup = false;
    dashOpen(app, "calendar", nullptr);
}
bool dashCalTick(App&) {
    CalTab& T = g_cal;
    bool draw = T.version != g_calVersion;
    T.version = g_calVersion;
    if (!T.undo.empty() && std::chrono::steady_clock::now() > T.undoUntil) { T.undo.clear(); draw = true; }
    if (clkLocalTm().tm_min != T.month.lastMin) { draw = true; if (calStale()) calSync(2); }
    return draw;
}
void dashCalShow(App&, bool on) {
    if (!on) { g_cal.add.focus = g_cal.where.focus = g_cal.name.focus = false; return; }
    calRefresh();
    googleNow();
}
const DashTab kDashCalendar{"calendar", "calendar", "Calendar", 828, 376, dashCalPaint, dashCalClick, nullptr, dashCalScroll, dashCalKey, dashCalTick, dashCalShow};
