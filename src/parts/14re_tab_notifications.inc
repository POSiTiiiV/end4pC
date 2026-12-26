// Dashboard > Notifications: the notifications of the panel (app.notifs), one card per app that opens to show all of them. What is dismissed can
// be brought back for a few seconds: until then it is out of the list everywhere, but the app that sent it is not told yet.
struct DashNt {
    struct Hit { int kind; std::string text; uint32_t id; };  // text: the app, or the key of the action
    std::vector<Hit> hits;                                     // (hit id = kNtFirst + its place here)
    std::set<std::string> open;
    std::set<uint32_t> fresh;                                  // came since they were last looked at
    double scroll = 0, max = 0;
    Elastic band;
    std::vector<std::pair<size_t, Notif>> gone;                // where it was, and what
    std::chrono::steady_clock::time_point goneUntil{};
    std::string shown;                                         // what is on the screen, to see a change
};
DashNt g_dashNt;
enum { kNtDnd = 1, kNtClear = 2, kNtUndo = 3, kNtFirst = 100 };
enum { NtGroup, NtDropGroup, NtItem, NtDrop, NtAction };
constexpr double kNtHead = 56;

std::string ntAgo(time_t then) {
    const std::string ago = notifAgo(then);
    return ago == "now" ? i18n::tr("now") : ago + " " + i18n::tr("ago");
}
std::string ntSignature(const App& app) {
    std::string s = std::to_string(app.cfg.doNotDisturb) + "|" + std::to_string(std::time(nullptr) / 60) + "|" + std::to_string(g_dashNt.gone.size());
    for (const Notif& n : app.notifs) s += "|" + std::to_string(n.id) + n.summary + n.body;
    return s;
}

void ntForget(App& app) {  // the dismissed ones are gone for good
    for (auto& [at, n] : g_dashNt.gone) {
        if (!n.closedSent && app.bus) notifyd_emit_closed(app.bus, n.id, 2);
        if (n.image) cairo_surface_destroy(n.image);
    }
    g_dashNt.gone.clear();
}
void ntChanged(App& app) {
    drawAll(app);
    if (app.panel.open()) drawNotifPanel(app);
}
void ntDismiss(App& app, const std::function<bool(const Notif&)>& which) {
    ntForget(app);
    std::vector<Notif> keep;
    for (size_t i = 0; i < app.notifs.size(); i++) {
        Notif& n = app.notifs[i];
        if (!which(n)) { keep.push_back(n); continue; }
        if (n.desktopEntry == "end4pC-alarm") alarmStop();  // (closing the notification of an alarm silences it)
        n.popup = false;
        g_dashNt.gone.push_back({i, n});
    }
    app.notifs = std::move(keep);
    g_dashNt.goneUntil = std::chrono::steady_clock::now() + std::chrono::seconds(6);
    ntChanged(app);
}
void ntUndo(App& app) {
    for (auto& [at, n] : g_dashNt.gone) app.notifs.insert(app.notifs.begin() + static_cast<long>(std::min(at, app.notifs.size())), n);
    g_dashNt.gone.clear();
    ntChanged(app);
}

void ntPicture(DashCtx& X, const Notif& n, double x, double y, double size) {
    App& app = X.app;
    const bool urgent = n.urgency >= 2;
    const std::string shape = urgent ? "SoftBurst" : app.cfg.notificationShape;
    shapePath(X.cr, shape, x, y, size);
    setSource(X.cr, app.color(urgent ? "error" : "primary_container"));
    cairo_fill(X.cr);
    if (cairo_surface_t* pic = notifPicture(app, n)) paintNotifAppIcon(X.cr, pic, shape, x, y, size, size);
    else if (cairo_surface_t* icon = notifAppIcon(app, n)) paintNotifAppIcon(X.cr, icon, shape, x, y, size, size * 0.62);
    else drawIcon(X.cr, notifSolarIcon(n), x + size * 0.22, y + size * 0.22, static_cast<int>(size * 0.56), app.color(urgent ? "on_error" : "on_primary_container"), true);
}
double ntBody(const DashCtx& X, const Notif& n, double x, double y, double w, bool paint) {  // its height
    if (n.body.empty()) return 0;
    PangoFontDescription* fd = pango_font_description_from_string("Sans");
    pango_font_description_set_absolute_size(fd, 13 * PANGO_SCALE);
    pango_layout_set_font_description(X.L, fd);
    pango_font_description_free(fd);
    pango_layout_set_width(X.L, static_cast<int>(w * PANGO_SCALE));
    pango_layout_set_wrap(X.L, PANGO_WRAP_WORD_CHAR);
    pango_layout_set_ellipsize(X.L, PANGO_ELLIPSIZE_END);
    pango_layout_set_height(X.L, -3);
    setNotifBody(X.L, n.body);
    int tw = 0, th = 0;
    pango_layout_get_pixel_size(X.L, &tw, &th);
    if (paint) {
        setSource(X.cr, X.app.color("on_surface_variant"));
        cairo_move_to(X.cr, x, y);
        pango_cairo_show_layout(X.cr, X.L);
    }
    pango_layout_set_attributes(X.L, nullptr);
    pango_layout_set_width(X.L, -1);
    pango_layout_set_height(X.L, -1);
    pango_layout_set_ellipsize(X.L, PANGO_ELLIPSIZE_NONE);
    return th;
}

