// The closed island: the line of the song that is sung, eyes that blink, and a ring for each timer, the stopwatch and a recording that runs.
// (Painted by islandPaint, 06_desktop_entries.inc; the light at its edge follows the visualizer and needs no clock of its own.)
int notchLineAt(const std::vector<LyricLine>& lines, double at) {  // -1: before the first one
    int i = -1;
    while (i + 1 < static_cast<int>(lines.size()) && lines[static_cast<size_t>(i) + 1].time <= at) i++;
    return i;
}
std::vector<NotchRing> notchRings(const App& app) {
    std::vector<NotchRing> out;
    if (app.recording && !islandShowsRec(app)) out.push_back({"", "error", 1});
    if (const ClockTimer& P = app.timer; P.running) {
        const double all = !P.isBreak ? P.focus : clkLongBreak(P) ? P.longBreak : P.shortBreak;
        out.push_back({P.isBreak ? "cup-hot" : "eye", "tertiary", clkLeft(P, std::chrono::steady_clock::now()) / std::max(1.0, all)});
    }
    if (const TimerItem* t = timersWCurrent(); t && t->running) out.push_back({"hourglass", "primary", timerLeft(*t) / std::max(1.0, t->total)});
    if (g_timers.swRunning) out.push_back({"stopwatch", "secondary", std::fmod(swElapsed(g_timers), 60) / 60});
    for (NotchRing& r : out) r.part = std::ceil(r.part * 64) / 64;  // (a step is one pixel of the ring: no drawing in between)
    return out;
}
// Milliseconds until it wants to be asked again, -1: nothing goes on.
int notchTick(App& app, std::chrono::steady_clock::time_point now) {
    Notch& N = g_notch;
    static std::vector<LyricLine> lines;
    static std::string track, state;
    static uint64_t seen = ~0ull;
    static std::chrono::steady_clock::time_point last{}, blinkAt{};
    static std::minstd_rand dice{std::random_device{}()};
    if (!islandActive(app) || !anyBarSeen(app)) return -1;
    int next = -1;
    const auto in = [&](double seconds) { const int ms = std::max(1, static_cast<int>(std::ceil(seconds * 1000))); next = next < 0 ? ms : std::min(next, ms); };
    bool redraw = false;

    static bool playing = false;
    if (std::exchange(playing, app.musicStatus == "Playing") != (app.musicStatus == "Playing")) g_dm.nextPoll = {};  // (it was paused: where is it now?)
    std::string line;
    const int words = app.cfg.islandLyrics;
    if (words >= 2 && islandShowsMusic(app) && !islandShowsRec(app) && !app.musicTitle.empty()) line = app.musicTitle + (app.musicArtist.empty() ? "" : " – " + app.musicArtist);
    if (words == 1 && app.musicStatus == "Playing" && islandShowsMusic(app) && !islandShowsRec(app) && !app.musicTitle.empty()) {
        const std::string key = app.musicTitle + "\x1f" + app.musicArtist;
        dashPlayerPoll(app, lines.empty() ? 3600000 : 4000);  // (only a song with lyrics is asked again and again)
        if (!g_dm.poll.valid() && !app.media.status.empty()) {  // (after the answer: it has the length)
            lyricsSvcEnsure(app.musicTitle, app.musicArtist, app.media.length, app.cfg.lyricsProvider);
            track = key;
        }
        if (seen != lyricsSvcVersion()) {
            lyricsSvcGet(lines, state, &seen);
            if (!lines.empty()) g_dm.nextPoll = {};
        }
        if (g_dm.poll.valid()) in(0.1);
        else if (!lines.empty()) in(std::max(0.05, std::chrono::duration<double>(g_dm.nextPoll - now).count()));
        if (track == key && !lines.empty() && app.media.status == "Playing") {
            const double at = mediaPositionNow(app.media) + 0.15;
            const int i = notchLineAt(lines, at);
            if (i >= 0) line = lines[static_cast<size_t>(i)].text.empty() ? "♪" : lines[static_cast<size_t>(i)].text;
            if (i + 1 < static_cast<int>(lines.size())) in(std::max(0.02, lines[static_cast<size_t>(i) + 1].time - at));
        }
    }
    static double wide = 0;  // the room the line asks for
    static int shown = 0;
    static std::chrono::steady_clock::time_point runAt{};
    if (line != N.line || words != shown) {
        if (line != N.line) {
            N.old = std::exchange(N.line, line);
            N.turn = g_animEnabled ? 0 : 1;
        }
        shown = words;
        wide = N.run = N.off = 0;
        runAt = now;
        if (!line.empty()) {
            cairo_surface_t* s = cairo_image_surface_create(CAIRO_FORMAT_A8, 1, 1);
            cairo_t* cr = mkcr(s);
            PangoLayout* L = notchLayout(cr, line, notchLineMax(app));
            int w = 0;
            pango_layout_get_pixel_size(L, &w, nullptr);
            wide = std::max(0.0, w + 2 * kNotchLinePad + 2 - kIslandGap);
            if (words == 3 && g_animEnabled && pango_layout_is_ellipsized(L)) {
                pango_layout_set_width(L, -1);
                pango_layout_get_pixel_size(L, &w, nullptr);
                N.run = w + 48;
            }
            g_object_unref(L);
            cairo_destroy(cr);
            cairo_surface_destroy(s);
        }
        redraw = true;
    }

    if (N.run > 0 && !playing) runAt = now, redraw |= std::exchange(N.off, 0) != 0;  // (paused: back at its start)
    else if (N.run > 0) {  // a pixel at a time, 30 a second, with a rest at the start
        constexpr double kRest = 2, kSpeed = 30;
        const double t = std::fmod(std::chrono::duration<double>(now - runAt).count(), kRest + N.run / kSpeed);
        const double off = std::floor(std::max(0.0, t - kRest) * kSpeed);
        redraw |= std::exchange(N.off, off) != off;
        in(t < kRest ? kRest - t : 1 / kSpeed);
    }

    auto rings = notchRings(app);
    const double ringsTo = rings.empty() ? 0 : static_cast<double>(rings.size()) * (kNotchRing + kNotchRingGap) + 2;
    if (!rings.empty()) in(1);
    if ((!rings.empty() || N.ringsW < 1) && !std::equal(rings.begin(), rings.end(), N.rings.begin(), N.rings.end(), [](const NotchRing& x, const NotchRing& y) { return x.icon == y.icon && x.part == y.part; })) {
        N.rings = std::move(rings);  // (the last ones stay until their place has closed)
        redraw = true;
    }

    const double dt = last == std::chrono::steady_clock::time_point{} ? 0.016 : std::min(0.05, std::chrono::duration<double>(now - last).count());
    last = {};
    const auto slide = [&](double& w, double& v, double to) {  // (the spring is made for 0..1)
        if (w == to && v == 0) return;
        double x = w / 100;
        islandSpring(x, v, to / 100, dt);
        w = std::max(0.0, x * 100);
        if (x == to / 100) w = to;
        last = now;
    };
    slide(N.lineW, N.lineV, wide);
    slide(N.ringsW, N.ringsV, ringsTo);
    if (N.turn < 1) { N.turn = std::min(1.0, N.turn + dt / 0.24); last = now; }

    if (g_animEnabled && app.islandMusicT < 0.5 && g_islandRecT < 0.5 && !app.ic.open()) {
        const int step = static_cast<int>(std::floor(std::chrono::duration<double>(now - blinkAt).count() / 0.05));  // (few steps: each one draws the whole bar)
        if (step >= 3) blinkAt = now + std::chrono::milliseconds(3500 + dice() % 4500);
        const double open = step < 0 || step >= 3 ? 1 : step == 1 ? 0 : 0.45;
        if (step == 1 && N.open != 0) N.look = (static_cast<int>(dice() % 3) - 1) * 4.0;  // (they look somewhere else when they open)
        if (open != N.open) { N.open = open; redraw = true; }
        in(now < blinkAt ? std::chrono::duration<double>(blinkAt - now).count() : 0.05 * (step + 1) - std::chrono::duration<double>(now - blinkAt).count());
    } else if (N.open != 1) { N.open = 1; redraw = true; }

    if (last == now) { redraw = true; in(0.016); }
    if (redraw) for (auto& bar : app.bars) if (hasSlot(*bar, "island")) draw(*bar);
    return next;
}
