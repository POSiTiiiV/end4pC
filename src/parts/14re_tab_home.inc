// Dashboard > Home: widgets on a grid the user arranges, in two layouts (src/dashgrid.h has the grid and the file, which is dashboard-home.txt in the
// state folder). The pencil starts the edit mode: the grid shrinks, each widget can be dragged or removed, and a tray shows the ones to add.
void dashSelect(App& app, const std::string& id, int dir);
void dashPlayerPoll(App& app, int everyMs);  // (14re_tab_media.inc)
void dashPlayPause(App& app);

constexpr double kHomeW = 824, kHomeH = 392, kHomeTop = 48, kHomeCellW = 96, kHomeCellH = 80, kHomeGap = 8, kHomeTrayW = 184, kHomeTrayRow = 44;
constexpr double kHomeK = (kHomeW - kHomeTrayW - 16) / kHomeW;  // the grid of the edit mode
enum HomeId { HomeEdit = 1, HomeDaily, HomeWork, HomeReset, HomePrev, HomePlay, HomeNext, HomeTimerGo, HomeMore, HomeLess, HomeGoal, HomeNote, HomeNoteSave, HomeVol, HomeBright,
              HomeToggle = 30, HomeApp = 40, HomeTask = 50, HomeOpen = 100, HomeDrag = 130, HomeRemove = 160, HomeAdd = 190 };  // (the last ones: + the kind of the widget)

struct DashHome {
    dashgrid::Home H;
    bool loaded = false, edit = false;
    DashField note;
    std::chrono::steady_clock::time_point savedAt{}, nextStatus{}, last{};
    WeatherData wx;
    std::vector<DockItem> apps;
    std::map<int, std::pair<double, double>> at;  // where a widget is drawn, in cells: it glides to its place
    dashgrid::Layout preview;                     // the layout as it would be if the dragged widget was dropped now
    int drag = -1, cellX = -1, cellY = -1;
    double grabX = 0, grabY = 0, dragX = 0, dragY = 0, trayY = 0, level = -1;
    bool dropOk = false, moving = false;
    int sec = -1;
    std::string timer;
};
DashHome g_home;

std::string homeFile() { return stateDir() + "/dashboard-home.txt"; }
void homeSave() {
    std::error_code ec;
    std::filesystem::create_directories(stateDir(), ec);
    std::ofstream out(homeFile() + ".tmp", std::ios::trunc);
    out << dashgrid::format(g_home.H);
    out.close();
    if (out) std::filesystem::rename(homeFile() + ".tmp", homeFile(), ec);
}
dashgrid::Layout& homeLayout() { return g_home.H.layout[g_home.H.active]; }
std::string homeToday() { const std::tm t = clkLocalTm(); char b[16]; std::strftime(b, sizeof b, "%Y-%m-%d", &t); return b; }
int homeDrunk() { return g_home.H.day == homeToday() ? g_home.H.ml : 0; }

// A line of text that ends in "…" where its box ends.
void homeText(const DashCtx& X, const std::string& s, double px, bool bold, double x, double cy, const Color& c, double alpha, double w, int align = 0) {
    pango_layout_set_ellipsize(X.L, PANGO_ELLIPSIZE_END);
    pango_layout_set_width(X.L, static_cast<int>(w * PANGO_SCALE));
    pango_layout_set_single_paragraph_mode(X.L, TRUE);
    clkText(X.cr, X.L, s, px, bold, x, cy, c, alpha, w, align);
    pango_layout_set_single_paragraph_mode(X.L, FALSE);
    pango_layout_set_width(X.L, -1);
    pango_layout_set_ellipsize(X.L, PANGO_ELLIPSIZE_NONE);
}
void homeFill(cairo_t* cr, double x, double y, double w, double h, double r, const Color& c, double a = 1) {
    roundedRect(cr, x, y, w, h, std::min({r, w / 2, h / 2}));
    setSource(cr, c, a);
    cairo_fill(cr);
}
Color homeSoft(const App& app) { return mixColor(app.color("primary"), app.color("surface_container_high"), 0.09); }  // (as X.card has it: a black theme would swallow the plain one)
// A filled button with an icon: rounder at rest, squarer while it is pressed.
void homeButton(const DashCtx& X, int id, const char* icon, double x, double y, double w, double h, int px, const Color& bg, const Color& ink, double r = 99) {
    X.hit(id, x, y, w, h);
    homeFill(X.cr, x, y, w, h, X.down(id) ? 12 : r, bg);
    if (X.hot(id)) homeFill(X.cr, x, y, w, h, X.down(id) ? 12 : r, ink, X.down(id) ? 0.16 : 0.08);
    if (*icon == '+' || *icon == '-') {
        const double cx = x + w / 2, cy = y + h / 2, a = px / 2.0 - 1;
        cairo_set_line_width(X.cr, 2.4);
        cairo_set_line_cap(X.cr, CAIRO_LINE_CAP_ROUND);
        cairo_move_to(X.cr, cx - a, cy); cairo_line_to(X.cr, cx + a, cy);
        if (*icon == '+') { cairo_move_to(X.cr, cx, cy - a); cairo_line_to(X.cr, cx, cy + a); }
        setSource(X.cr, ink);
        cairo_stroke(X.cr);
    } else if (*icon) drawIcon(X.cr, icon, x + (w - px) / 2, y + (h - px) / 2, px, ink, true);
}
void homeCover(const DashCtx& X, cairo_surface_t* cover, double x, double y, double size) {
    cairo_save(X.cr);
    cairo_translate(X.cr, x, y);
    cairo_scale(X.cr, size / cairo_image_surface_get_width(cover), size / cairo_image_surface_get_width(cover));
    cairo_set_source_surface(X.cr, cover, 0, 0);
    cairo_pattern_set_filter(cairo_get_source(X.cr), CAIRO_FILTER_GOOD);
    cairo_paint(X.cr);
    cairo_restore(X.cr);
}
void homeRing(const DashCtx& X, double cx, double cy, double r, double lw, double f, const Color& c, const Color& track) {
    cairo_set_line_width(X.cr, lw);
    cairo_set_line_cap(X.cr, CAIRO_LINE_CAP_ROUND);
    f = std::clamp(f, 0.0, 1.0);
    const double a0 = -M_PI / 2, a1 = a0 + 2 * M_PI * f, gap = 1.7 * lw / r;
    if (2 * M_PI * (1 - f) > 2 * gap) { cairo_new_path(X.cr); cairo_arc(X.cr, cx, cy, r, f > 0.005 ? a1 + gap : a0, f > 0.005 ? a0 + 2 * M_PI - gap : a0 + 2 * M_PI); setSource(X.cr, track); cairo_stroke(X.cr); }
    if (f > 0.005) { cairo_new_path(X.cr); cairo_arc(X.cr, cx, cy, r, a0, a1); setSource(X.cr, c); cairo_stroke(X.cr); }
}

