// Dashboard > Controls: quick settings in the manner of a Pixel phone. A tile that is on is filled and squarer; the pencil lets one move and hide
// tiles. Everything goes through what the control centre and the bar already use for it.
struct CtTile { const char* id; bool wide; const char *icon, *name; };
constexpr CtTile kCtTiles[] = {
    {"wifi", true, "wi-fi-router", "Wi-Fi"}, {"bluetooth", true, "bluetooth", "Bluetooth"}, {"power", true, "bolt", "Power profile"}, {"dnd", false, "bell-off", "Do not disturb"},
    {"night", false, "moon-stars", "Night light"}, {"dark", false, "moon", "Dark theme"}, {"awake", false, "cup-hot", "Keep awake"}, {"mic", false, "microphone", "Mute mic"},
    {"record", false, "videocamera-record", "Record"}, {"screenshot", false, "camera", "Screenshot"}, {"picker", false, "pipette", "Pick colour"}, {"keyboard", false, "keyboard", "Keyboard"},
    {"game", false, "gamepad", "Game overlay"}, {"song", false, "music-notes", "Find song"}, {"translate", false, "text-square", "Translate"}};
constexpr int kCtCount = static_cast<int>(std::size(kCtTiles));
struct CtState { std::string sub; const char* icon = nullptr; bool on = false, here = true; };
struct DashCt {
    std::vector<std::pair<int, bool>> order;  // tile, hidden
    std::array<Rect, kCtCount> at{};          // where each one was drawn
    std::array<double, kCtCount> lit{};       // 0 off .. 1 on, follows the state
    bool edit = false, moved = false;
    int held = -1;                            // the tile that is being moved
    int seg = 0, appDrag = -1, appPct = 0;    // appDrag: the number of the stream
    double scroll = 0, max = 0;
    std::chrono::steady_clock::time_point nextStatus{}, nextList{}, sent{}, armed{};
    std::string shown;
    std::future<std::string> profile;
};
DashCt g_dashCt;
enum { kCtBright = 1, kCtVol = 2, kCtMute = 3, kCtLock = 5, kCtLogout = 6, kCtPower = 7, kCtEdit = 8, kCtTile = 20, kCtSeg = 50, kCtRow = 100, kCtAppMute = 400, kCtAppVol = 700 };
constexpr double kCtW = 828, kCtH = 438, kCtLeft = 476, kCtCell = 113, kCtRowH = 70, kCtGap = 8, kCtRightX = kCtLeft + 16, kCtRightW = kCtW - kCtRightX, kCtListY = 188;
std::string ctFile() { return stateDir() + "/dash-tiles.txt"; }

// "wifi,-dnd,...": the order, a "-" hides. What it does not name comes after, so a new tile shows up.
std::vector<std::pair<int, bool>> ctOrder(const std::string& text) {
    std::vector<std::pair<int, bool>> out;
    std::set<int> named;
    std::istringstream in(text);
    for (std::string id; std::getline(in, id, ',');) {
        const bool hidden = !id.empty() && id[0] == '-';
        if (hidden) id.erase(0, 1);
        for (int i = 0; i < kCtCount; i++) if (id == kCtTiles[i].id && named.insert(i).second) out.push_back({i, hidden});
    }
    for (int i = 0; i < kCtCount; i++) if (!named.count(i)) out.push_back({i, false});
    return out;
}
void ctSave() {
    std::string text;
    for (const auto& [tile, hidden] : g_dashCt.order) text += (text.empty() ? "" : ",") + std::string(hidden ? "-" : "") + kCtTiles[tile].id;
    std::error_code ec;
    std::filesystem::create_directories(stateDir(), ec);
    { std::ofstream f(ctFile() + ".tmp", std::ios::trunc); f << text << "\n"; if (!f.flush()) return; }
    std::filesystem::rename(ctFile() + ".tmp", ctFile(), ec);
}

