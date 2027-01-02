// The dashboard: the card of the notch in its big form, with tabs. It is one more mode of the island card (14r_island_card.inc), like the power row:
// the same surface, curve and animation. This file has the tab strip, the size, the input and the IPC; each tab is a DashTab in its own
// 14re_tab_<name>.inc and is listed in dashTabs().
//
// A tab draws its body in a w x h box whose corner is 0,0 and names what can be clicked with X.hit(id, ...) (ids 0-9999, a later one is on top).
// Everything but paint is optional.
struct DashCtx {
    App& app;
    cairo_t* cr;
    PangoLayout* L;
    double w, h;
    std::function<void(int, const Rect&)> sink = nullptr;  // drawn somewhere else (the game overlay): where its hits go, and the ids under the pointer there
    int over = -1, held = -1;
    void hit(int id, double x, double y, double rw, double rh) const { if (sink) sink(id, {x, y, rw, rh}); else g_dash.hits.push_back({id, {kDashPad + x, kDashTop + y, rw, rh}}); }
    bool hot(int id) const { return (sink ? over : app.ic.hover) == id; }
    bool down(int id) const { return (sink ? held : app.ic.pressed) == id; }
    int text(const std::string& s, double px, bool bold, double x, double cy, const char* role, double alpha = 1, double boxW = 0, int align = 0) const {
        return clkText(cr, L, s, px, bold, x, cy, app.color(role), alpha, boxW, align);
    }
    // Like text(), but what does not fit in maxW ends in "…".
    int textIn(const std::string& s, double px, bool bold, double x, double cy, const char* role, double maxW, double alpha = 1, int align = 0) const {
        pango_layout_set_width(L, static_cast<int>(std::max(1.0, maxW) * PANGO_SCALE));
        pango_layout_set_ellipsize(L, PANGO_ELLIPSIZE_END);
        const int w = clkText(cr, L, s, px, bold, x, cy, app.color(role), alpha, maxW, align);
        pango_layout_set_width(L, -1);
        pango_layout_set_ellipsize(L, PANGO_ELLIPSIZE_NONE);
        return w;
    }
    void card(double x, double y, double cw, double ch, const char* role = "surface_container_high", double r = 22) const {
        roundedRect(cr, x, y, cw, ch, std::min(r, ch / 2));
        setSource(cr, app.color(role));
        cairo_fill_preserve(cr);
        if (std::strncmp(role, "surface", 7) == 0) setSource(cr, app.color("primary"), 0.09); else cairo_set_source_rgba(cr, 0, 0, 0, 0);  // (a tonal card shows on a black theme too)
        cairo_fill(cr);
    }
};
struct DashTab {
    const char *id, *icon, *name;
    double w, h;  // the size of its body
    void (*paint)(DashCtx& X);
    void (*click)(App&, int id, double x, double y, uint32_t button) = nullptr;  // (the pointer in the body)
    void (*drag)(App&, int id, double x, double y, bool done) = nullptr;         // from the press on; a click still follows if it ends on the same id
    bool (*scroll)(App&, int id, int dir) = nullptr;                             // false: the wheel changes the tab
    bool (*key)(App&, uint32_t key) = nullptr;                                   // true: taken
    bool (*tick)(App&) = nullptr;                                                // called every g_dash.pollMs while it shows (100; a tab that animates sets 33): true = draw it
    void (*show)(App&, bool on) = nullptr;                                       // it comes on / goes off the screen
};

// Slow work of a tab on a thread of its own. (The future does not wait for it when the shell ends, as the one of std::async does.)
template <class F> auto dashJob(F work) {
    std::packaged_task<decltype(work())()> task(std::move(work));
    auto result = task.get_future();
    std::thread(std::move(task)).detach();
    return result;
}
template <class T> bool dashReady(const std::future<T>& job) { return job.valid() && job.wait_for(std::chrono::seconds(0)) == std::future_status::ready; }

