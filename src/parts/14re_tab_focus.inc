// Dashboard > Focus: the pomodoro (app.timer), the timers, the stopwatch and the alarms of the shell (14u_timers.inc), one view each. They are the
// same ones as in the clock popup, on the desktop and in Tools, and run on without this tab.
struct FocusTab {
    int view = 0, scroll = 0, rows = 0, fits = 1;
    DashField timer, alarm;
    int hour = 7, minute = 30, days = 0;  // the alarm that is set up; days: a bit for each, 1 Sunday
    std::string shown;                    // what the clocks said when it was drawn
};
FocusTab g_focus;
enum { kFoView = 1, kFoGo = 10, kFoSkip, kFoReset, kFoPhase, kFoTimer = 20, kFoTimerGo, kFoSwGo, kFoSwLap, kFoSwReset, kFoHour, kFoMinute, kFoAlarm, kFoAlarmGo, kFoHourUp, kFoHourDown, kFoMinuteUp, kFoMinuteDown, kFoBlock = 40, kFoPreset = 60, kFoDay = 80,
       kFoPause = 100, kFoMore = 200, kFoDrop = 300, kFoAlarmOn = 400, kFoAlarmDrop = 500 };
constexpr double kFoTop = 60;
constexpr int kFoPresets[8] = {1, 3, 5, 10, 15, 20, 30, 60};

void focusView(App& app, int view) {
    g_focus.view = view;
    g_focus.scroll = 0;
    dashSelect(app, "focus", 1);
}
// 0 focus, 1 short break, 2 long break: the round starts over with that.
void focusPhase(ClockTimer& T, int phase) {
    clkBank(T);
    T.running = false;
    T.isBreak = phase > 0;
    T.cycle = phase == 2 ? T.cycles - 1 : phase == 1 ? std::min(T.cycle, T.cycles - 2) : T.cycle;
    T.left = clkLap(T);
    clkKeep(T);
}
void focusStart(App& app, const std::string& name) {
    ClockTimer& T = app.timer;
    if (T.isBreak) focusPhase(T, 0);
    T.task = timersClean(name);
    if (T.running) clkKeep(T); else clkToggle(T);
    focusView(app, 0);
}
std::string focusSpan(double secs) {  // "1 h 05", "40 min"
    const int m = static_cast<int>(secs / 60);
    return m < 60 ? std::to_string(m) + " min" : std::to_string(m / 60) + " h" + (m % 60 ? (m % 60 < 10 ? " 0" : " ") + std::to_string(m % 60) : "");
}