CtState ctState(const App& app, int tile) {
    const ControlCenter& C = app.cc;
    const std::string id = kCtTiles[tile].id;
    const auto yes = [](bool on) { return CtState{i18n::tr(on ? "On" : "Off"), nullptr, on}; };
    if (id == "wifi" || id == "bluetooth") {
        const bool wifi = id == "wifi";
        const CcRadioJobs& jobs = wifi ? app.wifiJobs : app.btJobs;
        const std::string& st = ccPowerState(C, wifi);
        if (jobs.power.valid()) return {i18n::tr(jobs.wantOn ? "Turning on…" : "Turning off…"), nullptr, jobs.wantOn};
        if (!jobs.powerError.empty()) return {i18n::tr(jobs.powerError.c_str()), nullptr, st == "on"};
        if (!C.stamp && !C.radio.listStamp) return {"…"};
        if (st != "on" && st != "off") return wifi && app.netKind == "ethernet" ? CtState{i18n::tr("Ethernet"), "global", true} : CtState{i18n::tr("Not available"), nullptr, false, false};
        if (st == "off") return yes(false);
        if (wifi) return {C.wifiName.empty() ? i18n::tr("Not connected") : C.wifiName, nullptr, true};
        for (const CcDev& d : C.radio.devs) if (d.state == "connected") return {d.name + (d.battery >= 0 ? "  ·  " + std::to_string(d.battery) + "%" : ""), "bluetooth-wave", true};
        return {C.btName.empty() ? i18n::tr("On") : C.btName, nullptr, true};
    }
    if (id == "power") {
        const std::string& p = app.perfProfile;
        if (p.empty()) return {i18n::tr("Not available"), nullptr, false, false};
        return {i18n::tr(p == "performance" ? "Performance" : p == "balanced" ? "Balanced" : "Power saver"), p == "performance" ? "bolt" : p == "balanced" ? "playback-speed" : "leaf", p != "balanced"};
    }
    if (id == "dnd") return yes(app.cfg.doNotDisturb != 0);
    if (id == "night") {
        if (C.night == "absent") return {i18n::tr("Not available"), nullptr, false, false};
        return {i18n::tr(C.night == "on" ? "On" : C.night.rfind("auto", 0) == 0 ? "Automatic" : "Off"), nullptr, C.night == "on" || C.night == "autoon"};
    }
    if (id == "dark") return yes(app.cfg.colorMode == "dark");
    if (id == "awake") return yes(app.cfg.keepAwake != 0);
    if (id == "mic") return {i18n::tr(app.amenu.inMuted ? "Muted" : "Live"), nullptr, app.amenu.inMuted};
    if (id == "record") return {i18n::tr(app.recording ? "Stop" : "Start"), app.recording ? "stop-circle" : nullptr, app.recording};
    if (id == "keyboard") return yes(app.osk.surface != nullptr);
    return {};
}