// A line of text to type in. A tab with a focused one takes the keys: `if (g_x.focus) return dashFieldKey(app, g_x, key);` (Enter: `entered`).
struct DashField { std::string text; bool focus = false, entered = false; };
void dashFieldPaint(const DashCtx& X, const DashField& F, int id, const char* icon, const std::string& hint, double x, double y, double w, double h = 40) {
    X.hit(id, x, y, w, h);
    X.card(x, y, w, h, X.hot(id) || F.focus ? "surface_container_highest" : "surface_container_high", h / 2);
    drawIcon(X.cr, icon, x + 14, y + (h - 18) / 2, 18, X.app.color(F.focus ? "primary" : "on_surface_variant"));
    const double tx = x + 42, tw = w - 60;
    cairo_save(X.cr);
    cairo_rectangle(X.cr, tx, y, tw, h);
    cairo_clip(X.cr);
    const double len = F.text.empty() ? 0 : clkTextWidth(X.L, F.text, 14, false), off = std::max(0.0, len - tw + 4);  // (the end stays in sight)
    if (F.text.empty()) X.text(hint, 14, false, tx, y + h / 2, "on_surface_variant", 0.75);
    else X.text(F.text, 14, false, tx - off, y + h / 2, "on_surface");
    if (F.focus) { cairo_rectangle(X.cr, tx + len - off + 1, y + h / 2 - 9, 1.6, 18); setSource(X.cr, X.app.color("primary")); cairo_fill(X.cr); }
    cairo_restore(X.cr);
}
bool dashFieldKey(App& app, DashField& F, uint32_t key) {
    if (!app.xkbState) return false;
    const bool ctrl = xkb_state_mod_name_is_active(app.xkbState, XKB_MOD_NAME_CTRL, XKB_STATE_MODS_EFFECTIVE) > 0;
    F.entered = false;
    if (key == KEY_ESC) F.focus = false;
    else if (key == KEY_ENTER || key == KEY_KPENTER) F.entered = true;
    else if (key == KEY_BACKSPACE) {
        if (ctrl) { while (!F.text.empty() && F.text.back() == ' ') F.text.pop_back(); while (!F.text.empty() && F.text.back() != ' ') F.text.pop_back(); }
        else { while (!F.text.empty() && (static_cast<unsigned char>(F.text.back()) & 0xC0) == 0x80) F.text.pop_back(); if (!F.text.empty()) F.text.pop_back(); }
    }
    else if (ctrl && key == KEY_V) {
        std::string clip;
        if (clipboard::paste(clip) && clip.size() <= 4000) for (const char c : clip) if (static_cast<unsigned char>(c) >= 32) F.text += c;
    }
    else if (ctrl) return false;
    else {
        char b[16] = {};
        if (xkb_state_key_get_utf8(app.xkbState, key + 8, b, sizeof b) <= 0 || static_cast<unsigned char>(b[0]) < 32) return false;
        F.text += b;
    }
    return true;
}

#include "14re_dash_kit.inc"
#include "14re_tab_home.inc"
#include "14re_tab_media.inc"
#include "14re_tab_calendar.inc"
#include "14re_tab_tasks.inc"
#include "14re_tab_focus.inc"
#include "14re_tab_weather.inc"
#include "14re_tab_system.inc"
#include "14re_tab_notes.inc"
#include "14re_tab_phone.inc"
#include "14re_tab_shelf.inc"
#include "14re_tab_clipboard.inc"
#include "14re_tab_notifications.inc"
#include "14re_tab_controls.inc"
#include "14re_tab_wallpapers.inc"
#include "14re_tab_ai.inc"
#include "14re_tab_controller.inc"

const std::vector<DashTab>& dashAllTabs() {
    static const std::vector<DashTab> all = {kDashHome, kDashMedia, kDashCalendar, kDashTasks, kDashFocus, kDashWeather, kDashSystem, kDashNotes, kDashPhone, kDashShelf, kDashClipboard, kDashNotifications, kDashControls, kDashWallpapers, kDashAi, kDashController};
    return all;
}