struct NtView { double top, bottom; };  // the part of the list that can be clicked
void ntHit(DashCtx& X, const NtView& V, int kind, const std::string& text, uint32_t id, double x, double y, double w, double h, int& out) {
    out = kNtFirst + static_cast<int>(g_dashNt.hits.size());
    g_dashNt.hits.push_back({kind, text, id});
    const double a = std::max(y, V.top), b = std::min(y + h, V.bottom);
    if (b > a) X.hit(out, x, a, w, b - a);
}
void ntCross(DashCtx& X, const NtView& V, int kind, const std::string& app, uint32_t id, double cx, double cy) {
    int hit = 0;
    ntHit(X, V, kind, app, id, cx - 15, cy - 15, 30, 30, hit);
    cairo_new_path(X.cr);
    cairo_arc(X.cr, cx, cy, 14, 0, 2 * M_PI);
    setSource(X.cr, X.app.color("on_surface"), X.down(hit) ? 0.2 : X.hot(hit) ? 0.14 : 0.06);
    cairo_fill(X.cr);
    drawIcon(X.cr, "close", cx - 8, cy - 8, 16, X.app.color("on_surface_variant"));
}
// One notification; its height comes back (only that when !paint).
double ntItem(DashCtx& X, const NtView& V, const Notif& n, double x, double y, double w, bool alone, bool paint) {
    const bool picture = alone || notifPicture(X.app, n);
    const double tx = x + (picture ? 66 : 18), tw = x + w - 52 - tx, body = ntBody(X, n, 0, 0, tw, false);
    std::vector<std::pair<std::string, std::string>> actions;
    for (const auto& a : n.actions) if (!a.second.empty() && a.first != "default") actions.push_back(a);
    const double headH = alone ? 20 : 0, h = std::max(picture ? 64.0 : 0.0, 12 + headH + 20 + (body > 0 ? 3 + body : 0) + 12) + (actions.empty() ? 0 : 38);
    if (!paint || y > V.bottom || y + h < V.top) return h;
    int hit = 0;
    ntHit(X, V, NtItem, "", n.id, x, y, w, h, hit);
    if (alone) X.card(x, y, w, h, "surface_container_high", 24);
    else { roundedRect(X.cr, x, y, w, h, 18); setSource(X.cr, X.app.color("on_surface"), 0.05); cairo_fill(X.cr); }
    if (X.hot(hit)) { roundedRect(X.cr, x, y, w, h, alone ? 24 : 18); setSource(X.cr, X.app.color("on_surface"), 0.04); cairo_fill(X.cr); }
    if (picture) ntPicture(X, n, x + 12, y + 12, 42);
    double ty = y + 12;
    const std::string when = (g_dashNt.fresh.count(n.id) ? "●  " : "") + ntAgo(n.time);
    if (alone) { X.textIn(notifAppLabel(n) + "  ·  " + when, 12, false, tx, ty + 9, "on_surface_variant", tw); ty += headH; }
    const double ww = alone ? 0 : clkTextWidth(X.L, when, 11, false) + 10;
    X.textIn(n.summary, 14, true, tx, ty + 10, "on_surface", tw - ww);
    if (!alone) X.text(when, 11, false, tx, ty + 10, "on_surface_variant", 1, tw, 2);
    ntBody(X, n, tx, ty + 23, tw, true);
    double bx = tx;
    for (const auto& [key, name] : actions) {
        const double bw = std::min(180.0, clkTextWidth(X.L, name, 12, true) + 28.0);
        if (bx + bw > x + w - 12) break;
        int id = 0;
        ntHit(X, V, NtAction, key, n.id, bx, y + h - 42, bw, 30, id);
        roundedRect(X.cr, bx, y + h - 42, bw, 30, X.down(id) ? 9 : 15);
        setSource(X.cr, X.app.color("secondary_container"));
        cairo_fill_preserve(X.cr);
        setSource(X.cr, X.app.color("on_secondary_container"), X.hot(id) ? 0.1 : 0);
        cairo_fill(X.cr);
        X.textIn(name, 12, true, bx + 14, y + h - 27, "on_secondary_container", bw - 26);
        bx += bw + 8;
    }
    ntCross(X, V, NtDrop, "", n.id, x + w - 26, y + 26);
    return h;
}