void ctRound(DashCtx& X, double x, double y, double w, double h, double r, const char* role, double alpha = 1) {
    roundedRect(X.cr, x, y, w, h, std::min(r, h / 2));
    setSource(X.cr, X.app.color(role), alpha);
    cairo_fill(X.cr);
}
void ctPaintTile(DashCtx& X, int tile, bool hidden, const Rect& r) {
    const App& app = X.app;
    const DashCt& S = g_dashCt;
    const CtTile& T = kCtTiles[tile];
    const CtState st = ctState(app, tile);
    const double lit = S.lit[static_cast<size_t>(tile)];
    const int id = kCtTile + tile;
    const bool ghost = S.edit ? hidden : !st.here, down = X.down(id);
    const Color back = mixColor(app.color("primary"), app.color("surface_container_highest"), lit), ink = mixColor(app.color("on_primary"), app.color("on_surface"), lit);
    X.hit(id, r.x, r.y, r.w, r.h);
    roundedRect(X.cr, r.x, r.y, r.w, r.h, down ? 12 : 28 - 10 * lit);
    setSource(X.cr, back, ghost ? 0.4 : 1);
    cairo_fill_preserve(X.cr);
    setSource(X.cr, app.color("primary"), lit > 0.5 || ghost ? 0 : 0.07);
    cairo_fill_preserve(X.cr);
    setSource(X.cr, ink, down ? 0.12 : X.hot(id) ? 0.06 : 0);
    cairo_fill(X.cr);
    const std::string name = i18n::tr(T.name);
    const double alpha = ghost ? 0.45 : 1;
    const auto text = [&](const std::string& s, double px, bool bold, double x, double cy, double w, double a, int align) {
        pango_layout_set_width(X.L, static_cast<int>(w * PANGO_SCALE));
        pango_layout_set_ellipsize(X.L, PANGO_ELLIPSIZE_END);
        clkText(X.cr, X.L, s, px, bold, x, cy, ink, a * alpha, w, align);
        pango_layout_set_width(X.L, -1);
        pango_layout_set_ellipsize(X.L, PANGO_ELLIPSIZE_NONE);
    };
    const char* icon = st.icon ? st.icon : T.icon;
    if (T.wide) {
        roundedRect(X.cr, r.x + 12, r.y + 13, 44, 44, 22 - 8 * lit);
        setSource(X.cr, ink, 0.12);
        cairo_fill(X.cr);
        drawIcon(X.cr, icon, r.x + 23, r.y + 24, 22, mixColor(ink, back, alpha), st.on);
        text(name, 14, true, r.x + 66, r.y + 26, r.w - 78, 1, 0);
        text(st.sub, 12, false, r.x + 66, r.y + 45, r.w - 78, 0.8, 0);
    } else {
        drawIcon(X.cr, icon, r.x + r.w / 2 - 11, r.y + (st.sub.empty() ? 13 : 8), 22, mixColor(ink, back, alpha), st.on);
        text(name, 12, true, r.x + 5, r.y + (st.sub.empty() ? 48 : 41), r.w - 10, 1, 1);
        if (!st.sub.empty()) text(st.sub, 11, false, r.x + 5, r.y + 56, r.w - 10, 0.75, 1);
    }
    if (!S.edit) return;
    cairo_new_path(X.cr);
    cairo_arc(X.cr, r.x + r.w - 13, r.y + 13, 10, 0, 2 * M_PI);
    setSource(X.cr, app.color(hidden ? "tertiary" : "error"));
    cairo_fill(X.cr);
    drawIcon(X.cr, hidden ? "add-circle" : "minus-circle", r.x + r.w - 21, r.y + 5, 16, app.color(hidden ? "on_tertiary" : "on_error"), false);
}
void ctPaintTiles(DashCtx& X) {
    DashCt& S = g_dashCt;
    std::array<std::array<bool, 4>, 8> used{};
    for (Rect& r : S.at) r = {};
    int shown = 0;
    for (const auto& [tile, hidden] : S.order) {
        if (hidden && !S.edit) continue;
        shown++;
        const int span = kCtTiles[tile].wide ? 2 : 1;
        for (size_t k = 0; k < 32; k++) {  // the first hole that is large enough
            const size_t row = k / 4, col = k % 4;
            if (col + span > 4 || used[row][col] || (span == 2 && used[row][col + 1])) continue;
            for (int i = 0; i < span; i++) used[row][col + i] = true;
            S.at[static_cast<size_t>(tile)] = {col * (kCtCell + kCtGap), row * (kCtRowH + kCtGap), span * kCtCell + (span - 1) * kCtGap, kCtRowH};
            break;
        }
        if (tile != S.held || !S.moved) ctPaintTile(X, tile, hidden, S.at[static_cast<size_t>(tile)]);
    }
    if (S.held >= 0 && S.moved) {  // the one in the hand is on top, a little larger
        const Rect r = S.at[static_cast<size_t>(S.held)];
        cairo_save(X.cr);
        cairo_translate(X.cr, r.x + r.w / 2, r.y + r.h / 2);
        cairo_scale(X.cr, 1.05, 1.05);
        cairo_translate(X.cr, -r.x - r.w / 2, -r.y - r.h / 2);
        for (const auto& [tile, hidden] : S.order) if (tile == S.held) ctPaintTile(X, tile, hidden, r);
        cairo_restore(X.cr);
    }
    if (!shown) X.text(i18n::tr("Every tile is hidden: the pencil brings them back"), 13, false, 0, 140, "on_surface_variant", 1, kCtLeft, 1);
}

// The thick slider of Material 3 Expressive: the handle is a bar with a gap on both sides.
void ctSlider(DashCtx& X, int id, double y, const char* icon, double f, const std::string& value, const char* fill, bool dim) {
    const double x = kCtRightX, w = kCtRightW, h = 56, hx = x + 48 + (w - 56) * std::clamp(f, 0.0, 1.0);
    const App& app = X.app;
    X.hit(id, x, y, w, h);
    cairo_save(X.cr);
    cairo_rectangle(X.cr, x, y, hx - 7 - x, h);
    cairo_clip(X.cr);
    ctRound(X, x, y + 4, w, h - 8, 18, fill, dim ? 0.45 : 1);
    cairo_restore(X.cr);
    if (hx + 7 < x + w) {
        cairo_save(X.cr);
        cairo_rectangle(X.cr, hx + 7, y, x + w - hx - 7, h);
        cairo_clip(X.cr);
        ctRound(X, x, y + 4, w, h - 8, 18, "secondary_container");
        cairo_restore(X.cr);
    }
    const double hw = X.down(id) ? 3 : 5;
    ctRound(X, hx - hw / 2, y, hw, h, hw / 2, fill);
    drawIcon(X.cr, icon, x + 12, y + 17, 22, app.color("on_primary"), true);
    const double vw = clkTextWidth(X.L, value, 14, true);
    if (hx + 14 + vw + 14 < x + w) X.text(value, 14, true, x + w - 14 - vw, y + h / 2, "on_secondary_container");
    else X.text(value, 14, true, hx - 14 - vw, y + h / 2, "on_primary");
}