void homeMusic(DashCtx& X, double w, double) {
    App& app = X.app;
    const Color ink = app.color("on_secondary_container");
    const bool have = !app.musicStatus.empty(), playing = app.musicStatus == "Playing";
    refreshMediaCoverIfNeeded(app);
    cairo_save(X.cr);
    if (have && app.media.cover) { roundedRect(X.cr, 16, 16, 80, 80, 20); cairo_clip(X.cr); homeCover(X, app.media.cover, 16, 16, 80); }
    else {
        shapePath(X.cr, "Cookie9Sided", 14, 14, 84);
        setSource(X.cr, app.color("secondary"));
        cairo_fill(X.cr);
        drawIcon(X.cr, "music-note", 38, 38, 36, app.color("on_secondary"), true);
    }
    cairo_restore(X.cr);
    const double tx = 112, tw = w - tx - 16;
    homeText(X, have ? cleanMusicTitle(app.musicTitle) : i18n::tr("Nothing playing"), 16, true, tx, 34, ink, 1, tw);
    homeText(X, have ? app.musicArtist : i18n::tr("Play something"), 13, false, tx, 56, ink, 0.75, tw);
    const MediaPanel& M = app.media;
    if (have && M.length > 0) {
        const double f = std::clamp(mediaPositionNow(M) / M.length, 0.0, 1.0), px = tx + f * tw;
        setSource(X.cr, ink, 0.2);
        if (px + 8 < tx + tw) wavyLine(X.cr, px + 6, tx + tw, 82, 4, 0, 1, tw, 0);
        setSource(X.cr, app.color("secondary"));
        wavyLine(X.cr, tx, std::max(px, tx + 4.5), 82, 4, playing ? 0.7 : 0, 7, tw, 0);
    }
    const Color soft = mixColor(app.color("secondary_container"), ink, 0.88);
    homeButton(X, HomePrev, "skip-previous", 16, 112, 60, 40, 20, soft, ink);
    homeButton(X, HomePlay, playing ? "pause" : "play", 84, 112, w - 168, 40, 22, app.color("secondary"), app.color("on_secondary"), playing ? 14 : 99);
    homeButton(X, HomeNext, "skip-next", w - 76, 112, 60, 40, 20, soft, ink);
}
void homeDate(DashCtx& X, double w, double) {
    App& app = X.app;
    const std::tm now = clkLocalTm();
    X.text(std::to_string(now.tm_mday), 34, true, 16, 32, "primary");
    const double dx = 24 + clkTextWidth(X.L, std::to_string(now.tm_mday), 34, true);
    homeText(X, clkFormat("%A", now), 15, true, dx, 23, app.color("on_surface"), 1, w - dx - 16);
    homeText(X, clkFormat("%B %Y", now), 12, false, dx, 41, app.color("on_surface_variant"), 1, w - dx - 16);
    const double cw = (w - 24) / 7;
    for (int i = 0; i < 7; i++) {
        std::tm d = now;
        d.tm_mday += i;
        d.tm_hour = 12;
        std::mktime(&d);
        const double x = 12 + i * cw;
        if (i == 0) homeFill(X.cr, x + 2, 58, cw - 4, 52, 16, app.color("primary"));
        const char* role = i == 0 ? "on_primary" : d.tm_wday == 0 || d.tm_wday == 6 ? "tertiary" : "on_surface";
        X.text(clkFirstGlyph(clkFormat("%a", d)), 11, false, x, 72, role, 0.8, cw, 1);
        X.text(std::to_string(d.tm_mday), 15, true, x, 93, role, 1, cw, 1);
    }
    std::string next;
    for (const TodoItem& t : app.todo.items) if (!t.done) { next = t.text; break; }
    homeFill(X.cr, 12, 120, w - 24, 36, 18, app.color("secondary_container"));
    drawIcon(X.cr, next.empty() ? "check-circle" : "checklist", 24, 129, 18, app.color("on_secondary_container"), true);
    homeText(X, next.empty() ? i18n::tr("Nothing to do") : next, 13, true, 50, 138, app.color("on_secondary_container"), 1, w - 24 - 50);
}
void homeWeather(DashCtx& X, double w, double h) {
    App& app = X.app;
    const WeatherData& wx = g_home.wx;
    const Color ink = app.color("on_primary_container");
    std::string label = i18n::tr("Loading…"), icon = "cloud-sun";
    if (wx.ok) weatherDescribe(wx.code, wx.day, label, icon);
    cairo_save(X.cr);
    roundedRect(X.cr, 0, 0, w, h, 22);
    cairo_clip(X.cr);
    shapePath(X.cr, "Cookie12Sided", w - 100, -20, 124);
    setSource(X.cr, app.color("primary"), 0.22);
    cairo_fill(X.cr);
    cairo_restore(X.cr);
    drawIcon(X.cr, icon, w - 70, 16, 52, ink, true);
    X.text(wx.ok ? clkDeg(wx.temp) : "–", 46, true, 16, 52, "on_primary_container");
    homeText(X, i18n::tr(label.c_str()), 15, true, 16, 100, ink, 1, w - 32);
    if (!wx.ok) return;
    homeText(X, "↑ " + clkDeg(wx.hi) + "   ↓ " + clkDeg(wx.lo), 13, false, 16, 122, ink, 0.8, w - 32);
    homeText(X, wx.city, 12, false, 16, 144, ink, 0.7, w - 32);
}
void homeTasks(DashCtx& X, double w, double h) {
    App& app = X.app;
    const auto& items = app.todo.items;
    const int left = todoPending(app.todo);
    X.text(i18n::tr("Tasks"), 15, true, 16, 24, "on_surface");
    if (left) { homeFill(X.cr, w - 48, 13, 32, 22, 11, app.color("primary")); X.text(std::to_string(left), 12, true, w - 48, 24, "on_primary", 1, 32, 1); }
    if (items.empty() || !left) {
        shapePath(X.cr, "Cookie9Sided", w / 2 - 30, 48, 60);
        setSource(X.cr, app.color("tertiary_container"));
        cairo_fill(X.cr);
        drawIcon(X.cr, "check-read", w / 2 - 14, 64, 28, app.color("on_tertiary_container"), true);
        homeText(X, i18n::tr("All done"), 13, false, 12, 128, app.color("on_surface_variant"), 1, w - 24, 1);
        return;
    }
    double y = 40;
    for (int pass = 0; pass < 2; pass++)
        for (size_t i = 0; i < items.size() && i < 50 && y + 30 <= h - 6; i++) {  // (what is left first)
            if (items[i].done != (pass == 1)) continue;
            const int id = HomeTask + static_cast<int>(i);
            X.hit(id, 8, y, w - 16, 30);
            if (X.hot(id)) homeFill(X.cr, 8, y, w - 16, 30, 15, app.color("on_surface"), X.down(id) ? 0.12 : 0.07);
            const bool on = items[i].done;
            if (on) drawIcon(X.cr, "check-circle", 14, y + 5, 20, app.color("primary"), true);
            else { cairo_new_path(X.cr); cairo_arc(X.cr, 24, y + 15, 7.5, 0, 2 * M_PI); cairo_set_line_width(X.cr, 2); setSource(X.cr, app.color(X.hot(id) ? "primary" : "on_surface_variant")); cairo_stroke(X.cr); }
            homeText(X, items[i].text, 13, false, 42, y + 15, app.color("on_surface"), on ? 0.5 : 1, w - 42 - 16);
            y += 30;
        }
}
void homeRings(DashCtx& X, double w, double h) {
    const auto& R = X.app.res;
    const struct { const char *name, *icon, *role; double f; } rings[3] = {{"CPU", "cpu", "primary", R.cpu}, {"RAM", "server-square", "tertiary", R.ram},
        {R.gpu.present ? "GPU" : "Disk", R.gpu.present ? "display" : "ssd-round", "secondary", R.gpu.present ? std::max(0.0, R.gpu.usage) : R.disk}};
    const double cw = (w - 16) / 3;
    for (int i = 0; i < 3; i++) {
        const double x = 12 + i * cw;
        const Color c = X.app.color(rings[i].f >= 0.9 ? "error" : rings[i].role);
        homeRing(X, x + 24, h / 2, 21, 5, rings[i].f, c, X.app.color("surface_container_highest"));
        drawIcon(X.cr, rings[i].icon, x + 15, h / 2 - 9, 18, c, true);
        X.text(std::to_string(static_cast<int>(std::lround(rings[i].f * 100))) + "%", 14, true, x + 53, h / 2 - 8, "on_surface");
        X.text(rings[i].name, 11, false, x + 53, h / 2 + 10, "on_surface_variant");
    }
}
void homeAi(DashCtx& X, double w, double h) {
    App& app = X.app;
    const Color ink = app.color("on_tertiary_container");
    if (!app.barAi[0].seen && !app.claudeWeekly.seen) {
        drawIcon(X.cr, "claude", 16, h / 2 - 14, 28, ink, true);
        homeText(X, i18n::tr("No AI usage yet"), 13, true, 54, h / 2, ink, 0.9, w - 66);
        return;
    }
    const App::BarAi* rows[2] = {&app.barAi[0], &app.claudeWeekly};
    for (int i = 0; i < 2; i++) {
        const double cy = 27 + i * 26, f = std::clamp(rows[i]->pct, 0.0, 1.0), bx = 62, bw = w - bx - 54;
        homeText(X, i ? i18n::tr("Week") : "5 h", 12, true, 16, cy, ink, 0.8, 42);
        homeFill(X.cr, bx, cy - 5, bw, 10, 5, ink, 0.16);
        if (f > 0) homeFill(X.cr, bx, cy - 5, std::max(10.0, bw * f), 10, 5, app.color(f >= 0.9 ? "error" : "tertiary"));
        X.text(std::to_string(static_cast<int>(std::lround(f * 100))) + "%", 13, true, w - 52, cy, "on_tertiary_container", 1, 38, 2);
    }
}
// The countdown that ends first (one paused half way too, unless the pomodoro runs), or nothing: the pomodoro has the place.
const TimerItem* homeCountdown(const App& app) {
    const TimerItem* t = timersWCurrent();
    return t && (t->running || (!t->done && t->remaining < t->total && !app.timer.running)) ? t : nullptr;
}
void homeTimer(DashCtx& X, double w, double h) {
    App& app = X.app;
    const TimerItem* t = homeCountdown(app);
    const TimersWCard c = timersWCards(app)[t ? 2 : 0];
    const Color ink = app.color("on_primary_container");
    X.text(c.value, 30, true, 16, 31, "on_primary_container");
    homeText(X, c.label, 12, false, 16, 58, ink, 0.75, w - 84);
    homeButton(X, HomeTimerGo, c.running ? "pause" : "play", w - 64, (h - 48) / 2, 48, 48, 22, app.color("primary"), app.color("on_primary"), c.running ? 16 : 24);
}
struct HomeSwitch { const char* icon; bool on, there; };
std::array<HomeSwitch, 5> homeSwitches(const App& app) {
    const ControlCenter& C = app.cc;
    const auto radio = [&](bool wifi) { const CcRadioJobs& j = wifi ? app.wifiJobs : app.btJobs; return j.power.valid() ? j.wantOn : ccPowerState(C, wifi) == "on"; };
    return {{{"wi-fi-router", radio(true), C.stamp && ccPowerState(C, true) != "absent"}, {"bluetooth", radio(false), C.stamp && ccPowerState(C, false) != "absent"},
             {app.cfg.doNotDisturb ? "bell-off" : "bell", app.cfg.doNotDisturb != 0, true}, {"moon", C.night == "on" || C.night == "autoon" || C.night == "autooff", C.stamp && C.night != "absent"},
             {"cup-hot", app.cfg.keepAwake != 0, true}}};
}
void homeToggles(DashCtx& X, double w, double h) {
    const auto all = homeSwitches(X.app);
    const double bw = (w - 4 * kHomeGap) / 5;
    for (int i = 0; i < 5; i++) {
        const double x = i * (bw + kHomeGap);
        const HomeSwitch& s = all[static_cast<size_t>(i)];
        if (!s.on) X.card(x, 0, bw, h);
        const Color bg = s.on ? X.app.color("primary") : homeSoft(X.app), ink = X.app.color(s.on ? "on_primary" : "on_surface");
        if (s.there) { homeButton(X, HomeToggle + i, s.icon, x, 0, bw, h, 24, bg, ink, s.on ? 22 : 27); continue; }
        cairo_push_group(X.cr);
        drawIcon(X.cr, s.icon, x + (bw - 24) / 2, (h - 24) / 2, 24, ink);
        cairo_pop_group_to_source(X.cr);
        cairo_paint_with_alpha(X.cr, 0.35);
    }
}
void homeNote(DashCtx& X, double w, double) {
    const bool saved = std::chrono::steady_clock::now() - g_home.savedAt < std::chrono::seconds(2);
    drawIcon(X.cr, saved ? "check-circle" : "notes", 16, 9, 18, X.app.color("on_secondary_container"), true);
    X.text(i18n::tr(saved ? "Saved to Notes" : "Quick note"), 13, true, 42, 18, "on_secondary_container");
    const bool send = !g_home.note.text.empty();
    dashFieldPaint(X, g_home.note, HomeNote, "pen", i18n::tr("Write it down…"), 12, 34, w - 24 - (send ? 44 : 0), 36);
    if (send) homeButton(X, HomeNoteSave, "arrow-up", w - 48, 34, 36, 36, 18, X.app.color("primary"), X.app.color("on_primary"));
}
void homeWater(DashCtx& X, double w, double h) {
    App& app = X.app;
    const Color ink = app.color("on_secondary_container");
    cairo_save(X.cr);
    roundedRect(X.cr, 0, 0, w, h, 22);
    cairo_clip(X.cr);
    const double top = h - (h - 20) * std::clamp(g_home.level, 0.0, 1.0);
    if (g_home.level > 0.005)
        for (int k = 0; k < 2; k++) {  // two waves, one behind the other
            cairo_new_path(X.cr);
            cairo_move_to(X.cr, 0, h);
            for (double x = 0; x <= w; x += 4) cairo_line_to(X.cr, x, top + 4 * std::sin(x / w * 2 * M_PI + (k ? 0 : 2.4)));
            cairo_line_to(X.cr, w, h);
            cairo_close_path(X.cr);
            setSource(X.cr, app.color("primary"), k ? 0.3 : 0.18);
            cairo_fill(X.cr);
        }
    cairo_restore(X.cr);
    const int ml = homeDrunk();
    drawIcon(X.cr, ml >= g_home.H.goal ? "cup-star" : "cup-paper", (w - 22) / 2, 14, 22, ink, true);
    char b[16];
    std::snprintf(b, sizeof b, ml % 1000 ? "%.1f" : "%.0f", ml / 1000.0);
    X.text(b, 30, true, 0, 60, "on_secondary_container", 1, w, 1);
    if (X.hot(HomeGoal)) homeFill(X.cr, 14, 78, w - 28, 24, 12, ink, 0.1);
    X.hit(HomeGoal, 14, 78, w - 28, 24);
    std::snprintf(b, sizeof b, g_home.H.goal % 1000 ? "/ %.1f L" : "/ %.0f L", g_home.H.goal / 1000.0);
    X.text(b, 13, false, 0, 90, "on_secondary_container", 0.8, w, 1);
    homeButton(X, HomeLess, "-", 10, h - 48, 32, 36, 12, mixColor(app.color("secondary_container"), ink, 0.86), ink);
    homeButton(X, HomeMore, "+", 46, h - 48, w - 56, 36, 16, app.color("primary"), app.color("on_primary"));
}
void homeBattery(DashCtx& X, double w, double h) {
    App& app = X.app;
    const bool low = app.batPresent && !app.batCharging && app.batPct <= app.cfg.batteryLow;
    if (app.batPresent) {
        cairo_save(X.cr);
        roundedRect(X.cr, 0, 0, w, h, 22);
        cairo_clip(X.cr);
        cairo_rectangle(X.cr, 0, 0, w * app.batPct / 100.0, h);
        setSource(X.cr, app.color(low ? "error" : "tertiary"), 0.28);
        cairo_fill(X.cr);
        cairo_restore(X.cr);
    }
    drawIcon(X.cr, !app.batPresent ? "plug-circle" : app.batCharging ? "bolt" : "battery-half", (w - 22) / 2, 13, 22, app.color("on_tertiary_container"), true);
    X.text(app.batPresent ? std::to_string(app.batPct) + "%" : "AC", 20, true, 0, 54, "on_tertiary_container", 1, w, 1);
}
void homeSliders(DashCtx& X, double w, double) {
    App& app = X.app;
    const auto slider = [&](int id, double y, const char* icon, double f, bool on) {
        X.hit(id, 0, y, w, 36);
        const double x = 36 + std::clamp(f, 0.0, 1.0) * (w - 48);  // (the icon always has its place)
        const Color fill = app.color(on ? "primary" : "on_surface_variant");
        homeFill(X.cr, x + 7, y, w - x - 7, 36, 10, mixColor(app.color("primary"), app.color("surface_container_high"), 0.12));
        homeFill(X.cr, 0, y, x - 3, 36, 12, fill);
        homeFill(X.cr, x, y - (X.hot(id) || X.down(id) ? 0 : -3), 4, X.hot(id) || X.down(id) ? 36 : 30, 2, fill);
        drawIcon(X.cr, icon, 8, y + 8, 20, app.color(on ? "on_primary" : "surface"), true);
    };
    slider(HomeVol, 0, app.muted || app.volume == 0 ? "volume-cross" : "volume-loud", volFrac(app, app.volume), !app.muted);
    slider(HomeBright, 44, "sun", std::max(0, app.brightness) / 100.0, app.brightness >= 0);
}
void homeUser(DashCtx& X, double w, double h) {
    App& app = X.app;
    if (!app.avatarTried) loadAvatar(app);
    cairo_save(X.cr);
    shapePath(X.cr, "Cookie9Sided", 10, h / 2 - 30, 60);
    if (app.avatar) { cairo_clip(X.cr); homeCover(X, app.avatar, 10, h / 2 - 30, 60); cairo_restore(X.cr); }
    else { setSource(X.cr, app.color("primary")); cairo_fill(X.cr); cairo_restore(X.cr); drawIcon(X.cr, "user-circle", 26, h / 2 - 14, 28, app.color("on_primary"), true); }
    std::string up = islandUptime();
    up = up.substr(up.find("\u2022") + 4);  // (its own label, "Uptime", is the second line here)
    homeText(X, shownName(app), 14, true, 80, 24, app.color("on_surface"), 1, w - 92);
    homeText(X, up, 14, true, 80, 43, app.color("primary"), 1, w - 92);
    homeText(X, i18n::tr("Uptime"), 11, false, 80, 59, app.color("on_surface_variant"), 1, w - 92);
}
void homeShortcuts(DashCtx& X, double w, double h) {
    App& app = X.app;
    const size_t n = g_home.apps.size() + 2;
    const double cw = (w - 16) / static_cast<double>(std::max<size_t>(n, 5));
    for (size_t i = 0; i < n; i++) {
        const int id = HomeApp + static_cast<int>(i);
        const double x = 8 + i * cw, d = 48, bx = x + (cw - d) / 2, by = (h - d) / 2;
        X.hit(id, x, by, cw, d);
        if (i >= g_home.apps.size()) {
            homeFill(X.cr, bx + 3, by + 3, d - 6, d - 6, 14, app.color("secondary_container"));
            if (X.hot(id)) homeFill(X.cr, bx + 3, by + 3, d - 6, d - 6, 14, app.color("on_secondary_container"), 0.1);
            drawIcon(X.cr, i == g_home.apps.size() ? "home" : "download", bx + 13, by + 13, 22, app.color("on_secondary_container"), true);
            continue;
        }
        if (X.hot(id)) homeFill(X.cr, bx, by, d, d, 16, app.color("on_surface"), X.down(id) ? 0.14 : 0.08);
        if (const auto icon = dockIcon(app, g_home.apps[i].iconName)) homeCover(X, icon.get(), bx + 6, by + 6, d - 12);
        else X.text(clkFirstGlyph(g_home.apps[i].name), 20, true, bx, by + d / 2, "primary", 1, d, 1);
    }
}
// How a widget looks and what a click beside its buttons opens. (No role: it draws its own cards.)
constexpr struct { void (*paint)(DashCtx&, double, double); const char *role, *tab; } kHomeLook[dashgrid::kKinds] = {
    {homeMusic, "secondary_container", "media"}, {homeDate, "surface_container_high", "calendar"}, {homeWeather, "primary_container", "weather"},
    {homeTasks, "surface_container_high", "tasks"}, {homeRings, "surface_container_high", "system"}, {homeAi, "tertiary_container", nullptr},
    {homeTimer, "primary_container", "focus"}, {homeToggles, nullptr, nullptr}, {homeNote, "secondary_container", nullptr},
    {homeWater, "secondary_container", nullptr}, {homeBattery, "tertiary_container", nullptr}, {homeSliders, nullptr, nullptr},
    {homeUser, "surface_container_high", nullptr}, {homeShortcuts, "surface_container_high", nullptr}};