void dashNotificationsPaint(DashCtx& X) {
    App& app = X.app;
    DashNt& S = g_dashNt;
    cairo_t* cr = X.cr;
    const bool dnd = app.cfg.doNotDisturb != 0;
    S.hits.clear();
    S.shown = ntSignature(app);

    const std::string count = std::to_string(app.notifs.size());
    const size_t fresh = static_cast<size_t>(std::count_if(app.notifs.begin(), app.notifs.end(), [&](const Notif& n) { return S.fresh.count(n.id) > 0; }));
    shapePath(cr, "Cookie9Sided", 0, 0, 46);
    setSource(cr, app.color(app.notifs.empty() ? "surface_container_highest" : "primary"));
    cairo_fill(cr);
    X.text(count, count.size() > 2 ? 14 : 18, true, 0, 23, app.notifs.empty() ? "on_surface_variant" : "on_primary", 1, 46, 1);
    X.text(i18n::tr(app.notifs.empty() ? "All caught up" : app.notifs.size() == 1 ? "notification" : "notifications"), 18, true, 58, fresh || dnd ? 14 : 23, "on_surface");
    if (fresh || dnd) X.text(dnd ? i18n::tr("Do not disturb is on") : std::to_string(fresh) + " " + i18n::tr("new"), 12, false, 58, 35, dnd ? "primary" : "on_surface_variant");

    const std::string quiet = i18n::tr("Do not disturb");
    const double sw = 48, qw = clkTextWidth(X.L, quiet, 13, true) + 42 + sw + 22, qx = X.w - qw;  // the switch of Material 3
    X.hit(kNtDnd, qx, 2, qw, 42);
    X.card(qx, 2, qw, 42, X.hot(kNtDnd) ? "surface_container_highest" : "surface_container_high", 21);
    drawIcon(cr, dnd ? "bell-off" : "bell", qx + 14, 14, 18, app.color(dnd ? "primary" : "on_surface_variant"), dnd);
    X.text(quiet, 13, true, qx + 40, 23, "on_surface");
    const double kx = X.w - 10 - sw;
    roundedRect(cr, kx, 9, sw, 28, 14);
    setSource(cr, app.color(dnd ? "primary" : "surface_container_highest"));
    cairo_fill_preserve(cr);
    setSource(cr, app.color("on_surface"), dnd ? 0 : 0.12);
    cairo_fill(cr);
    const double kr = X.down(kNtDnd) ? 12 : dnd ? 10 : 7;
    cairo_new_path(cr);
    cairo_arc(cr, dnd ? kx + sw - 14 : kx + 14, 23, kr, 0, 2 * M_PI);
    setSource(cr, app.color(dnd ? "on_primary" : "on_surface_variant"));
    cairo_fill(cr);
    if (!app.notifs.empty()) {
        const std::string clear = i18n::tr("Clear all");
        const double cw = clkTextWidth(X.L, clear, 13, true) + 54, cx = qx - 8 - cw;
        X.hit(kNtClear, cx, 2, cw, 42);
        roundedRect(cr, cx, 2, cw, 42, X.down(kNtClear) ? 12 : 21);
        setSource(cr, app.color("secondary_container"));
        cairo_fill_preserve(cr);
        setSource(cr, app.color("on_secondary_container"), X.hot(kNtClear) ? 0.1 : 0);
        cairo_fill(cr);
        drawIcon(cr, "delete_sweep", cx + 14, 14, 18, app.color("on_secondary_container"), true);
        X.text(clear, 13, true, cx + 38, 23, "on_secondary_container");
    }

    const NtView V{kNtHead, X.h};
    const double view = V.bottom - V.top;
    if (app.notifs.empty()) {
        S.max = S.scroll = 0;
        shapePath(cr, "Clover8Leaf", X.w / 2 - 62, V.top + 48, 124);
        setSource(cr, app.color("secondary_container"));
        cairo_fill(cr);
        drawIcon(cr, dnd ? "bell-off" : "bell", X.w / 2 - 26, V.top + 84, 52, app.color("on_secondary_container"), true);
        X.text(i18n::tr("Nothing here"), 18, true, 0, V.top + 206, "on_surface", 1, X.w, 1);
        X.text(i18n::tr("New notifications wait here until you dismiss them"), 13, false, 0, V.top + 230, "on_surface_variant", 1, X.w, 1);
    } else {
        std::vector<std::pair<std::string, std::vector<const Notif*>>> groups;
        for (const Notif& n : app.notifs) {
            const std::string name = notifAppLabel(n);
            auto g = std::find_if(groups.begin(), groups.end(), [&](const auto& a) { return a.first == name; });
            if (g == groups.end()) g = groups.insert(groups.end(), {name, {}});
            g->second.push_back(&n);
        }
        cairo_save(cr);
        cairo_rectangle(cr, 0, V.top, X.w, view);
        cairo_clip(cr);
        cairo_push_group(cr);
        const double off = S.scroll + S.band.over;
        double y = V.top - off;
        for (const auto& [name, list] : groups) {
            if (list.size() == 1) { y += ntItem(X, V, *list[0], 0, y, X.w, true, true) + 8; continue; }
            const Notif& last = *list[0];
            const bool open = S.open.count(name) > 0;
            double h = 68;
            if (open) for (const Notif* n : list) h += ntItem(X, V, *n, 0, 0, X.w - 16, false, false) + 6;
            if (open) h += 4;
            X.card(0, y, X.w, h, "surface_container_high", 26);
            int hit = 0;
            ntHit(X, V, NtGroup, name, 0, 0, y, X.w, 68, hit);
            if (X.hot(hit)) { roundedRect(cr, 0, y, X.w, 68, 26); setSource(cr, app.color("on_surface"), 0.05); cairo_fill(cr); }
            ntPicture(X, last, 12, y + 13, 42);
            const int nw = X.textIn(name, 15, true, 66, y + 24, "on_surface", 300);
            const std::string many = std::to_string(list.size());
            const double pw = clkTextWidth(X.L, many, 12, true) + 16;
            const bool some = std::any_of(list.begin(), list.end(), [&](const Notif* n) { return S.fresh.count(n->id) > 0; });
            roundedRect(cr, 74 + nw, y + 14, pw, 20, 10);
            setSource(cr, app.color(some ? "primary" : "secondary_container"));
            cairo_fill(cr);
            X.text(many, 12, true, 74 + nw, y + 24, some ? "on_primary" : "on_secondary_container", 1, pw, 1);
            X.text(ntAgo(last.time), 12, false, 74 + nw + pw + 10, y + 24, "on_surface_variant");
            X.textIn(open ? i18n::tr("Tap to fold") : last.body.empty() ? last.summary : last.summary + "  ·  " + stripMarkup(last.body), 13, false, 66, y + 45, "on_surface_variant", X.w - 66 - 96);
            cairo_new_path(cr);
            cairo_arc(cr, X.w - 62, y + 34, 15, 0, 2 * M_PI);
            setSource(cr, app.color("secondary_container"));
            cairo_fill(cr);
            drawIcon(cr, open ? "alt-arrow-up" : "alt-arrow-down", X.w - 70, y + 26, 16, app.color("on_secondary_container"), true);
            ntCross(X, V, NtDropGroup, name, 0, X.w - 26, y + 34);
            if (open) {
                double iy = y + 66;
                for (const Notif* n : list) iy += ntItem(X, V, *n, 8, iy, X.w - 16, false, true) + 6;
            }
            y += h + 8;
        }
        S.max = std::max(0.0, y + off - 8 - V.bottom);
        cairo_pop_group_to_source(cr);
        cairo_pattern_t* edge = cairo_pattern_create_linear(0, V.top, 0, V.bottom);  // the ends of a longer list fade out
        const double fade = 26 / view, a = std::clamp(1 - off / 26, 0.0, 1.0), b = std::clamp(1 - (S.max - off) / 26, 0.0, 1.0);
        cairo_pattern_add_color_stop_rgba(edge, 0, 0, 0, 0, a);
        cairo_pattern_add_color_stop_rgba(edge, fade, 0, 0, 0, 1);
        cairo_pattern_add_color_stop_rgba(edge, 1 - fade, 0, 0, 0, 1);
        cairo_pattern_add_color_stop_rgba(edge, 1, 0, 0, 0, b);
        cairo_mask(cr, edge);
        cairo_pattern_destroy(edge);
        cairo_restore(cr);
        if (S.scroll > S.max) { S.scroll = S.max; g_dash.dirty = true; }
    }

    if (!S.gone.empty()) {
        const std::string said = S.gone.size() == 1 ? i18n::tr("Notification dismissed") : std::to_string(S.gone.size()) + " " + i18n::tr("notifications dismissed"), undo = i18n::tr("Undo");
        const double uw = clkTextWidth(X.L, undo, 13, true) + 28, w = clkTextWidth(X.L, said, 13, false) + 20 + 16 + uw + 6, x = (X.w - w) / 2, y = X.h - 48;
        roundedRect(cr, x, y, w, 44, 22);
        setSource(cr, app.color("inverse_surface"));
        cairo_fill(cr);
        X.text(said, 13, false, x + 20, y + 22, "inverse_on_surface");
        X.hit(kNtUndo, x + w - uw - 6, y + 6, uw, 32);
        roundedRect(cr, x + w - uw - 6, y + 6, uw, 32, 16);
        setSource(cr, app.color("inverse_primary"), X.down(kNtUndo) ? 0.34 : X.hot(kNtUndo) ? 0.24 : 0.14);
        cairo_fill(cr);
        X.text(undo, 13, true, x + w - uw - 6, y + 22, "inverse_primary", 1, uw, 1);
    }
}