void ctList(DashCtx& X) {
    App& app = X.app;
    DashCt& S = g_dashCt;
    AudioMenu& A = app.amenu;
    const double x = kCtRightX, w = kCtRightW, top = kCtListY, bottom = kCtH - 6;
    X.card(x, 128, w, kCtH - 128, "surface_container_high", 28);
    const char* names[] = {"Output", "Input", "Apps"};
    const double sw = (w - 16 - 8) / 3;
    for (int i = 0; i < 3; i++) {  // connected buttons: the chosen one is round
        const double bx = x + 8 + i * (sw + 4);
        const int id = kCtSeg + i;
        X.hit(id, bx, 136, sw, 40);
        ctRound(X, bx, 136, sw, 40, X.down(id) ? 8 : S.seg == i ? 20 : 12, S.seg == i ? "primary" : "secondary_container");
        ctRound(X, bx, 136, sw, 40, S.seg == i ? 20 : 12, "on_surface", X.hot(id) && S.seg != i ? 0.08 : 0);
        X.textIn(i18n::tr(names[i]), 13, true, bx + 4, 156, S.seg == i ? "on_primary" : "on_secondary_container", sw - 8, 1, 1);
    }
    std::vector<size_t> rows;
    if (S.seg == 2) for (size_t i = 0; i < A.apps.size(); i++) rows.push_back(i);
    else for (size_t i = 0; i < A.devs.size(); i++) if (A.devs[i].sink == (S.seg == 0)) rows.push_back(i);
    if (rows.empty()) {
        S.max = S.scroll = 0;
        X.textIn(i18n::tr(!A.loaded ? "Loading…" : S.seg == 2 ? "No app is playing sound" : "No device"), 13, false, x + 16, (top + bottom) / 2, "on_surface_variant", w - 32, 1, 1);
        return;
    }
    const double rowH = S.seg == 2 ? 56 : 52;
    S.max = std::max(0.0, rows.size() * rowH - (bottom - top));
    S.scroll = std::clamp(S.scroll, 0.0, S.max);
    cairo_save(X.cr);
    roundedRect(X.cr, x + 6, top - 4, w - 12, bottom - top + 4, 22);
    cairo_clip(X.cr);
    const auto hit = [&](int id, double hx, double hy, double hw, double hh) {
        const double a = std::max(hy, top), b = std::min(hy + hh, bottom);
        if (b > a) X.hit(id, hx, a, hw, b - a);
    };
    for (size_t k = 0; k < rows.size() && k < 290; k++) {
        const double y = top + k * rowH - S.scroll;
        const int i = static_cast<int>(rows[k]);
        if (y > bottom || y + rowH < top) continue;
        if (S.seg != 2) {
            const AudioDevice& d = A.devs[rows[k]];
            const int id = kCtRow + i;
            const char* ink = d.isDefault ? "on_secondary_container" : "on_surface";
            hit(id, x + 8, y, w - 16, rowH - 4);
            if (d.isDefault) ctRound(X, x + 8, y, w - 16, rowH - 4, 18, "secondary_container");
            ctRound(X, x + 8, y, w - 16, rowH - 4, 18, "on_surface", X.down(id) ? 0.12 : X.hot(id) ? 0.06 : 0);
            drawIcon(X.cr, d.icon.empty() ? "speaker" : d.icon, x + 20, y + 13, 22, app.color(d.isDefault ? "primary" : "on_surface_variant"), d.isDefault);
            const bool sub = !d.sub.empty();
            const double tw = w - 54 - 16 - (d.isDefault ? 32 : 8);
            X.textIn(d.title, 13, true, x + 54, y + (sub ? 16 : 24), ink, tw);
            if (sub) X.textIn(d.sub, 11, false, x + 54, y + 33, ink, tw, 0.7);
            if (d.isDefault) drawIcon(X.cr, "check-circle", x + w - 40, y + 14, 20, app.color("primary"), true);
            continue;
        }
        const AudioApp& a = A.apps[rows[k]];
        const int pct = S.appDrag == a.index ? S.appPct : a.vol;
        hit(kCtAppMute + i, x + 12, y + 6, 40, 40);
        ctRound(X, x + 12, y + 6, 40, 40, a.muted ? 12 : 20, a.muted ? "error_container" : "secondary_container");
        ctRound(X, x + 12, y + 6, 40, 40, 20, "on_surface", X.hot(kCtAppMute + i) ? 0.08 : 0);
        if (a.muted) drawIcon(X.cr, "volume-cross", x + 22, y + 16, 20, app.color("on_error_container"), true);
        else if (auto icon = amAppIcon(app, a.icon)) paintPictureBox(X.cr, icon.get(), x + 20, y + 14, 24);
        else drawIcon(X.cr, "volume-loud", x + 22, y + 16, 20, app.color("on_secondary_container"), true);
        const double sx = x + 62, bw = w - 62 - 18;
        X.textIn(a.name, 12, true, sx, y + 14, "on_surface", bw - 46, a.corked ? 0.6 : 1);
        X.text(std::to_string(pct) + "%", 12, false, sx, y + 14, "on_surface_variant", 1, bw, 2);
        hit(kCtAppVol + i, sx - 6, y + 24, bw + 12, 26);
        const double f = std::clamp(volFrac(app, pct), 0.0, 1.0), hx = sx + 2 + (bw - 4) * f;
        ctRound(X, sx, y + 30, bw, 12, 6, "secondary_container");
        if (hx - 5 > sx) ctRound(X, sx, y + 30, hx - 5 - sx, 12, 6, volLoud(pct) ? "error" : "primary", a.muted ? 0.4 : 1);
        ctRound(X, hx - 5, y + 28, 10, 16, 0, "surface_container_high");
        ctRound(X, hx - 2, y + 26, 4, 20, 2, volLoud(pct) ? "error" : "primary");
    }
    cairo_restore(X.cr);
}