void focusPaintPomodoro(DashCtx& X) {
    const ClockTimer& T = X.app.timer;
    const double left = clkLeft(T, std::chrono::steady_clock::now()), y = kFoTop, h = X.h - y, w = 540;
    const bool rest = T.isBreak;
    const char *bg = rest ? "tertiary_container" : "primary_container", *ink = rest ? "on_tertiary_container" : "on_primary_container", *accent = rest ? "tertiary" : "primary", *onAccent = rest ? "on_tertiary" : "on_primary";
    X.card(0, y, w, h, bg, 28);
    drawIcon(X.cr, rest ? "cup-hot" : "target", 24, y + 19, 22, X.app.color(ink), true);
    planFit(X, rest ? i18n::tr(clkLongBreak(T) ? "Long break" : "Short break") : T.task.empty() ? i18n::tr("Focus") : T.task, 16, true, 54, y + 30, w - 80, ink);
    const int secs = static_cast<int>(std::ceil(left - 0.001));
    char b[16];
    std::snprintf(b, sizeof b, "%02d:%02d", secs / 60, secs % 60);
    planTime(X, b, 104, 0, y + 104, w, ink);
    // twelve blocks of five minutes: what is left of the round. A click on one sets how long it is.
    const double gap = 6, bw = (w - 48 - 11 * gap) / 12, by = y + 172, bh = 44;
    const int lap = clkLap(T);
    for (int i = 0; i < 12; i++) {
        const double x = 24 + i * (bw + gap), part = std::clamp((left - i * 300) / 300, 0.0, 1.0);
        if (!T.running) X.hit(kFoBlock + i, x - gap / 2, by - 4, bw + gap, bh + 8);
        cairo_save(X.cr);
        roundedRect(X.cr, x, by, bw, bh, 13);
        cairo_clip_preserve(X.cr);
        setSource(X.cr, X.app.color(ink), i * 300 < lap ? 0.2 : X.hot(kFoBlock + i) ? 0.16 : 0.07);
        cairo_fill(X.cr);
        cairo_rectangle(X.cr, x, by, bw * part, bh);
        setSource(X.cr, X.app.color(accent));
        cairo_fill(X.cr);
        cairo_restore(X.cr);
    }
    const double gy = y + h - 72;
    planButton(X, kFoGo, 24, gy, 200, 56, T.running ? "pause" : "play", i18n::tr(T.running ? "Pause" : left < lap - 0.5 ? "Resume" : "Start"), accent, onAccent);
    planButton(X, kFoSkip, 232, gy, 72, 56, "skip-next", "", "surface", "on_surface");
    planButton(X, kFoReset, 312, gy, 72, 56, "restart", "", "surface", "on_surface");
    if (!T.running) planFit(X, i18n::tr("Tap a block to set the length"), 12, false, 396, gy + 28, w - 396 - 20, ink, 0.75, 0, 2);

    const double x = w + 12, rw = X.w - x;
    static const struct { const char *name, *icon; } kPhases[3] = {{"Focus", "target"}, {"Short break", "cup-hot"}, {"Long break", "armchair"}};
    const int now = clkLongBreak(T) ? 2 : rest ? 1 : 0, lengths[3] = {T.focus, T.shortBreak, T.longBreak};
    for (int i = 0; i < 3; i++) {
        const double py = y + i * 58;
        const bool on = i == now;
        X.hit(kFoPhase + i, x, py, rw, 52);
        X.card(x, py, rw, 52, on ? accent : "surface_container_high", on ? 26 : 16);
        roundedRect(X.cr, x, py, rw, 52, on ? 26 : 16);
        const char* c = on ? onAccent : "on_surface";
        setSource(X.cr, X.app.color(c), X.down(kFoPhase + i) ? 0.14 : X.hot(kFoPhase + i) ? 0.08 : 0);
        cairo_fill(X.cr);
        drawIcon(X.cr, kPhases[i].icon, x + 18, py + 16, 20, X.app.color(c), on);
        planFit(X, i18n::tr(kPhases[i].name), 15, true, x + 48, py + 26, rw - 48 - 76, c);
        X.text(std::to_string(lengths[i] / 60) + " min", 13, true, x, py + 26, c, 0.85, rw - 18, 2);
    }
    const double cy = y + 178, ch = h - 178, cw = (rw - 12) / 2;
    X.card(x, cy, cw, ch, "secondary_container", 24);
    X.text(i18n::tr("Round"), 13, false, x + 16, cy + 24, "on_secondary_container", 0.85);
    X.text(std::to_string(T.cycle + 1) + " / " + std::to_string(T.cycles), 26, true, x + 16, cy + 56, "on_secondary_container");
    for (int i = 0; i < T.cycles; i++) {
        const double s = 20, dx = x + 14 + i * 25.5;
        shapePath(X.cr, i <= T.cycle ? "Cookie9Sided" : "Circle", dx, cy + ch - 42, s);
        setSource(X.cr, X.app.color(i < T.cycle || (i == T.cycle && rest) ? "secondary" : "on_secondary_container"), i < T.cycle || (i == T.cycle && rest) ? 1 : i == T.cycle ? 0.45 : 0.16);
        cairo_fill(X.cr);
    }
    X.card(x + cw + 12, cy, cw, ch, "surface_container_high", 24);
    X.text(i18n::tr("Today"), 13, false, x + cw + 28, cy + 24, "on_surface_variant");
    planFit(X, focusSpan(clkFocused(T)), 24, true, x + cw + 28, cy + 56, cw - 28, "on_surface");
    drawIcon(X.cr, "fire", x + cw + 28, cy + ch - 44, 24, X.app.color("primary"), true);
}