double homeKindW(int kind) { return dashgrid::kKind[kind].w * (kHomeCellW + kHomeGap) - kHomeGap; }
double homeKindH(int kind) { return dashgrid::kKind[kind].h * (kHomeCellH + kHomeGap) - kHomeGap; }
// One widget with its corner at x, y of the body, drawn at the scale k. In the edit mode it is a picture of itself: nothing in it can be clicked.
void homePaintWidget(DashCtx& X, int kind, double x, double y, double k) {
    const double w = homeKindW(kind), h = homeKindH(kind);
    const auto& look = kHomeLook[kind];
    cairo_save(X.cr);
    cairo_translate(X.cr, x, y);
    cairo_scale(X.cr, k, k);
    const size_t before = g_dash.hits.size();
    const int open = HomeOpen + kind;
    if (look.role) X.card(0, 0, w, h, look.role);
    if (look.tab && !g_home.edit) {
        X.hit(open, 0, 0, w, h);
        if (X.hot(open)) homeFill(X.cr, 0, 0, w, h, 22, X.app.color("on_surface"), X.down(open) ? 0.1 : 0.05);
    }
    look.paint(X, w, h);
    cairo_restore(X.cr);
    if (g_home.edit) { g_dash.hits.resize(before); return; }
    for (size_t i = before; i < g_dash.hits.size(); i++) { g_dash.hits[i].r.x += x; g_dash.hits[i].r.y += y; }
}
double homeTrayMax() { return std::max(0.0, (dashgrid::kKinds - static_cast<double>(homeLayout().size())) * kHomeTrayRow - (kHomeH - kHomeTop - 40)); }
void homeTray(DashCtx& X) {
    using namespace dashgrid;
    const double x = kHomeW - kHomeTrayW, y = kHomeTop, h = kHomeH - kHomeTop;
    X.card(x, y, kHomeTrayW, h, "surface_container");
    X.text(i18n::tr("Add a widget"), 13, true, x + 16, y + 20, "on_surface");
    cairo_save(X.cr);
    cairo_rectangle(X.cr, x, y + 36, kHomeTrayW, h - 40);
    cairo_clip(X.cr);
    static Layout seen;  // (looking for room is slow in a full grid: once per layout, not per frame)
    static bool rooms[kKinds], known = false;
    if (!known || seen != homeLayout()) {
        known = true;
        seen = homeLayout();
        for (int k = 0; k < kKinds; k++) rooms[k] = add(seen, k).has_value();
    }
    double ry = y + 36 - g_home.trayY;
    for (int k = 0; k < kKinds; k++) {
        if (has(homeLayout(), k)) continue;
        const Kind& K = kKind[k];
        const int id = HomeAdd + k;
        const bool room = rooms[k];
        const double top = std::max(ry, y + 36), bottom = std::min(ry + 40, y + h - 4);
        if (bottom > top) {
            if (room) X.hit(id, x + 8, top, kHomeTrayW - 16, bottom - top);
            homeFill(X.cr, x + 8, ry, kHomeTrayW - 16, 40, 20, X.app.color(room ? "secondary_container" : "surface_container_highest"), room ? 1 : 0.5);
            if (X.hot(id)) homeFill(X.cr, x + 8, ry, kHomeTrayW - 16, 40, 20, X.app.color("on_secondary_container"), 0.1);
            const Color ink = X.app.color(room ? "on_secondary_container" : "on_surface_variant");
            drawIcon(X.cr, K.icon, x + 20, ry + 11, 18, room ? ink : mixColor(ink, X.app.color("surface_container_highest"), 0.5), true);
            homeText(X, i18n::tr(K.name), 13, true, x + 46, ry + 20, ink, room ? 1 : 0.5, kHomeTrayW - 46 - 52);
            for (int cy = 0; cy < K.h; cy++) for (int cx = 0; cx < K.w; cx++)  // the space it takes
                homeFill(X.cr, x + kHomeTrayW - 48 + cx * 10, ry + 20 - K.h * 5 + 1 + cy * 10, 8, 8, 2.5, ink, room ? 0.8 : 0.4);
        }
        ry += kHomeTrayRow;
    }
    cairo_restore(X.cr);
    if (static_cast<int>(homeLayout().size()) == kKinds) homeText(X, i18n::tr("All of them are on it"), 12, false, x + 16, y + 52, X.app.color("on_surface_variant"), 1, kHomeTrayW - 32);
}
void dashHomePaint(DashCtx& X) {
    using namespace dashgrid;
    App& app = X.app;
    DashHome& S = g_home;
    const auto now = std::chrono::steady_clock::now();
    const double dt = std::min(0.05, std::chrono::duration<double>(now - S.last).count()), ease = g_animEnabled ? 1 - std::exp(-dt * 16) : 1;
    S.last = now;
    S.moving = false;
    const auto glide = [&](double& v, double to, double close) { v += (to - v) * ease; if (std::fabs(to - v) < close) v = to; else S.moving = true; };
    const double level = homeDrunk() / static_cast<double>(S.H.goal);
    if (S.level < 0) S.level = level;
    glide(S.level, level, 0.004);

    const std::tm t = clkLocalTm();
    homeText(X, S.edit ? i18n::tr("Arrange your widgets") : std::string(i18n::tr(t.tm_hour < 5 ? "Good night" : t.tm_hour < 12 ? "Good morning" : t.tm_hour < 18 ? "Good afternoon" : "Good evening")) + ", " + shownName(app),
             22, true, 4, 18, app.color("on_surface"), 1, kHomeW - 300);
    double x = kHomeW - (S.edit ? 92 : 36);
    X.hit(HomeEdit, x, 0, kHomeW - x, 36);
    homeFill(X.cr, x, 0, kHomeW - x, 36, X.down(HomeEdit) ? 12 : 18, S.edit ? app.color("primary") : homeSoft(app));
    if (X.hot(HomeEdit)) homeFill(X.cr, x, 0, kHomeW - x, 36, X.down(HomeEdit) ? 12 : 18, app.color(S.edit ? "on_primary" : "on_surface"), 0.1);
    drawIcon(X.cr, S.edit ? "check-read" : "pen", x + (S.edit ? 14 : 9), 9, 18, app.color(S.edit ? "on_primary" : "on_surface"), true);
    if (S.edit) X.text(i18n::tr("Done"), 13, true, x + 38, 18, "on_primary");
    for (int i = 1; i >= 0; i--) {
        const std::string name = i18n::tr(i ? "Work" : "Daily");
        const double w = clkTextWidth(X.L, name, 13, true) + 32;
        const int id = HomeDaily + i;
        const bool on = S.H.active == i;
        x -= w + (i ? 8 : 4);
        X.hit(id, x, 0, w, 36);
        homeFill(X.cr, x, 0, w, 36, on ? 18 : 12, on ? app.color("secondary_container") : homeSoft(app));
        if (X.hot(id)) homeFill(X.cr, x, 0, w, 36, on ? 18 : 12, app.color("on_surface"), 0.08);
        X.text(name, 13, true, x, 18, on ? "on_secondary_container" : "on_surface_variant", 1, w, 1);
    }

    const double k = S.edit ? kHomeK : 1, sx = (kHomeCellW + kHomeGap) * k, sy = (kHomeCellH + kHomeGap) * k;
    if (S.edit) {
        for (int cy = 0; cy < kRows; cy++) for (int cx = 0; cx < kCols; cx++)
            homeFill(X.cr, cx * sx, kHomeTop + cy * sy, kHomeCellW * k, kHomeCellH * k, 16, app.color("on_surface"), 0.05);
        homeTray(X);
        const double fy = kHomeTop + kRows * sy + 8, fh = kHomeH - fy, fw = kHomeW - kHomeTrayW - 16;
        drawIcon(X.cr, "cursor", 6, fy + (fh - 20) / 2, 20, app.color("on_surface_variant"));
        const double rw = clkTextWidth(X.L, i18n::tr("Reset"), 13, true) + 32;
        homeText(X, i18n::tr("Drag a widget to move it, the others make room."), 13, false, 36, fy + fh / 2, app.color("on_surface_variant"), 1, fw - rw - 48);
        X.hit(HomeReset, fw - rw, fy + (fh - 36) / 2, rw, 36);
        homeFill(X.cr, fw - rw, fy + (fh - 36) / 2, rw, 36, 18, X.hot(HomeReset) ? app.color("surface_container_highest") : homeSoft(app));
        X.text(i18n::tr("Reset"), 13, true, fw - rw, fy + fh / 2, "on_surface", 1, rw, 1);
    }
    const Layout& L = S.drag >= 0 ? S.preview : homeLayout();
    for (const Spot& s : L) {
        auto [it, fresh] = S.at.try_emplace(s.kind, s.x, s.y);
        glide(it->second.first, s.x, 0.01);
        glide(it->second.second, s.y, 0.01);
        const double wx = it->second.first * sx, wy = kHomeTop + it->second.second * sy;
        if (s.kind == S.drag) { homeFill(X.cr, s.x * sx, kHomeTop + s.y * sy, homeKindW(s.kind) * k, homeKindH(s.kind) * k, 18, app.color(S.dropOk ? "primary" : "error"), 0.3); continue; }
        homePaintWidget(X, s.kind, wx, wy, k);
        if (!S.edit) continue;
        const double w = homeKindW(s.kind) * k, h = homeKindH(s.kind) * k;
        X.hit(HomeDrag + s.kind, wx, wy, w, h);
        const int id = HomeRemove + s.kind;
        if (X.hot(HomeDrag + s.kind) || X.hot(id)) homeFill(X.cr, wx, wy, w, h, 17, app.color("on_surface"), 0.08);
        X.hit(id, wx + w - 28, wy + 2, 26, 26);
        homeFill(X.cr, wx + w - 26, wy + 4, 22, 22, 11, app.color(X.hot(id) ? "error" : "inverse_surface"));
        const Color ink = app.color(X.hot(id) ? "on_error" : "inverse_on_surface");
        cairo_set_line_width(X.cr, 2);
        cairo_set_line_cap(X.cr, CAIRO_LINE_CAP_ROUND);
        cairo_move_to(X.cr, wx + w - 19, wy + 11); cairo_rel_line_to(X.cr, 8, 8);
        cairo_move_to(X.cr, wx + w - 11, wy + 11); cairo_rel_line_to(X.cr, -8, 8);
        setSource(X.cr, ink);
        cairo_stroke(X.cr);
    }
    if (S.drag >= 0) {
        homePaintWidget(X, S.drag, S.dragX, S.dragY, k * 1.03);
        X.hit(HomeDrag + S.drag, S.dragX, S.dragY, homeKindW(S.drag) * k, homeKindH(S.drag) * k);
    }
    if (S.moving && g_dash.pollMs != 16) g_dash.nextAt = {};
    g_dash.pollMs = S.moving ? 16 : 100;
}