std::string ctSignature(const App& app) {
    const AudioMenu& A = app.amenu;
    std::string s = std::to_string(app.volume) + (app.muted ? "m" : "") + "|" + std::to_string(app.brightness) + (app.brightFailed ? "f" : "") + (A.loaded ? "l" : "");
    for (int i = 0; i < kCtCount; i++) { const CtState t = ctState(app, i); s += t.sub + (t.on ? "+" : "-") + (t.here ? "" : "x"); }
    for (const auto& d : A.devs) s += d.target + d.extra + (d.isDefault ? "*" : "") + d.title + d.sub;
    for (const auto& a : A.apps) s += std::to_string(a.index) + ":" + std::to_string(a.vol) + (a.muted ? "m" : "") + (a.corked ? "c" : "") + a.name;
    return s + (g_dashCt.armed != std::chrono::steady_clock::time_point{} ? "!" : "");
}

void dashControlsPaint(DashCtx& X) {
    App& app = X.app;
    DashCt& S = g_dashCt;
    S.shown = ctSignature(app);
    ctPaintTiles(X);
    const bool arm = S.armed != std::chrono::steady_clock::time_point{};
    double x = 0;
    const double by = kCtH - 44;
    const auto button = [&](int id, const char* icon, const std::string& name, const char* role, const char* ink) {
        const double w = 24 + 22 + 8 + clkTextWidth(X.L, name, 13, true) + 12;
        X.hit(id, x, by, w, 44);
        ctRound(X, x, by, w, 44, X.down(id) ? 12 : 22, role);
        ctRound(X, x, by, w, 44, X.down(id) ? 12 : 22, ink, X.hot(id) ? 0.08 : 0);
        drawIcon(X.cr, icon, x + 16, by + 12, 20, app.color(ink), true);
        X.text(name, 13, true, x + 44, by + 22, ink);
        x += w + 8;
    };
    if (S.edit) X.textIn(i18n::tr("Tap a tile to hide it, drag to move it"), 13, false, 4, by + 22, "on_surface_variant", 340);
    else {
        button(kCtLock, "lock", i18n::tr("Lock"), "secondary_container", "on_secondary_container");
        button(kCtLogout, "logout-2", i18n::tr(arm ? "Sure?" : "Log out"), arm ? "error" : "secondary_container", arm ? "on_error" : "on_secondary_container");
        button(kCtPower, "power", i18n::tr("Power"), "secondary_container", "on_secondary_container");
    }
    const std::string edit = i18n::tr(S.edit ? "Done" : "Edit");
    x = kCtLeft - (24 + 22 + 8 + clkTextWidth(X.L, edit, 13, true) + 12);
    button(kCtEdit, S.edit ? "check-circle" : "pen-2", edit, S.edit ? "primary" : "surface_container_highest", S.edit ? "on_primary" : "on_surface");

    const double b = std::max(0, app.brightness) / 100.0;
    ctSlider(X, kCtBright, 0, b > 0.5 ? "sun" : "sun-2", b, app.brightFailed ? i18n::tr("Not available") : app.brightness < 0 ? "…" : std::to_string(app.brightness) + "%", "primary", app.brightness < 0);
    ctSlider(X, kCtVol, 64, app.muted || app.volume == 0 ? "volume-cross" : app.volume < 50 ? "volume-small" : "volume-loud", volFrac(app, app.volume), app.muted ? i18n::tr("Muted") : std::to_string(app.volume) + "%", volLoud(app.volume) && !app.muted ? "error" : "primary", app.muted);
    X.hit(kCtMute, kCtRightX, 64, 44, 56);
    ctList(X);
}