void dashNotificationsClick(App& app, int id, double, double, uint32_t button) {
    DashNt& S = g_dashNt;
    if (button != 0x110) return;
    if (id == kNtDnd) { setDoNotDisturb(app, !app.cfg.doNotDisturb); return; }
    if (id == kNtClear) { ntDismiss(app, [](const Notif&) { return true; }); return; }
    if (id == kNtUndo) { ntUndo(app); return; }
    if (id < kNtFirst || id - kNtFirst >= static_cast<int>(S.hits.size())) return;
    const DashNt::Hit hit = S.hits[static_cast<size_t>(id - kNtFirst)];
    if (hit.kind == NtGroup) { if (!S.open.erase(hit.text)) S.open.insert(hit.text); }
    else if (hit.kind == NtDropGroup) ntDismiss(app, [&](const Notif& n) { return notifAppLabel(n) == hit.text; });
    else if (hit.kind == NtDrop) ntDismiss(app, [&](const Notif& n) { return n.id == hit.id; });
    else {
        const Notif* n = findNotif(app, hit.id);
        const std::string key = hit.kind == NtAction ? hit.text : "default";
        if (!n || std::none_of(n->actions.begin(), n->actions.end(), [&](const auto& a) { return a.first == key; })) return;
        notifInvoke(app, hit.id, key);
        deleteNotif(app, hit.id);
        ntChanged(app);
        if (key == "default") retractIslandCard(app);  // (the app comes forward)
    }
}
bool dashNotificationsScroll(App&, int, int dir) {
    if (g_dashNt.max <= 0) return false;
    elasticWheel(g_dashNt.band, g_dashNt.scroll, g_dashNt.max, dir * 56.0);
    return true;
}
void ntLookAt(App& app) {  // the new ones are being read: the number on the bar goes away, as with the panel
    const size_t n = std::min(app.notifs.size(), static_cast<size_t>(std::max(0, app.notifCount)));
    for (size_t i = 0; i < n; i++) g_dashNt.fresh.insert(app.notifs[i].id);
    app.notifCount = 0;
    if (n) drawAll(app);
}
bool dashNotificationsTick(App& app) {
    DashNt& S = g_dashNt;
    if (app.notifCount > 0) ntLookAt(app);
    if (!S.gone.empty() && std::chrono::steady_clock::now() >= S.goneUntil) { ntForget(app); return true; }
    g_dash.pollMs = S.band.over != 0 ? 16 : 100;
    return S.band.step() || S.shown != ntSignature(app);
}
void dashNotificationsShow(App& app, bool on) {
    DashNt& S = g_dashNt;
    if (!on) { ntForget(app); S.fresh.clear(); return; }
    S.scroll = 0;
    S.band.reset();
    for (size_t i = 0; i < app.notifs.size(); i++) if (app.notifs[i].popup) dismissNotif(app, app.notifs[i].id, 2);
    ntLookAt(app);
}
const DashTab kDashNotifications{"notifications", "bell", "Notifications", 720, 388, dashNotificationsPaint, dashNotificationsClick, nullptr, dashNotificationsScroll, nullptr, dashNotificationsTick, dashNotificationsShow};