void homeNoteSaved(App&) {
    std::string text = trimmed(g_home.note.text);
    if (text.empty()) return;
    const std::string dir = configDir() + "/notes";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    const std::time_t t = std::time(nullptr);
    std::tm tm{};
    gmtime_r(&t, &tm);
    char b[32];
    std::strftime(b, sizeof b, "%Y%m%d-%H%M%S", &tm);  // (the name Notes gives its files: src/tools/notes_store.inc)
    std::string path = dir + "/" + b;
    for (int n = 2; std::filesystem::exists(path + ".md", ec); n++) path = dir + "/" + b + "-" + std::to_string(n);
    std::ofstream out(path + ".tmp", std::ios::trunc);
    out << text << '\n';
    out.close();
    if (!out) return;  // (the text stays in the field)
    std::filesystem::rename(path + ".tmp", path + ".md", ec);
    if (ec) return;
    g_home.note.text.clear();
    g_home.savedAt = std::chrono::steady_clock::now();
}
void homeChanged(dashgrid::Layout L) {
    homeLayout() = std::move(L);
    g_home.trayY = std::clamp(g_home.trayY, 0.0, homeTrayMax());
    homeSave();
}
void homeDrink(int by) {
    dashgrid::Home& H = g_home.H;
    H.ml = std::clamp(homeDrunk() + by, 0, 20000);
    H.day = homeToday();
    homeSave();
}
void homeToggle(App& app, int i) {
    if (i < 2) ccToggleRadio(app, i == 0);
    else if (i == 2) setDoNotDisturb(app, !app.cfg.doNotDisturb);
    else if (i == 3) { ccRunScript("toggle", "night"); g_home.nextStatus = std::chrono::steady_clock::now() + std::chrono::seconds(2); }
    else { app.cfg.keepAwake = app.cfg.keepAwake ? 0 : 1; saveConfig(app); setKeepAwake(app, app.cfg.keepAwake); }
}
void dashHomeClick(App& app, int id, double, double, uint32_t button) {
    using namespace dashgrid;
    DashHome& S = g_home;
    if (button != 0x110) return;
    S.note.focus = id == HomeNote || id == HomeNoteSave;
    if (id == HomeEdit) { S.edit = !S.edit; S.trayY = 0; }
    else if (id == HomeDaily || id == HomeWork) { S.H.active = id - HomeDaily; S.at.clear(); S.trayY = 0; homeSave(); }
    else if (id == HomeReset) homeChanged(defaults(S.H.active));
    else if (id >= HomeAdd) { if (auto L = add(homeLayout(), id - HomeAdd)) homeChanged(*L); }
    else if (id >= HomeRemove) { Layout L = homeLayout(); std::erase_if(L, [&](const Spot& s) { return s.kind == id - HomeRemove; }); S.at.erase(id - HomeRemove); homeChanged(L); }
    else if (id >= HomeDrag) return;
    else if (id >= HomeOpen) dashSelect(app, kHomeLook[id - HomeOpen].tab, 1);
    else if (id >= HomeTask) {
        auto& items = app.todo.items;
        const size_t i = static_cast<size_t>(id - HomeTask);
        if (i < items.size()) { items[i].done = !items[i].done; deskSave(app.todo); if (app.todo.open()) deskDraw(app, app.todo); }
    } else if (id >= HomeApp) {
        const size_t i = static_cast<size_t>(id - HomeApp);
        if (i < S.apps.size()) dockLaunch(S.apps[i]);
        else {
            const char* down = g_get_user_special_dir(G_USER_DIRECTORY_DOWNLOAD);
            openFil3s(i == S.apps.size() || !down ? homeDir() : down);
        }
        retractIslandCard(app);
    }
    else if (id >= HomeToggle) homeToggle(app, id - HomeToggle);
    else if (id == HomePrev) mediaSend(app, {"previous"});
    else if (id == HomeNext) mediaSend(app, {"next"});
    else if (id == HomePlay) dashPlayPause(app);
    else if (id == HomeTimerGo) { if (const TimerItem* t = homeCountdown(app)) timersCommand(app, "timer", (t->running ? "pause " : "resume ") + std::to_string(t->id)); else clkToggle(app.timer); }
    else if (id == HomeMore) homeDrink(200);
    else if (id == HomeLess) homeDrink(-200);
    else if (id == HomeGoal) { S.H.goal = S.H.goal >= 3500 ? 1500 : S.H.goal + 500; homeSave(); }
    else if (id == HomeNoteSave) homeNoteSaved(app);
}
void homeSetVolume(App& app, double f, bool done) {
    static std::chrono::steady_clock::time_point sent{};
    const auto now = std::chrono::steady_clock::now();
    app.volume = std::min(volFromFrac(app, f), app.cfg.volumeMax);
    if (!done && now - sent < std::chrono::milliseconds(90)) return;
    sent = now;
    runDetached({"wpctl", "set-volume", "-l", volLimit(app).c_str(), "@DEFAULT_AUDIO_SINK@", (std::to_string(app.volume) + "%").c_str()});
}
void dashHomeDrag(App& app, int id, double x, double y, bool done) {
    using namespace dashgrid;
    DashHome& S = g_home;
    if (id == HomeVol || id == HomeBright) {
        for (const IcItem& it : g_dash.hits) {
            if (it.id != id) continue;
            const double f = std::clamp((x + kDashPad - it.r.x - 38) / (it.r.w - 48), 0.0, 1.0);
            if (id == HomeVol) homeSetVolume(app, f, done);
            else if (const int pct = static_cast<int>(std::lround(f * 100)); pct != app.brightness) changeBrightness(app, 0, pct, "");
            return;
        }
        return;
    }
    if (!S.edit || id < HomeDrag || id >= HomeRemove) return;
    const int kind = id - HomeDrag;
    const double sx = (kHomeCellW + kHomeGap) * kHomeK, sy = (kHomeCellH + kHomeGap) * kHomeK;
    const auto spot = std::find_if(homeLayout().begin(), homeLayout().end(), [&](const Spot& s) { return s.kind == kind; });
    if (spot == homeLayout().end()) { S.drag = -1; return; }
    if (S.drag != kind) {
        S.drag = kind;
        S.grabX = x - spot->x * sx;
        S.grabY = y - kHomeTop - spot->y * sy;
        S.preview = homeLayout();
        S.dropOk = true;
        S.cellX = spot->x;
        S.cellY = spot->y;
    }
    S.dragX = x - S.grabX;
    S.dragY = y - S.grabY;
    const int cx = std::clamp(static_cast<int>(std::lround(S.dragX / sx)), 0, kCols - kKind[kind].w), cy = std::clamp(static_cast<int>(std::lround((S.dragY - kHomeTop) / sy)), 0, kRows - kKind[kind].h);
    if (cx != S.cellX || cy != S.cellY) {
        S.cellX = cx;
        S.cellY = cy;
        const auto L = put(homeLayout(), {kind, cx, cy});
        S.dropOk = L.has_value();
        S.preview = L ? *L : homeLayout();
    }
    if (!done) return;
    S.at[kind] = {S.dragX / sx, (S.dragY - kHomeTop) / sy};  // (it glides from where it was let go)
    S.drag = -1;
    if (S.dropOk && S.preview != homeLayout()) homeChanged(S.preview);
}
bool dashHomeScroll(App& app, int id, int dir) {
    if (g_home.edit) { g_home.trayY = std::clamp(g_home.trayY + dir * kHomeTrayRow, 0.0, homeTrayMax()); return true; }
    if (id == HomeVol) homeSetVolume(app, volFrac(app, std::clamp(app.volume - dir * app.cfg.volumeStep, 0, app.cfg.volumeMax)), true);
    else if (id == HomeBright) changeBrightness(app, dir > 0 ? -3 : 3, -1, "");
    else return false;
    return true;
}
bool dashHomeKey(App& app, uint32_t key) {
    if (g_home.note.focus) {
        const bool took = dashFieldKey(app, g_home.note, key);
        if (g_home.note.entered) homeNoteSaved(app);
        return took || key == KEY_LEFT || key == KEY_RIGHT;  // (the arrows do not leave the tab while typing)
    }
    if (g_home.edit && key == KEY_ESC) { g_home.edit = false; g_home.drag = -1; return true; }
    return false;
}
bool dashHomeTick(App& app) {
    DashHome& S = g_home;
    const auto now = std::chrono::steady_clock::now();
    int soon = -1;
    ccRadioTick(app, now, soon);  // (picks up what a switched radio answered)
    const long long stamp = app.cc.stamp;
    ccReadStatus(app);
    if (now >= S.nextStatus) { ccRunScript("status"); S.nextStatus = now + std::chrono::seconds(15); }
    if (!app.musicStatus.empty()) dashPlayerPoll(app, 5000);
    const int sec = clkLocalTm().tm_sec;
    const bool second = sec != S.sec;
    if (second) { S.sec = sec; updateResources(app); weatherSvcGet(S.wx, nullptr); }
    const std::string left = timersWCards(app)[homeCountdown(app) ? 2 : 0].value;
    const bool ticked = left != S.timer;
    S.timer = left;
    return second || ticked || S.moving || stamp != app.cc.stamp;
}
void dashHomeShow(App& app, bool on) {
    DashHome& S = g_home;
    barModulesSync(app);  // (the weather and the AI usage are read while this tab shows)
    if (!on) { S.edit = S.note.focus = false; S.drag = -1; return; }
    if (!S.loaded) { S.H = dashgrid::parse(ccFileRead(homeFile())); S.loaded = true; }
    S.at.clear();
    S.sec = -1;
    S.level = -1;
    S.nextStatus = {};
    if (!g_timers.loaded) timersLoad();
    brightnessFollowFocus(app);
    ensureApps(app);
    S.apps.clear();
    for (const std::string& key : splitList(app.cfg.dockPinned)) {
        DockItem it;
        it.key = key;
        const AppEntry* e = dockEntryFor(app, key);
        if (!e || S.apps.size() == 4) continue;  // (what is not installed has no place here)
        dockFillEntry(it, e);
        S.apps.push_back(std::move(it));
    }
    weatherSvcGet(S.wx, nullptr);
}
const DashTab kDashHome{"home", "home", "Home", kHomeW, kHomeH, dashHomePaint, dashHomeClick, dashHomeDrag, dashHomeScroll, dashHomeKey, dashHomeTick, dashHomeShow};