void focusPaintTimers(DashCtx& X) {
    FocusTab& F = g_focus;
    const double y = kFoTop, h = X.h - y, w = 320;
    X.card(0, y, w, h, "secondary_container", 28);
    X.text(i18n::tr("New timer"), 18, true, 20, y + 30, "on_secondary_container");
    for (int i = 0; i < 8; i++) {
        const double bw = (w - 32 - 3 * 8) / 4, x = 16 + i % 4 * (bw + 8), py = y + 58 + i / 4 * 72;
        X.hit(kFoPreset + i, x, py, bw, 64);
        roundedRect(X.cr, x, py, bw, 64, X.down(kFoPreset + i) ? 14 : 22);
        setSource(X.cr, X.app.color(X.hot(kFoPreset + i) ? "secondary" : "surface"));
        cairo_fill(X.cr);
        const char* ink = X.hot(kFoPreset + i) ? "on_secondary" : "on_surface";
        X.text(std::to_string(kFoPresets[i]), 22, true, x, py + 26, ink, 1, bw, 1);
        X.text("min", 11, false, x, py + 48, ink, 0.75, bw, 1);
    }
    dashFieldPaint(X, F.timer, kFoTimer, "hourglass", i18n::tr("12 tea, 1h30m, 25:00"), 16, y + 206, w - 32, 44);
    planButton(X, kFoTimerGo, 16, y + h - 58, w - 32, 46, "play", i18n::tr("Start"), "primary", "on_primary");

    const std::vector<TimerItem>& T = g_timers.timers;
    const double x = w + 12, rw = X.w - x, rh = 98, slot = 107;
    F.rows = static_cast<int>(T.size());
    F.fits = 3;
    F.scroll = std::clamp(F.scroll, 0, std::max(0, F.rows - F.fits));
    if (T.empty()) {
        shapePath(X.cr, "Cookie12Sided", x + (rw - 132) / 2, y + 50, 132);
        setSource(X.cr, X.app.color("surface_container_high"));
        cairo_fill(X.cr);
        drawIcon(X.cr, "hourglass", x + (rw - 56) / 2, y + 88, 56, X.app.color("primary"));
        X.text(i18n::tr("No timer runs"), 16, true, x, y + 212, "on_surface", 1, rw, 1);
    }
    for (int s = 0; s < F.fits && s + F.scroll < F.rows; s++) {
        const TimerItem& t = T[static_cast<size_t>(s + F.scroll)];
        const double ry = y + s * slot, left = timerLeft(t);
        const char *bg = t.done ? "error_container" : t.running ? "primary_container" : "surface_container_high", *ink = t.done ? "on_error_container" : t.running ? "on_primary_container" : "on_surface";
        X.card(x, ry, rw, rh, bg, 24);
        planTime(X, clockText(std::ceil(left - 0.001)), 38, x + 20, ry + 36, 0, ink, 0);
        planFit(X, !t.label.empty() ? t.label : t.done ? i18n::tr("Time is up") : i18n::tr("Timer") + (" · " + clockText(t.total)), 13, false, x + 20, ry + 66, rw - 200, ink, 0.85);
        const double x0 = x + 20, x1 = x + rw - 20, at = x0 + (x1 - x0) * (t.total > 0 ? std::clamp(1 - left / t.total, 0.0, 1.0) : 1);
        setSource(X.cr, X.app.color(ink), 0.16);
        if (at + 10 < x1) wavyLine(X.cr, at + 8, x1, ry + 84, 5, 0, 1, 1, 0);
        setSource(X.cr, X.app.color(t.done ? "error" : "primary"));
        if (at > x0 + 5) wavyLine(X.cr, x0, at, ry + 84, 5, t.running ? 0.5 : 0, 12, x1 - x0, 0);
        double bx = x + rw - 16 - 44;
        planButton(X, kFoDrop + s, bx, ry + 14, 44, 44, "close-circle", "", bg, ink);
        if (!t.done) { bx -= 74; planButton(X, kFoMore + s, bx, ry + 14, 68, 44, nullptr, "+1 min", "surface", "on_surface"); }
        bx -= 54;
        planButton(X, kFoPause + s, bx, ry + 14, 48, 44, t.done ? "restart" : t.running ? "pause" : "play", "", t.done ? "error" : "primary", t.done ? "on_error" : "on_primary");
    }
}