constexpr int kDashIdTab = 10000, kDashIdPin = 10100, kDashIdSettings = 10101, kDashIdPower = 10102;
constexpr double kDashBtn = 32;

// The tabs that show, in the order of `dashTabs` ("calendar,-weather": weather is hidden); one it does not name comes after them.
std::vector<const DashTab*> dashShown(const std::string& order) {
    std::vector<const DashTab*> out;
    std::set<std::string> named;
    std::istringstream in(order);
    for (std::string id; std::getline(in, id, ',');) {
        const bool hidden = !id.empty() && id[0] == '-';
        if (hidden) id.erase(0, 1);
        if (!named.insert(id).second || hidden) continue;
        for (const DashTab& t : dashAllTabs()) if (id == t.id) out.push_back(&t);
    }
    for (const DashTab& t : dashAllTabs()) if (!named.count(t.id)) out.push_back(&t);
    if (out.empty()) out.push_back(&dashAllTabs().front());
    return out;
}
const DashTab& dashTab(const App& app) {
    const auto shown = dashShown(app.cfg.dashTabs);
    for (const DashTab* t : shown) if (g_dash.tab == t->id) return *t;
    return *shown.front();
}
double dashNameW(const DashTab& t) {
    static std::map<std::string, double> known;
    const std::string name = i18n::tr(t.name);
    if (const auto it = known.find(name); it != known.end()) return it->second;
    cairo_surface_t* surf = cairo_image_surface_create(CAIRO_FORMAT_A8, 1, 1);
    cairo_t* cr = mkcr(surf);
    PangoLayout* L = pango_cairo_create_layout(cr);
    const double w = clkTextWidth(L, name, 13, true);
    g_object_unref(L);
    cairo_destroy(cr);
    cairo_surface_destroy(surf);
    return known[name] = w;
}
double dashStripW(const App& app) { return dashShown(app.cfg.dashTabs).size() * (kDashBtn + 4) + dashNameW(dashTab(app)) + 16 + 3 * (kDashBtn + 4) + 16; }
double dashW(const App& app) { return std::min(kDashMaxW, std::max(dashTab(app).w, dashStripW(app)) + 2 * kDashPad); }
double dashH(const App& app) { return std::min(kDashMaxH, dashTab(app).h + kDashTop + kDashPad); }

void dashShow(App& app, bool on) {
    if (g_dash.showing == on) return;
    g_dash.showing = on;
    g_dash.pollMs = 100;
    g_dash.nextAt = {};
    if (const DashTab& t = dashTab(app); t.show) t.show(app, on);
}
void dashSelect(App& app, const std::string& id, int dir = 1) {
    if (id == dashTab(app).id) return;
    const bool on = g_dash.showing;
    dashShow(app, false);
    g_dash.tab = id;
    if (on) dashShow(app, true);
    g_dash.dir = dir;
    g_dash.changedAt = std::chrono::steady_clock::now();
    app.ic.hover = app.ic.pressed = g_dash.dragId = -1;  // (what was held belongs to the other tab)
    if (app.ic.open()) drawIslandCard(app);
}
void dashStep(App& app, int dir) {
    const auto shown = dashShown(app.cfg.dashTabs);
    int at = 0;
    const int n = static_cast<int>(shown.size());
    for (int i = 0; i < n; i++) if (shown[static_cast<size_t>(i)] == &dashTab(app)) at = i;
    dashSelect(app, shown[static_cast<size_t>((at + dir + n) % n)]->id, dir);
}