void ctVolume(App& app, double f, bool done) {
    const int v = std::min(volFromFrac(app, f), app.cfg.volumeMax);
    const auto now = std::chrono::steady_clock::now();
    if (!done && (v == app.volume || now - g_dashCt.sent < std::chrono::milliseconds(90))) { app.volume = v; return; }
    app.volume = v;
    g_dashCt.sent = now;
    const std::string pct = std::to_string(v) + "%";
    runDetached({"wpctl", "set-volume", "-l", volLimit(app).c_str(), "@DEFAULT_AUDIO_SINK@", pct.c_str()});
}
void ctMoveTile(double x, double y) {
    DashCt& S = g_dashCt;
    for (int i = 0; i < kCtCount; i++) {
        if (i == S.held || !S.at[static_cast<size_t>(i)].contains(x, y)) continue;
        const auto find = [&](int tile) { return std::find_if(S.order.begin(), S.order.end(), [&](const auto& o) { return o.first == tile; }); };
        const auto from = find(S.held), to = find(i);
        if (from < to) std::rotate(from, from + 1, to + 1); else std::rotate(to, from, from + 1);
        S.moved = true;
        return;
    }
}
void dashControlsDrag(App& app, int id, double x, double y, bool done) {
    DashCt& S = g_dashCt;
    AudioMenu& A = app.amenu;
    const double f = std::clamp((x - kCtRightX - 48) / (kCtRightW - 56), 0.0, 1.0);
    if (id == kCtBright && !done) changeBrightness(app, 0, static_cast<int>(std::lround(f * 100)));
    else if (id == kCtVol) ctVolume(app, f, done);
    else if (id >= kCtTile && id < kCtTile + kCtCount && S.edit) {
        if (S.held < 0) { S.held = id - kCtTile; S.moved = false; }
        const Rect own = S.at[static_cast<size_t>(S.held)];
        if (!done && !own.contains(x, y)) ctMoveTile(x, y);
        if (done) { S.held = -1; if (S.moved) ctSave(); }
    }
    else if (id >= kCtAppVol) {
        const size_t i = static_cast<size_t>(id - kCtAppVol);
        if (S.appDrag < 0 && i < A.apps.size()) S.appDrag = A.apps[i].index;
        S.appPct = std::min(volFromFrac(app, (x - kCtRightX - 64) / (kCtRightW - 84)), app.cfg.volumeMax);
        if (!done) return;
        for (AudioApp& a : A.apps) if (a.index == S.appDrag) {
            a.vol = S.appPct;
            const std::string idx = std::to_string(a.index), pct = std::to_string(a.vol) + "%";
            runDetached({"pactl", "set-sink-input-volume", idx.c_str(), pct.c_str()});
        }
        S.appDrag = -1;
    }
}