std::string focusTenths(double secs) {
    char b[24];
    std::snprintf(b, sizeof b, ".%d", static_cast<int>(secs * 10) % 10);
    return b;
}
void focusPaintStopwatch(DashCtx& X) {
    FocusTab& F = g_focus;
    const TimersState& T = g_timers;
    const double y = kFoTop, h = X.h - y, w = 520, t = swElapsed(T);
    X.card(0, y, w, h, "tertiary_container", 28);
    cairo_save(X.cr);
    roundedRect(X.cr, 0, y, w, h, 28);
    cairo_clip(X.cr);
    shapePath(X.cr, "Cookie12Sided", w - 210, y - 60, 280);
    setSource(X.cr, X.app.color("tertiary"), 0.14);
    cairo_fill(X.cr);
    cairo_restore(X.cr);
    const std::string big = clockText(t);
    const double px = big.size() > 5 ? 76 : 104, dw = planTime(X, big, px, 28, y + 112, 0, "on_tertiary_container", 0);
    planTime(X, focusTenths(t), px * 0.45, 30 + dw, y + 112 + px * 0.2, 0, "on_tertiary_container", 0, 0.75);
    const double gy = y + h - 80;
    planButton(X, kFoSwGo, 24, gy, 200, 56, T.swRunning ? "pause" : "play", i18n::tr(T.swRunning ? "Pause" : t > 0 ? "Resume" : "Start"), "tertiary", "on_tertiary");
    if (T.swRunning) planButton(X, kFoSwLap, 232, gy, 120, 56, "flag", i18n::tr("Lap"), "surface", "on_surface");
    if (t > 0) planButton(X, kFoSwReset, T.swRunning ? 360 : 232, gy, 72, 56, "restart", "", "surface", "on_surface");
    const double x = w + 12, rw = X.w - x, slot = 48;
    X.card(x, y, rw, h, "surface_container_high", 28);
    X.text(i18n::tr("Laps"), 16, true, x + 20, y + 28, "on_surface");
    F.rows = static_cast<int>(T.swLaps.size());
    F.fits = 5;
    F.scroll = std::clamp(F.scroll, 0, std::max(0, F.rows - F.fits));
    if (!F.rows) X.text(i18n::tr("No laps yet"), 13, false, x, y + h / 2, "on_surface_variant", 1, rw, 1);
    double best = 1e18;
    for (size_t i = 0; i < T.swLaps.size(); i++) best = std::min(best, T.swLaps[i] - (i ? T.swLaps[i - 1] : 0));
    for (int s = 0; s < F.fits && s + F.scroll < F.rows; s++) {  // the newest first
        const size_t i = static_cast<size_t>(F.rows - 1 - s - F.scroll);
        const double split = T.swLaps[i] - (i ? T.swLaps[i - 1] : 0), ry = y + 54 + s * slot;
        const bool top = F.rows > 1 && split == best;  // (the fastest one)
        roundedRect(X.cr, x + 12, ry, rw - 24, 42, 16);
        setSource(X.cr, X.app.color(top ? "primary_container" : "surface_container_highest"));
        cairo_fill(X.cr);
        const char* ink = top ? "on_primary_container" : "on_surface";
        X.text(std::to_string(i + 1), 13, true, x + 28, ry + 21, ink, 0.7);
        planTime(X, clockText(split) + focusTenths(split), 17, x + 62, ry + 21, 0, ink, 0);
        planTime(X, clockText(T.swLaps[i]) + focusTenths(T.swLaps[i]), 12, x, ry + 21, rw - 28, ink, 2, 0.75);
    }
}

