// The Timers desktop widget: the pomodoro (of the clock popup), the stopwatch and a countdown (the timer that ends first), as end4-pC shows them.
constexpr int kTwToggle = 1, kTwReset = 11, kTwAdd1 = 21, kTwAdd5 = 22;  // (toggle and reset: + the card, 0 to 2)

struct TimersWCard {
    std::string value, label;
    const char* icon; const char* shape; const char* role;
    bool running = false, used = false;  // used: there is something to reset
    int nextMs = -1;                     // until the shown time changes
};

TimerItem* timersWCurrent() {
    TimerItem* best = nullptr;
    for (TimerItem& t : g_timers.timers)
        if (!best || (t.running ? !best->running || t.endAt < best->endAt : !best->running)) best = &t;
    return best;
}

std::array<TimersWCard, 3> timersWCards(App& app) {
    const auto down = [](TimersWCard& c, double left) { c.value = clockText(std::ceil(left - 0.001)); if (c.running) c.nextMs = static_cast<int>((left - std::floor(left)) * 1000) + 5; };
    const ClockTimer& P = app.timer;
    TimersWCard pomodoro{"", !P.isBreak && !P.task.empty() ? P.task : i18n::tr(clkLongBreak(P) ? "Long break" : P.isBreak ? "Break" : "Focus"), P.isBreak ? "cup-hot" : "eye", "Flower", "tertiary", P.running, P.running || P.isBreak || P.cycle > 0 || P.left < P.focus};
    down(pomodoro, clkLeft(P, std::chrono::steady_clock::now()));
    const double elapsed = swElapsed(g_timers);
    TimersWCard stopwatch{clockText(elapsed), i18n::tr("Stopwatch"), "stopwatch", "Sunny", "secondary", g_timers.swRunning, elapsed > 0};
    if (stopwatch.running) stopwatch.nextMs = static_cast<int>((1 - (elapsed - std::floor(elapsed))) * 1000) + 5;
    const TimerItem* t = timersWCurrent();
    TimersWCard countdown{"", t && !t->label.empty() ? t->label : i18n::tr("Countdown"), "hourglass", "Bun", "primary", t && t->running, t != nullptr};
    down(countdown, t ? timerLeft(*t) : 0);
    return {pomodoro, stopwatch, countdown};
}

void timersWPaint(App& app, DeskWidget& d, cairo_t* cr, int W, int H) {
    roundedRect(cr, 0, 0, W, H, d.radius);
    setSource(cr, app.color("surface_container"));
    cairo_fill(cr);
    const double pad = 10, gap = 8;
    const int n = std::clamp(static_cast<int>((std::max(W, H) - 2 * pad + gap) / 108), 1, 3);  // (a small widget shows the first ones)
    int cols = n, rows = 1;
    if (W < H) std::swap(cols, rows);
    const double tw = (W - 2 * pad - (cols - 1) * gap) / cols, th = (H - 2 * pad - (rows - 1) * gap) / rows;
    PangoLayout* L = pango_cairo_create_layout(cr);
    const auto cards = timersWCards(app);
    for (int i = 0; i < n; i++) {
        const TimersWCard& c = cards[i];
        const std::string role = c.role;
        const Color ink = app.color(("on_" + role + "_container").c_str()), accent = app.color(c.role), onAccent = app.color(("on_" + role).c_str());
        const double x = pad + (i % cols) * (tw + gap), y = pad + (i / cols) * (th + gap), p = 12;
        roundedRect(cr, x, y, tw, th, 24);
        setSource(cr, app.color((role + "_container").c_str()));
        cairo_fill(cr);

        const double b = std::clamp(th * 0.3, 32.0, 52.0), bx = x + tw - p - b, by = y + p;
        shapePath(cr, c.shape, bx, by, b);
        setSource(cr, accent, d.hover == kTwToggle + i ? 0.85 : 1.0);
        cairo_fill(cr);
        const int ic = static_cast<int>(b * 0.5);
        drawIcon(cr, c.running ? "pause" : c.icon, bx + (b - ic) / 2, by + (b - ic) / 2, ic, onAccent, true);
        d.hits.push_back({kTwToggle + i, Rect{bx, by, b, b}});
        if (c.used) {
            roundedRect(cr, x + p, by, 26, 26, 13);
            setSource(cr, ink, d.hover == kTwReset + i ? 0.24 : 0.12);
            cairo_fill(cr);
            drawIcon(cr, "restart", x + p + 6, by + 6, 14, ink);
            d.hits.push_back({kTwReset + i, Rect{x + p, by, 26, 26}});
        }

        double bottom = y + th - p;
        if (i == 2) {
            const double w = (tw - 2 * p - 6) / 2, h = 24;
            for (int k = 0; k < 2; k++) {
                const Rect r{x + p + k * (w + 6), bottom - h, w, h};
                roundedRect(cr, r.x, r.y, r.w, r.h, h / 2);
                setSource(cr, ink, d.hover == kTwAdd1 + k ? 0.24 : 0.12);
                cairo_fill(cr);
                clkText(cr, L, k ? "+5m" : "+1m", 11, true, r.x, r.y + h / 2, ink, 1, r.w, 1);
                d.hits.push_back({kTwAdd1 + k, r});
            }
            bottom -= h + 4;
        }
        clkText(cr, L, c.label, 12, false, x + p, bottom - 8, ink, 0.7, tw - 2 * p);
        // the time as big as it fits: left of the round button when it reaches up to it
        const double most = std::clamp(th * 0.24, 18.0, 40.0), room = bottom - 18 - most * 1.2 < by + b ? tw - 2 * p - b - 4 : tw - 2 * p;
        const double px = std::min(most, most * room / std::max(1, clkTextWidth(L, c.value, most, true)));
        clkText(cr, L, c.value, px, true, x + p, bottom - 18 - px * 0.6, ink);
    }
    g_object_unref(L);
}