void dashPaint(App& app, cairo_t* cr) {
    const DashTab& T = dashTab(app);
    const double W = dashW(app);
    g_dash.hits.clear();
    PangoLayout* L = pango_cairo_create_layout(cr);
    auto button = [&](int id, const char* icon, double x, double w, bool on, const std::string& label) {
        const Rect r{x, (kDashTop - kDashBtn) / 2, w, kDashBtn};
        g_dash.hits.push_back({id, r});
        const bool hot = app.ic.hover == id;
        if (on || hot) {
            roundedRect(cr, r.x, r.y, r.w, r.h, r.h / 2);
            if (on) setSource(cr, app.color("secondary_container")); else setSource(cr, app.color("on_surface"), app.ic.pressed == id ? 0.14 : 0.08);
            cairo_fill(cr);
        }
        const Color ink = app.color(on ? "on_secondary_container" : "on_surface_variant");
        drawIcon(cr, icon, r.x + 7, r.y + 7, 18, ink, on);
        if (!label.empty()) clkText(cr, L, label, 13, true, r.x + 31, r.y + r.h / 2, ink);
    };
    double x = kDashPad;
    const auto shown = dashShown(app.cfg.dashTabs);
    for (size_t i = 0; i < shown.size(); i++) {
        const bool on = shown[i] == &T;
        const double w = on ? kDashBtn + dashNameW(T) + 12 : kDashBtn;
        button(kDashIdTab + static_cast<int>(i), shown[i]->icon, x, w, on, on ? i18n::tr(T.name) : "");
        x += w + 4;
    }
    x = W - kDashPad - kDashBtn;
    button(kDashIdPower, "power", x, kDashBtn, false, "");
    button(kDashIdSettings, "settings", x -= kDashBtn + 4, kDashBtn, false, "");
    button(kDashIdPin, "pin", x -= kDashBtn + 4, kDashBtn, g_dash.pinned, "");
    const double e = g_animEnabled ? std::clamp(std::chrono::duration<double>(std::chrono::steady_clock::now() - g_dash.changedAt).count() / 0.24, 0.0, 1.0) : 1;
    const double a = islandSmooth(0, 1, e);
    DashCtx X{app, cr, L, std::max(T.w, W - 2 * kDashPad), T.h};
    cairo_save(cr);
    cairo_translate(cr, kDashPad + 24 * g_dash.dir * (1 - a), kDashTop);
    if (a < 1) cairo_push_group(cr);
    T.paint(X);
    if (a < 1) { cairo_pop_group_to_source(cr); cairo_paint_with_alpha(cr, a); }
    cairo_restore(cr);
    g_object_unref(L);
}

bool dashMoving() { return std::chrono::steady_clock::now() - g_dash.changedAt < std::chrono::milliseconds(280); }
// Is a frame due? (tickIslandCard draws it.) A tab says itself when it wants the next one.
bool dashTick(App& app, std::chrono::steady_clock::time_point now) {
    if (g_dash.dirty) { g_dash.dirty = false; return true; }
    if (dashMoving()) return true;
    if (now < g_dash.nextAt) return false;
    g_dash.nextAt = now + std::chrono::milliseconds(g_dash.pollMs);
    const DashTab& T = dashTab(app);
    return T.tick && T.tick(app);
}