// When an alarm rings next, 0: not any more.
std::time_t focusNext(const ReminderItem& r) {
    const std::time_t now = std::time(nullptr);
    for (int n = 0, day = r.date ? r.date : clkDayKey(clkLocalTm(now)); n < 9; n++, day = whentext::addDays(day, 1)) {
        std::tm t = whentext::noon(day);
        if (!reminderOn(r, t.tm_wday)) continue;
        t.tm_hour = r.hour; t.tm_min = r.minute; t.tm_isdst = -1;
        const std::time_t at = std::mktime(&t);
        if (at > now) return at;
        if (r.date) return 0;
    }
    return 0;
}
std::string focusDays(int repeat) {  // "Mon Wed Fri"
    std::string out;
    for (int i = 1; i <= 7; i++) if (repeat >> (i % 7) & 1) out += (out.empty() ? "" : " ") + clkFormat("%a", whentext::noon(20230101 + i % 7));  // (1 January 2023 was a Sunday)
    return out;
}
std::string focusClock(const App& app, int hour, int minute) {
    std::tm t{};
    t.tm_hour = hour; t.tm_min = minute;
    return clockTimeString(app, t) + (app.cfg.clock24 ? "" : hour < 12 ? " am" : " pm");
}
void focusPaintAlarms(DashCtx& X) {
    FocusTab& F = g_focus;
    const double y = kFoTop, h = X.h - y, w = 340, bw = 144, bh = 104;
    X.card(0, y, w, h, "primary_container", 28);
    char b[8];
    for (int i = 0; i < 2; i++) {
        const double x = 16 + i * (w - 32 - bw);
        const int up = kFoHourUp + 2 * i;
        X.hit(kFoHour + i, x, y + 16, bw, bh);
        roundedRect(X.cr, x, y + 16, bw, bh, 24);
        setSource(X.cr, X.app.color("surface"));
        cairo_fill(X.cr);
        std::snprintf(b, sizeof b, "%02d", i ? F.minute : X.app.cfg.clock24 ? F.hour : F.hour % 12 ? F.hour % 12 : 12);
        planTime(X, b, 58, x, y + 16 + bh / 2, bw - 40, "on_surface");
        planButton(X, up, x + bw - 48, y + 24, 40, 40, "alt-arrow-up", "", "surface", "on_surface_variant");
        planButton(X, up + 1, x + bw - 48, y + 72, 40, 40, "alt-arrow-down", "", "surface", "on_surface_variant");
    }
    X.text(":", 40, true, 16 + bw, y + 14 + bh / 2, "on_primary_container", 1, w - 32 - 2 * bw, 1);
    if (!X.app.cfg.clock24) X.text(F.hour < 12 ? "AM" : "PM", 11, true, 28, y + 30, "on_surface_variant");
    const int first = X.app.cfg.calendarMonday ? 1 : 0;
    for (int i = 0; i < 7; i++) {
        const int d = (first + i) % 7;
        const double s = 38, x = 16 + i * (w - 32 - s) / 6;
        const bool on = F.days >> d & 1;
        X.hit(kFoDay + d, x, y + 134, s, s);
        shapePath(X.cr, on ? "Cookie9Sided" : "Circle", x, y + 134, s);
        setSource(X.cr, X.app.color(on ? "primary" : "on_primary_container"), on ? 1 : X.hot(kFoDay + d) ? 0.2 : 0.1);
        cairo_fill(X.cr);
        X.text(clkFirstGlyph(clkFormat("%a", whentext::noon(20230101 + d))), 13, true, x, y + 134 + s / 2, on ? "on_primary" : "on_primary_container", 1, s, 1);
    }
    ReminderItem n;
    n.hour = F.hour; n.minute = F.minute; n.repeat = F.days ? F.days | 128 : 0;
    const std::time_t at = focusNext(n);
    const int day = clkDayKey(clkLocalTm(at));
    planFit(X, F.days == 127 ? i18n::tr("Every day") : F.days == 62 ? i18n::tr("Weekdays") : F.days ? focusDays(F.days) : std::string(i18n::tr("Once")) + " · " + calDayName(day), 13, false, 20, y + 188, w - 40, "on_primary_container", 0.85);
    dashFieldPaint(X, F.alarm, kFoAlarm, "pen", i18n::tr("Name, or: tomorrow 7:30 train"), 16, y + 204, w - 32, 44);
    planButton(X, kFoAlarmGo, 16, y + h - 58, w - 32, 46, "alarm-add", i18n::tr("Set alarm"), "primary", "on_primary");

    const std::vector<ReminderItem>& R = g_timers.reminders;
    const double x = w + 12, rw = X.w - x, rh = 72, slot = 80;
    F.rows = static_cast<int>(R.size());
    F.fits = 4;
    F.scroll = std::clamp(F.scroll, 0, std::max(0, F.rows - F.fits));
    if (R.empty()) {
        shapePath(X.cr, "Cookie12Sided", x + (rw - 132) / 2, y + 50, 132);
        setSource(X.cr, X.app.color("surface_container_high"));
        cairo_fill(X.cr);
        drawIcon(X.cr, "alarm", x + (rw - 56) / 2, y + 88, 56, X.app.color("primary"));
        X.text(i18n::tr("No alarms"), 16, true, x, y + 212, "on_surface", 1, rw, 1);
    }
    for (int s = 0; s < F.fits && s + F.scroll < F.rows; s++) {
        const ReminderItem& r = R[static_cast<size_t>(s + F.scroll)];
        const double ry = y + s * slot, a = r.enabled ? 1 : 0.5;
        X.card(x, ry, rw, rh, r.enabled ? "secondary_container" : "surface_container_high", 24);
        const char* ink = r.enabled ? "on_secondary_container" : "on_surface";
        const double tw = std::max(108.0, X.text(focusClock(X.app, r.hour, r.minute), 30, true, x + 20, ry + rh / 2, ink, a) + 18.0);
        const std::time_t next = r.enabled ? focusNext(r) : 0;
        const long mins = next ? (next - std::time(nullptr) + 59) / 60 : 0;
        const std::string when = r.date ? calDayName(r.date) : r.repeat == 1 ? i18n::tr("Every day") : r.repeat == 2 ? i18n::tr("Weekdays") : r.repeat >= 128 ? focusDays(r.repeat) : i18n::tr("Once");
        const std::string in = !r.enabled ? std::string(i18n::tr("Off")) : !next ? "" : mins < 60 ? std::to_string(mins) + " min" : mins < 1440 ? std::to_string(mins / 60) + " h " + std::to_string(mins % 60) + " min" : calDayName(clkDayKey(clkLocalTm(next)));
        const double room = rw - 20 - tw - 126;
        planFit(X, r.label.empty() ? i18n::tr("Alarm") : r.label, 14, true, x + 20 + tw, ry + rh / 2 - 10, room, ink, a);
        planFit(X, when + (in.empty() || in == when ? "" : " · " + in), 12, false, x + 20 + tw, ry + rh / 2 + 11, room, ink, 0.8 * a);
        const double sx = x + rw - 116, sy = ry + (rh - 32) / 2;
        X.hit(kFoAlarmOn + s, sx - 4, ry + 12, 60, rh - 24);
        roundedRect(X.cr, sx, sy, 52, 32, 16);
        setSource(X.cr, X.app.color(r.enabled ? "primary" : "surface_container_highest"));
        cairo_fill(X.cr);
        const double k = r.enabled ? 24 : 16;
        cairo_arc(X.cr, sx + (r.enabled ? 36 : 16), sy + 16, k / 2 + (X.hot(kFoAlarmOn + s) ? 1 : 0), 0, 2 * M_PI);
        setSource(X.cr, X.app.color(r.enabled ? "on_primary" : "outline"));
        cairo_fill(X.cr);
        planButton(X, kFoAlarmDrop + s, x + rw - 54, ry + (rh - 40) / 2, 40, 40, "trash-bin-minimalistic", "", r.enabled ? "secondary_container" : "surface_container_high", X.hot(kFoAlarmDrop + s) ? "error" : ink);
    }
}