void timersWClick(App& app, DeskWidget& d, int id) {
    const TimerItem* t = timersWCurrent();
    const std::string tid = t ? " " + std::to_string(t->id) : "";
    if (id == kTwToggle) clkToggle(app.timer);
    else if (id == kTwReset) clkReset(app.timer);
    else if (id == kTwToggle + 1) timersCommand(app, "stopwatch", g_timers.swRunning ? "pause" : "start");
    else if (id == kTwReset + 1) timersCommand(app, "stopwatch", "reset");
    else if (id == kTwToggle + 2 && t) timersCommand(app, "timer", (t->running ? "pause" : t->done ? "reset" : "resume") + tid);
    else if (id == kTwReset + 2 && t) timersCommand(app, "timer", "remove" + tid);
    else if (id == kTwAdd1 || id == kTwAdd5) {
        const std::string more = id == kTwAdd1 ? " 1m" : " 5m";
        if (t) timersCommand(app, "timer", "extend" + tid + more);
        else timersCommand(app, "timer", "pause " + timersCommand(app, "timer", "add" + more));  // (it waits for the button, so more can be added)
    }
    deskDraw(app, d);
}

int timersWCursor(const DeskWidget&, int id) { return id > 0 && id <= kTwAdd5 ? WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_POINTER : WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_DEFAULT; }

void timersWTick(App& app, std::chrono::steady_clock::time_point, int& timeoutMs) {
    DeskWidget& d = app.timersW;
    if (!d.open() || !d.configured) return;
    static std::string shown;
    std::string key;
    for (const TimersWCard& c : timersWCards(app)) {
        key += c.value + c.label + (c.running ? "|r" : "|") + (c.used ? "u|" : "|");
        if (c.nextMs >= 0) timeoutMs = timeoutMs < 0 ? c.nextMs : std::min(timeoutMs, c.nextMs);
    }
    if (key == shown) return;
    shown = key;
    deskDraw(app, d);
}

void timersWInit(DeskWidget& X) {
    X.name = "timercards";  // (timers.txt is the file of the timers themselves)
    X.minW = 130; X.maxW = 700;
    X.minH = 130; X.maxH = 700;
    X.w = 420; X.h = 140;
    X.radius = 32;
    X.paint = timersWPaint;
    X.click = timersWClick;
    X.cursor = timersWCursor;
}