void ctTileClick(App& app, int tile, double x) {
    DashCt& S = g_dashCt;
    const std::string id = kCtTiles[tile].id;
    if (!ctState(app, tile).here) return;
    if (id == "wifi" || id == "bluetooth") {  // the picture switches it, the rest shows the networks or devices
        const bool wifi = id == "wifi", known = ccPowerState(app.cc, wifi) == "on" || ccPowerState(app.cc, wifi) == "off";
        if (known && x < S.at[static_cast<size_t>(tile)].x + 60) { ccToggleRadio(app, wifi); return; }
        if (!known) return;
        closeIslandCard(app);
        ccOpenPage(app, wifi ? CcPageWifi : CcPageBt);
    }
    else if (id == "power") quickAction(app, kQaPerf);
    else if (id == "dnd") setDoNotDisturb(app, !app.cfg.doNotDisturb);
    else if (id == "night") { ccRunScript("toggle", "night"); S.nextStatus = std::chrono::steady_clock::now() + std::chrono::seconds(1); }
    else if (id == "dark") quickAction(app, kQaDark);
    else if (id == "awake") { app.cfg.keepAwake = app.cfg.keepAwake ? 0 : 1; saveConfig(app); setKeepAwake(app, app.cfg.keepAwake); }
    else if (id == "mic") { app.micMuted = app.amenu.inMuted; quickAction(app, kQaMic); app.amenu.inMuted = app.micMuted; drawAll(app); }
    else if (id == "keyboard") quickAction(app, kQaOsk);
    else if (id == "record" && app.recording) { quickAction(app, kQaRecord); drawAll(app); }
    else {  // these need the screen without the card
        const bool wasOpen = app.ic.open();
        closeIslandCard(app);
        if (wasOpen && (id == "translate" || id == "screenshot" || id == "record")) { wl_display_flush(app.display); usleep(260000); }  // (they take a picture: the card has to be gone from the screen)
        if (id == "game") toggleGame(app);
        else if (id == "song") openFindSong(app, false);
        else if (id == "translate") openTranslate(app);
        else quickAction(app, id == "record" ? kQaRecord : id == "screenshot" ? kQaScreenshot : kQaPicker);
    }
}
void dashControlsClick(App& app, int id, double x, double, uint32_t button) {
    DashCt& S = g_dashCt;
    AudioMenu& A = app.amenu;
    if (button != 0x110) return;
    const bool sure = S.armed != std::chrono::steady_clock::time_point{};
    S.armed = {};
    if (id == kCtMute) { runDetached({"wpctl", "set-mute", "@DEFAULT_AUDIO_SINK@", "toggle"}); app.muted = !app.muted; drawAll(app); }
    else if (id == kCtLock) { closeIslandCard(app); powerRunAction(0); }
    else if (id == kCtLogout) { if (sure) { closeIslandCard(app); powerRunAction(1); } else S.armed = std::chrono::steady_clock::now() + std::chrono::seconds(4); }
    else if (id == kCtPower) { retractIslandCard(app); openPowerMenu(app); }
    else if (id == kCtEdit) S.edit = !S.edit;
    else if (id >= kCtTile && id < kCtTile + kCtCount) {
        if (!S.edit) { ctTileClick(app, id - kCtTile, x); return; }
        if (S.moved) { S.moved = false; return; }
        for (auto& [tile, hidden] : S.order) if (tile == id - kCtTile) hidden = !hidden;
        ctSave();
    }
    else if (id >= kCtSeg && id < kCtSeg + 3) { S.seg = id - kCtSeg; S.scroll = 0; }
    else if (id >= kCtRow && id < kCtAppMute) {
        if (static_cast<size_t>(id - kCtRow) >= A.devs.size()) return;
        amUseDevice(app, static_cast<size_t>(id - kCtRow));
        startAudioDevicesJob(app);
    }
    else if (id >= kCtAppMute && id < kCtAppVol) {
        if (static_cast<size_t>(id - kCtAppMute) >= A.apps.size()) return;
        AudioApp& a = A.apps[static_cast<size_t>(id - kCtAppMute)];
        a.muted = !a.muted;
        const std::string idx = std::to_string(a.index);
        runDetached({"pactl", "set-sink-input-mute", idx.c_str(), a.muted ? "1" : "0"});
    }
}
bool dashControlsScroll(App& app, int id, int dir) {
    DashCt& S = g_dashCt;
    if (id == kCtBright) { changeBrightness(app, dir > 0 ? -3 : 3, -1); return true; }
    if (id == kCtVol || id == kCtMute) { ctVolume(app, volFrac(app, std::clamp(app.volume + (dir > 0 ? -app.cfg.volumeStep : app.cfg.volumeStep), 0, app.cfg.volumeMax)), true); return true; }
    if ((id >= kCtSeg && id < kCtSeg + 3) || id >= kCtRow) {
        S.scroll = std::clamp(S.scroll + dir * 40.0, 0.0, S.max);
        return true;
    }
    return false;
}
bool dashControlsTick(App& app) {
    DashCt& S = g_dashCt;
    const auto now = std::chrono::steady_clock::now();
    if (now >= S.nextStatus) { S.nextStatus = now + std::chrono::seconds(6); ccRunScript("status"); }
    if (now >= S.nextList) { S.nextList = now + std::chrono::seconds(15); netbtRun("list"); }  // (the battery of the headphones)
    ccReadStatus(app);
    ccRadioRead(app);
    if (!app.cc.open()) { int ms = 0; ccRadioTick(app, now, ms); }  // (a switch that was asked for has an answer)
    if (dashReady(S.profile)) { const std::string p = S.profile.get(); if (!p.empty()) app.perfProfile = p; }
    if (S.armed != std::chrono::steady_clock::time_point{} && now >= S.armed) S.armed = {};
    bool moving = false;
    for (int i = 0; i < kCtCount; i++) {
        double& v = S.lit[static_cast<size_t>(i)];
        const CtState st = ctState(app, i);
        const double goal = st.on && st.here ? 1 : 0;
        if (v == goal) continue;
        v = std::abs(goal - v) < 0.02 || !g_animEnabled ? goal : v + (goal - v) * 0.3;
        moving = true;
    }
    g_dash.pollMs = moving ? 16 : 100;
    return moving || S.shown != ctSignature(app);
}
void dashControlsShow(App& app, bool on) {
    DashCt& S = g_dashCt;
    S.edit = S.moved = false;
    S.held = S.appDrag = -1;
    S.scroll = 0;
    S.armed = S.nextStatus = S.nextList = {};
    if (!on) return;
    if (S.order.empty()) {
        std::ifstream f(ctFile());
        std::string text;
        std::getline(f, text);
        S.order = ctOrder(text);
    }
    for (int i = 0; i < kCtCount; i++) { const CtState st = ctState(app, i); S.lit[static_cast<size_t>(i)] = st.on && st.here; }
    if (app.brightness < 0) brightnessFollowFocus(app);
    S.profile = dashJob(readPerfProfile);
    startAudioDevicesJob(app);
}
const DashTab kDashControls{"controls", "tuning", "Controls", kCtW, kCtH, dashControlsPaint, dashControlsClick, dashControlsDrag, dashControlsScroll, nullptr, dashControlsTick, dashControlsShow};