// What the view shows of the time: it is drawn again when this changes.
std::string focusShown(const App& app) {
    std::string s = std::to_string(clkLocalTm().tm_min);
    if (g_focus.view == 0) s += clockText(std::ceil(clkLeft(app.timer, std::chrono::steady_clock::now()) - 0.001)) + (app.timer.running ? "r" : "") + (app.timer.isBreak ? "b" : "");
    else if (g_focus.view == 1) for (const TimerItem& t : g_timers.timers) s += " " + clockText(std::ceil(timerLeft(t) - 0.001)) + (t.running ? "r" : t.done ? "d" : "");
    else if (g_focus.view == 2) s += clockText(swElapsed(g_timers)) + focusTenths(swElapsed(g_timers)) + std::to_string(g_timers.swLaps.size());
    else for (const ReminderItem& r : g_timers.reminders) s += (r.enabled ? " 1" : " 0") + std::to_string(r.id);
    return s;
}
void dashFocusPaint(DashCtx& X) {
    g_focus.shown = focusShown(X.app);
    planChoice(X, kFoView, {{"target", "Pomodoro"}, {"hourglass", "Timer"}, {"stopwatch", "Stopwatch"}, {"alarm", "Alarm"}}, g_focus.view, 0, 2, X.w, 44);
    if (g_focus.view == 0) focusPaintPomodoro(X);
    else if (g_focus.view == 1) focusPaintTimers(X);
    else if (g_focus.view == 2) focusPaintStopwatch(X);
    else focusPaintAlarms(X);
}
bool dashFocusTick(App& app) { return focusShown(app) != g_focus.shown; }