int dashItemUnder(const App& app) {
    const double x = app.pointerX - app.ic.exp.x, y = app.pointerY - app.ic.exp.y;
    for (auto it = g_dash.hits.rbegin(); it != g_dash.hits.rend(); ++it) if (it->r.contains(x, y)) return it->id;
    return -1;
}
double dashBodyX(const App& app) { return app.pointerX - app.ic.exp.x - kDashPad; }
double dashBodyY(const App& app) { return app.pointerY - app.ic.exp.y - kDashTop; }
void dashMotion(App& app) {
    IslandCard& C = app.ic;
    if (g_dash.dragId >= 0) {
        if (const DashTab& t = dashTab(app); t.drag) t.drag(app, g_dash.dragId, dashBodyX(app), dashBodyY(app), false);
        drawIslandCard(app);
        return;
    }
    const int hover = dashItemUnder(app);
    if (hover == C.hover) return;
    C.hover = hover;
    drawIslandCard(app);
    updateCursor(app);
}
// Draws it, and once more if something else is under the pointer now (a row went away, the list scrolled).
void dashRedraw(App& app) {
    drawIslandCard(app);
    const int hover = dashItemUnder(app);
    if (hover != app.ic.hover) { app.ic.hover = hover; drawIslandCard(app); }
}
void dashButton(App& app, uint32_t button, bool pressed) {
    IslandCard& C = app.ic;
    const DashTab& T = dashTab(app);
    const int id = dashItemUnder(app);
    if (pressed) {
        C.pressed = id;
        if (button == 0x110 && id >= 0 && id < kDashIdTab && T.drag) { g_dash.dragId = id; T.drag(app, id, dashBodyX(app), dashBodyY(app), false); }
        drawIslandCard(app);
        return;
    }
    const int held = C.pressed;
    C.pressed = -1;
    if (g_dash.dragId >= 0) { T.drag(app, g_dash.dragId, dashBodyX(app), dashBodyY(app), true); g_dash.dragId = -1; }
    if (held < 0 || held != id) { dashRedraw(app); return; }
    if (id < kDashIdTab) {
        if (T.click) T.click(app, id, dashBodyX(app), dashBodyY(app), button);
        if (C.open()) dashRedraw(app);
        return;
    }
    if (button != 0x110) return;
    if (id == kDashIdPin) { g_dash.pinned = !g_dash.pinned; drawIslandCard(app); syncCatcher(app); }
    else if (id == kDashIdSettings) { retractIslandCard(app); toggleSettings(); }
    else if (id == kDashIdPower) { retractIslandCard(app); openPowerMenu(app); }
    else {
        const auto shown = dashShown(app.cfg.dashTabs);
        const size_t i = static_cast<size_t>(id - kDashIdTab);
        if (i >= shown.size()) return;
        size_t at = 0;
        while (at < shown.size() && shown[at] != &T) at++;
        dashSelect(app, shown[i]->id, i > at ? 1 : -1);
    }
}
void dashScroll(App& app, int dir) {
    const DashTab& T = dashTab(app);
    if (dashBodyY(app) >= 0 && T.scroll && T.scroll(app, dashItemUnder(app), dir)) { dashRedraw(app); return; }
    const auto now = std::chrono::steady_clock::now();
    if (now - g_dash.changedAt > std::chrono::milliseconds(200)) dashStep(app, dir);
}
// True: the key repeats while it is held.
bool dashKey(App& app, uint32_t key) {
    if (popIsOut(app.ic.anim)) return false;
    const DashTab& T = dashTab(app);
    if (T.key && T.key(app, key)) { if (app.ic.open()) drawIslandCard(app); return true; }
    const bool shift = app.xkbState && xkb_state_mod_name_is_active(app.xkbState, XKB_MOD_NAME_SHIFT, XKB_STATE_MODS_EFFECTIVE) > 0;
    if (key == KEY_ESC) retractIslandCard(app);
    else if (key == KEY_TAB) dashStep(app, shift ? -1 : 1);
    else if (key == KEY_RIGHT) dashStep(app, 1);
    else if (key == KEY_LEFT) dashStep(app, -1);
    else if (key >= KEY_1 && key <= KEY_9) {
        const auto shown = dashShown(app.cfg.dashTabs);
        if (key - KEY_1 < shown.size()) dashSelect(app, shown[key - KEY_1]->id);
    }
    return false;
}