// ---- The same switches in the launcher
constexpr const char* kCtWords[kCtCount] = {"wifi wlan internet", "bluetooth bt", "power profile performance balanced", "do not disturb dnd silent", "night light blue", "dark light mode theme",
    "keep awake caffeine sleep", "mute mic microphone", "record screen recording", "screenshot", "pick color colour picker", "keyboard onscreen", "game overlay", "find song what is playing music recognize recognise identify shazam", "translate screen translator text"};
std::vector<ControlHit> controlRows(App& app, const std::string& query) {
    static std::chrono::steady_clock::time_point asked{};
    std::string q;
    for (const char c : lowerCopy(query)) if (c != '-') q += c;
    std::vector<std::string> typed;
    std::istringstream in(q);
    for (std::string w; in >> w;) typed.push_back(w);
    std::vector<ControlHit> out;
    if (q.size() < 2 || typed.empty()) return out;
    for (int i = 0; i < kCtCount; i++) {
        size_t begun = 0, whole = 0;
        for (const std::string& t : typed) {
            std::istringstream words(kCtWords[i]);
            bool starts = false, is = false;
            for (std::string w; words >> w;) { starts = starts || w.rfind(t, 0) == 0; is = is || w == t; }
            begun += starts;
            whole += is;
        }
        if (begun < typed.size()) continue;
        const std::string id = kCtTiles[i].id;
        const bool action = id == "record" || id == "screenshot" || id == "picker" || id == "game" || id == "keyboard" || id == "song" || id == "translate";
        if (out.empty() && std::chrono::steady_clock::now() - asked > std::chrono::seconds(6)) {  // (nobody looked lately: ask how things are)
            asked = std::chrono::steady_clock::now();
            dashControlsShow(app, true);
        }
        const CtState st = ctState(app, i);
        if (!st.here) continue;
        LauncherResult r;
        r.kind = ResControl;
        r.name = i18n::tr(kCtTiles[i].name);
        r.type = i18n::tr("Quick control") + std::string(st.sub.empty() ? "" : "  ·  " + st.sub);
        r.verb = i18n::tr(id == "power" ? "Next" : id == "record" ? (st.on ? "Stop" : "Start") : id == "mic" ? (st.on ? "Unmute" : "Mute") : action && !st.on ? "Open" : st.on ? "Turn off" : "Turn on");
        r.icon = st.icon ? st.icon : kCtTiles[i].icon;
        r.payload = id;
        r.terminal = action;
        out.push_back({r, whole == typed.size()});
    }
    return out;
}
void controlRun(App& app, const std::string& id) {
    for (int i = 0; i < kCtCount; i++)
        if (id == kCtTiles[i].id) {
            if (id == "wifi" || id == "bluetooth") ccToggleRadio(app, id == "wifi");
            else ctTileClick(app, i, 0);
        }
}
bool controlsRead(App& app) { return dashControlsTick(app); }