void focusAddTimer(App& app) {
    FocusTab& F = g_focus;
    std::istringstream in(F.timer.text);
    std::string length, name;
    in >> length;
    std::getline(in, name);
    if (name.rfind(" min", 0) == 0 && (name.size() == 4 || name[4] == ' ')) name.erase(0, 4);  // ("5 min tea")
    if (!length.empty() && length.find_first_not_of("0123456789") == std::string::npos) length += "m";  // (a number alone is minutes here)
    if (std::atoi(timersCommand(app, "timer", "add " + length + name).c_str()) <= 0) return;
    F.timer.text.clear();
    F.scroll = static_cast<int>(g_timers.timers.size());
}
void focusAddAlarm(App& app) {
    FocusTab& F = g_focus;
    const whentext::When W = whentext::parse(F.alarm.text, clkLocalTm());
    if (W.from >= 0) { F.hour = W.from / 60; F.minute = W.from % 60; }
    char b[48];
    std::snprintf(b, sizeof b, "add %02d:%02d ", F.hour, F.minute);
    std::string how = "once";
    if (W.day) { std::snprintf(b + 10, sizeof b - 10, "%04d-%02d-%02d", W.day / 10000, W.day / 100 % 100, W.day % 100); how.clear(); }
    else if (F.days) how = "on:" + reminderDays(F.days);
    if (std::atoi(timersCommand(app, "reminder", b + how + " " + W.title).c_str()) <= 0) return;
    F.alarm.text.clear();
    F.days = 0;
    F.scroll = static_cast<int>(g_timers.reminders.size());
}
void focusTurn(int id, int by) {  // the hour or the minute of the new alarm
    if (id == kFoHour) g_focus.hour = (g_focus.hour + by + 24) % 24;
    else g_focus.minute = (g_focus.minute + by + 60) % 60;
}
void dashFocusClick(App& app, int id, double, double, uint32_t button) {
    FocusTab& F = g_focus;
    ClockTimer& T = app.timer;
    if (button != 0x110) return;
    F.timer.focus = id == kFoTimer;
    F.alarm.focus = id == kFoAlarm;
    const size_t row = static_cast<size_t>(id % 100 + F.scroll);
    const auto timer = [&](const char* verb, const char* more = "") { if (row < g_timers.timers.size()) timersCommand(app, "timer", std::string(verb) + " " + std::to_string(g_timers.timers[row].id) + more); };
    const auto alarm = [&](const char* verb) { if (row < g_timers.reminders.size()) timersCommand(app, "reminder", std::string(verb) + " " + std::to_string(g_timers.reminders[row].id)); };
    if (id >= kFoView && id < kFoView + 4) { F.view = id - kFoView; F.scroll = 0; }
    else if (id == kFoGo) clkToggle(T);
    else if (id == kFoSkip) clkNext(T, std::chrono::steady_clock::now());
    else if (id == kFoReset) clkReset(T);
    else if (id >= kFoPhase && id < kFoPhase + 3) focusPhase(T, id - kFoPhase);
    else if (id >= kFoBlock && id < kFoBlock + 12 && !T.running) {
        const int minutes = (id - kFoBlock + 1) * 5;
        if (!T.isBreak) clkSetFocus(T, minutes);
        else { (clkLongBreak(T) ? T.longBreak : T.shortBreak) = minutes * 60; T.left = minutes * 60; clkKeep(T); }
    }
    else if (id >= kFoPreset && id < kFoPreset + 8) { timersCommand(app, "timer", "add " + std::to_string(kFoPresets[id - kFoPreset]) + "m"); F.scroll = static_cast<int>(g_timers.timers.size()); }
    else if (id == kFoTimerGo) focusAddTimer(app);
    else if (id == kFoSwGo) timersCommand(app, "stopwatch", g_timers.swRunning ? "pause" : "start");
    else if (id == kFoSwLap) { timersCommand(app, "stopwatch", "lap"); F.scroll = 0; }
    else if (id == kFoSwReset) timersCommand(app, "stopwatch", "reset");
    else if (id >= kFoHourUp && id <= kFoMinuteDown) { const int i = id - kFoHourUp; focusTurn(kFoHour + i / 2, (i % 2 ? -1 : 1) * (i / 2 ? 5 : 1)); }
    else if (id == kFoAlarmGo) focusAddAlarm(app);
    else if (id >= kFoDay && id < kFoDay + 7) F.days ^= 1 << (id - kFoDay);
    else if (id >= kFoAlarmDrop) alarm("remove");
    else if (id >= kFoAlarmOn) alarm("toggle");
    else if (id >= kFoDrop) { if (row < g_timers.timers.size() && g_timers.timers[row].done) alarmStop(); timer("remove"); }
    else if (id >= kFoMore) timer("extend", " 1m");
    else if (id >= kFoPause && row < g_timers.timers.size()) {
        const TimerItem& t = g_timers.timers[row];
        if (t.done) alarmStop();
        timer(t.done ? "reset" : t.running ? "pause" : "resume");
    }
}
bool dashFocusScroll(App&, int id, int dir) {
    if (id >= kFoHourUp && id <= kFoMinuteDown) id = kFoHour + (id - kFoHourUp) / 2;
    if (id == kFoHour || id == kFoMinute) focusTurn(id, -dir);
    else if (g_focus.view > 0) g_focus.scroll = std::clamp(g_focus.scroll + dir, 0, std::max(0, g_focus.rows - g_focus.fits));
    else return false;
    return true;
}
bool dashFocusKey(App& app, uint32_t key) {
    FocusTab& F = g_focus;
    if (F.timer.focus) { const bool took = dashFieldKey(app, F.timer, key); if (F.timer.entered) { F.timer.entered = false; focusAddTimer(app); } return took; }
    if (F.alarm.focus) { const bool took = dashFieldKey(app, F.alarm, key); if (F.alarm.entered) { F.alarm.entered = false; focusAddAlarm(app); } return took; }
    if (key == KEY_SPACE && F.view == 0) { clkToggle(app.timer); return true; }
    if (key == KEY_SPACE && F.view == 2) { timersCommand(app, "stopwatch", g_timers.swRunning ? "pause" : "start"); return true; }
    return false;
}
void dashFocusShow(App&, bool on) { if (!on) g_focus.timer.focus = g_focus.alarm.focus = false; }
const DashTab kDashFocus{"focus", "stopwatch", "Focus", 828, 376, dashFocusPaint, dashFocusClick, nullptr, dashFocusScroll, dashFocusKey, dashFocusTick, dashFocusShow};