// Opens the dashboard: the notch grows into it (or the small card that is open), a bar without one gets it as a card beside it. False: there is no bar.
bool dashOpen(App& app, const std::string& tab, Bar* bar) {
    if (!bar) bar = app.ic.open() ? app.ic.bar : mainBar(app);
    if (!bar || (islandActive(app) && !hasSlot(*bar, "island"))) return false;
    if (!tab.empty() && g_dash.on) dashSelect(app, tab);
    else if (!tab.empty()) g_dash.tab = tab;
    IslandCard& C = app.ic;
    if (!g_dash.on) {
        const bool wasOpen = C.open();
        g_dash.on = g_dash.pinned = true;  // (pinned: closeAllPopups leaves the small card that is about to grow)
        closeAllPopups(app);
        g_dash.pinned = false;
        g_icNotif = 0;
        g_icLive.active = g_icPowerMode = false;
        g_dash.changedAt = {};
        if (wasOpen) islandGrow(app); else openIslandCard(app, bar);
        if (!C.open()) { g_dash.on = false; return false; }
        dashShow(app, true);
    }
    if (popIsOut(C.anim)) popReverse(C.anim, std::chrono::steady_clock::now());
    C.hover = C.pressed = -1;
    if (C.configured) drawIslandCard(app);
    syncCatcher(app);
    return true;
}
// Does the dashboard have this tab?
bool dashHas(const App& app, const char* tab) {
    for (const DashTab* t : dashShown(app.cfg.dashTabs)) if (std::string(t->id) == tab) return true;
    return false;
}
// What opened a popup of its own (a button of the bar, a hot corner) opens or closes the tab that does the same. False: there is no such tab, the popup it is.
bool dashInstead(App& app, const char* tab, Bar* bar) {
    if (!dashHas(app, tab)) return false;
    if (app.ic.open() && g_dash.on && !popIsOut(app.ic.anim) && g_dash.tab == tab) { retractIslandCard(app); return true; }
    return dashOpen(app, tab, bar);
}

std::string dashCommand(App& app, const std::string& a) {
    const bool open = app.ic.open() && g_dash.on && !popIsOut(app.ic.anim);
    if (a == "list") {
        std::string out;
        for (const DashTab& t : dashAllTabs()) out += std::string(t.id) + "\n";
        return out;
    }
    if (a.empty() || a == "toggle") { if (open) retractIslandCard(app); else if (!dashOpen(app)) return "there is no bar to open it from"; }
    else if (a == "close") { if (open) retractIslandCard(app); }
    else if (a == "open") { if (!dashOpen(app)) return "there is no bar to open it from"; }
    else {
        bool known = false;
        for (const DashTab& t : dashAllTabs()) known = known || a == t.id;
        if (!known) return "no such tab: " + a;
        if (open && a == dashTab(app).id) retractIslandCard(app);
        else if (!dashOpen(app, a, nullptr)) return "there is no bar to open it from";
    }
    return app.ic.open() && g_dash.on && !popIsOut(app.ic.anim) ? "open" : "closed";
}

// `end4pC dashboard-png TAB FILE` (or `all FOLDER`): a tab drawn to a picture, without a screen (to look at a tab while working on it, and for the test).
int dashPng(App& app, const std::string& tab, const std::string& file) {
    if (tab == "all") {
        int bad = 0;
        for (const DashTab& t : dashAllTabs()) { bad += dashPng(app, t.id, file + "/" + t.id + ".png"); dashShow(app, false); }
        return bad;
    }
    g_dash.on = true;
    g_dash.tab = tab;
    if (dashTab(app).id != tab) { std::fprintf(stderr, "no such tab: %s\n", tab.c_str()); return 1; }
    dashShow(app, true);
    std::this_thread::sleep_for(std::chrono::milliseconds(600));  // (what the tab reads in the background)
    if (dashTab(app).tick) dashTab(app).tick(app);
    const double W = dashW(app), H = dashH(app);
    cairo_surface_t* s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, static_cast<int>(W), static_cast<int>(H));
    cairo_t* cr = mkcr(s);
    setSource(cr, app.color("surface"));
    cairo_paint(cr);
    dashPaint(app, cr);
    cairo_destroy(cr);
    int bad = 0;
    for (const IcItem& it : g_dash.hits)
        if (it.r.x < 0 || it.r.y < 0 || it.r.x + it.r.w > W + 0.5 || it.r.y + it.r.h > H + 0.5) { std::fprintf(stderr, "%s: outside the card: id %d\n", tab.c_str(), it.id); bad = 1; }
    const int rc = cairo_surface_write_to_png(s, file.c_str());
    cairo_surface_destroy(s);
    return rc == CAIRO_STATUS_SUCCESS ? bad : 1;
}
