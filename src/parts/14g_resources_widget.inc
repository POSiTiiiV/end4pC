bool validResCards(const std::string& cards) {
    std::stringstream ss(cards);
    bool any = false;
    for (std::string c; std::getline(ss, c, ','); any = true) if (c.empty() || !listHas(kResCards, c)) return false;
    return any;
}

void resWSync(App& app) { app.resW.primed = true; }

const char* resWDeviceIcon(const std::string& kind) {
    if (kind == "mouse" || kind == "touchpad") return "mouse";
    if (kind == "keyboard") return "keyboard";
    if (kind == "headset" || kind == "headphones") return "headphones-round";
    if (kind == "gaming-input") return "gamepad";
    if (kind == "phone") return "smartphone";
    if (kind == "tablet") return "tablet";
    if (kind == "speakers" || kind == "speaker") return "speaker";
    return "battery-full";
}

constexpr int kResWTurnSeconds = 6;

void resWNetSample(App& app, std::chrono::steady_clock::time_point now) {
    ResW& X = app.resW;
    unsigned long long rx = 0, tx = 0;
    readNetBytes(rx, tx);
    if (X.netAt != std::chrono::steady_clock::time_point{}) {
        const double dt = std::chrono::duration<double>(now - X.netAt).count();
        if (dt > 0.2) {
            X.netDown = rx >= X.netRx ? (rx - X.netRx) / dt : 0;
            X.netUp = tx >= X.netTx ? (tx - X.netTx) / dt : 0;
        }
    }
    X.netRx = rx; X.netTx = tx; X.netAt = now;
    X.netPeak = std::max({256e3, X.netPeak * 0.98, X.netDown});
}
bool resWHasNetwork() {
    unsigned long long rx = 0, tx = 0;
    readNetBytes(rx, tx);
    return rx + tx > 0 || std::filesystem::exists("/sys/class/net") && [] {
        for (const auto& e : std::filesystem::directory_iterator("/sys/class/net")) if (e.path().filename() != "lo") return true;
        return false;
    }();
}
void resWRate(double bps, std::string& number, std::string& unit) {
    static const char* kUnits[4] = {"B/s", "KB/s", "MB/s", "GB/s"};
    double v = std::max(0.0, bps);
    int u = 0;
    while (v >= 1024 && u < 3) { v /= 1024; u++; }
    char b[32];
    std::snprintf(b, sizeof b, u > 0 && v < 10 ? "%.1f" : "%.0f", v);
    number = b; unit = kUnits[u];
}

void resWTurns(App& app) {
    ResW& X = app.resW;
    std::vector<const App::Periph*> v;
    for (const auto& d : app.periph) if (d.pct > 0 || d.state == "charging" || d.state == "fully-charged") v.push_back(&d);
    std::sort(v.begin(), v.end(), [](const App::Periph* a, const App::Periph* b) { return a->pct != b->pct ? a->pct < b->pct : a->name < b->name; });
    std::vector<std::string> names;
    for (const auto* d : v) names.push_back(d->name);
    if (names != X.turnNames) {
        const std::string was = X.turn < static_cast<int>(X.turnNames.size()) ? X.turnNames[X.turn] : "";
        X.turnNames = names;
        X.turn = 0;
        for (size_t i = 0; i < names.size(); i++) if (names[i] == was) X.turn = static_cast<int>(i);
    }
    if (X.turn >= static_cast<int>(X.turnNames.size())) X.turn = 0;
}

ResWCard resWNetwork(App& app) {
    const ResW& X = app.resW;
    ResWCard F;
    F.label = i18n::tr("Network");
    F.icon = "transfer-horizontal";
    F.base = "secondary_fixed"; F.on = "on_secondary_fixed";
    resWRate(X.netDown, F.big, F.unit);
    std::string un, uu;
    resWRate(X.netUp, un, uu);
    F.sub = "↑ " + un + " " + uu;
    F.big = "↓" + F.big;
    F.level = X.netPeak > 0 ? std::clamp(X.netDown / X.netPeak, 0.0, 1.0) : 0;
    return F;
}

// The battery, or what a computer without one shows in its place: its devices in turn, the network, the uptime.
ResWCard resWBattery(App& app) {
    ResWCard F;
    if (app.batPresent) {
        F.label = i18n::tr("Battery");
        F.level = app.batPct / 100.0;
        F.big = std::to_string(app.batPct);
        F.sub = app.batCharging ? i18n::tr("Charging") : "";
        F.icon = app.batCharging ? "battery-charge" : "battery-full";
        F.warn = !app.batCharging && app.batPct <= app.cfg.batteryLow;
        return F;
    }
    ResW& X = app.resW;
    if (!X.turnNames.empty()) {
        const std::string& name = X.turnNames[X.turn];
        for (const auto& p : app.periph) if (p.name == name) {
            F.label = p.name;
            F.icon = resWDeviceIcon(p.kind);
            F.level = p.pct / 100.0;
            F.big = std::to_string(p.pct);
            F.warn = p.state != "charging" && p.state != "fully-charged" && p.pct <= app.cfg.peripheralLow;
            if (X.turnNames.size() > 1) F.sub = std::to_string(X.turn + 1) + "/" + std::to_string(X.turnNames.size());
            return F;
        }
    }
    static const bool hasNet = resWHasNetwork();
    if (hasNet) return resWNetwork(app);
    F.label = i18n::tr("Uptime");
    F.icon = "clock-circle";
    std::ifstream up("/proc/uptime");
    double secs = 0; up >> secs;
    const int h = static_cast<int>(secs / 3600), m = static_cast<int>(secs / 60) % 60, d = h / 24;
    if (d > 0) { F.big = std::to_string(d); F.unit = "d"; F.sub = std::to_string(h % 24) + " h " + std::to_string(m) + " min"; }
    else { F.big = std::to_string(h); F.unit = "h"; F.sub = std::to_string(m) + " min"; }
    return F;
}

ResWCard resWGpu(const gpuinfo::Sample& G, const char* label) {
    ResWCard F;
    F.label = i18n::tr(label);
    F.icon = "display";
    F.big = "-"; F.unit = "";
    if (!G.present) { F.sub = i18n::tr("Asleep"); return F; }
    char b[64];
    if (G.usageIsClock) { std::snprintf(b, sizeof b, "%.0f", G.freqMhz); F.big = b; F.unit = "MHz"; }
    else if (G.usage >= 0) { F.big = std::to_string(std::lround(G.usage * 100)); F.unit = "%"; }
    F.level = std::max(0.0, G.usage);
    if (G.tempC >= 0) { std::snprintf(b, sizeof b, "%.0f°", G.tempC); F.sub = b; }
    if (G.vramTotalGb > 0) { std::snprintf(b, sizeof b, "%s%.1f/%.1f GB", F.sub.empty() ? "" : " · ", G.vramUsedGb, G.vramTotalGb); F.sub += b; }
    F.warn = G.tempC >= 85;
    return F;
}

struct ResWCards { std::vector<ResWCard> list; int battery = -1; };
ResWCards resWCards(App& app) {
    const App::Resources& R = app.res;
    ResWCards out;
    char b[64];
    const auto pct = [](ResWCard& F, double v) { F.level = std::clamp(v, 0.0, 1.0); F.big = std::to_string(std::lround(F.level * 100)); };
    std::stringstream ss(app.cfg.resCards);
    for (std::string id; std::getline(ss, id, ',');) {
        ResWCard F;
        if (id == "cpu") {
            F.label = "CPU"; F.icon = "cpu"; F.base = "primary_container"; F.on = "on_primary_container";
            pct(F, R.cpu);
            if (R.tempC >= 0) std::snprintf(b, sizeof b, "%.0f °C", R.tempC);
            else std::snprintf(b, sizeof b, "%u cores", std::max(1u, std::thread::hardware_concurrency()));
            F.sub = b;
            F.warn = F.level * 100 >= app.cfg.resWarnCpu;
        } else if (id == "memory") {
            F.label = "Memory"; F.icon = "server-square"; F.base = "secondary_container"; F.on = "on_secondary_container";
            pct(F, R.ram);
            std::snprintf(b, sizeof b, "%.1f of %.1f GB", R.ramUsedGb, R.ramTotalGb);
            F.sub = b;
            F.warn = F.level * 100 >= app.cfg.resWarnMem;
        } else if (id == "disk") {
            F.label = "Disk"; F.icon = "database"; F.base = "tertiary_container"; F.on = "on_tertiary_container";
            pct(F, R.disk);
            std::snprintf(b, sizeof b, "%.0f of %.0f GB", R.diskUsedGb, R.diskTotalGb);
            F.sub = b;
            F.warn = F.level >= 0.95;
        } else if (id == "gpu") {
            F = resWGpu(R.gpu, R.gpu.vendor == "amd" ? "AMD GPU" : R.gpu.vendor == "intel" ? "Intel GPU" : "GPU");
            F.base = "tertiary_fixed"; F.on = "on_tertiary_fixed";
        } else if (id == "nvidia") {
            F = resWGpu(R.gpuNvidia, "NVIDIA GPU");
            F.base = "primary_container"; F.on = "on_primary_container";
        } else if (id == "network") F = resWNetwork(app);
        else { F = resWBattery(app); out.battery = static_cast<int>(out.list.size()); }
        out.list.push_back(F);
    }
    return out;
}

// The columns that give n cards the squarest shape, with few empty places.
void resWGrid(int n, int W, int H, double gap, double pad, int& cols, int& rows) {
    double best = 1e9;
    for (int c = 1; c <= n; c++) {
        const int r = (n + c - 1) / c;
        const double tw = std::max(1.0, (W - 2 * pad - (c - 1) * gap) / c), th = std::max(1.0, (H - 2 * pad - (r - 1) * gap) / r);
        const double score = std::fabs(std::log(tw / th)) + 0.4 * (c * r - n) + (tw < 60 || th < 60 ? 10 : 0);
        if (score < best - 1e-9) { best = score; cols = c; rows = r; }
    }
}

void resWPaint(App& app, DeskWidget& d, cairo_t* cr, int W, int H) {
    ResW& X = static_cast<ResW&>(d);
    roundedRect(cr, 0, 0, W, H, 32);
    setSource(cr, app.color("surface_container"), 0.94);
    cairo_fill(cr);

    const ResWCards cards = resWCards(app);
    const int n = static_cast<int>(cards.list.size());
    const double pad = 10, gap = 8;
    int cols = 1, rows = n;
    resWGrid(n, W, H, gap, pad, cols, rows);
    const double tw = (W - 2 * pad - (cols - 1) * gap) / cols, th = (H - 2 * pad - (rows - 1) * gap) / rows;

    PangoLayout* layout = pango_cairo_create_layout(cr);
    auto font = [&](double px, bool bold) {
        PangoFontDescription* fd = pango_font_description_from_string(bold ? "Sans Bold" : "Sans");
        pango_font_description_set_absolute_size(fd, px * PANGO_SCALE);
        pango_layout_set_font_description(layout, fd);
        pango_font_description_free(fd);
    };
    for (int i = 0; i < n; i++) {
        const ResWCard& T = cards.list[i];
        const bool turning = i == cards.battery && X.turnAnim.fading;
        const double tx = pad + (i % cols) * (tw + gap), ty = pad + (i / cols) * (th + gap);
        const int passes = turning ? 2 : 1;
        for (int pass = 0; pass < passes; pass++) {
        const ResWCard& C = turning && pass == 0 ? X.prev : T;
        const double dx = turning ? (pass == 0 ? X.turnAnim.outDx() : X.turnAnim.inDx()) : 0;
        const double alphaMul = turning ? (pass == 0 ? X.turnAnim.outAlpha() : X.turnAnim.inAlpha()) : 1;
        cairo_save(cr);
        if (passes == 2) { roundedRect(cr, tx, ty, tw, th, 24); cairo_clip(cr); }
        cairo_translate(cr, dx, 0);
        const Color base = app.color(T.warn ? "error_container" : T.base), on = app.color(T.warn ? "on_error_container" : T.on);
        const double level = std::clamp(std::round(T.level * 100) / 100, 0.0, 1.0);
        if (pass == 0) {
            cairo_save(cr);
            cairo_translate(cr, -dx, 0);
            roundedRect(cr, tx, ty, tw, th, 24);
            ClipGroup cg1;
            beginClipGroup(cr, cg1);
            setSource(cr, base, 0.34);
            cairo_paint(cr);
            if (level > 0) {
                setSource(cr, base);
                cairo_rectangle(cr, tx, ty + th * (1 - level), tw, th * level + 1);
                cairo_fill(cr);
            }
            endClipGroup(cr, cg1);
            cairo_restore(cr);
        }
        const double levelY = ty + th * (1 - level);
        const Color emptyInk = app.color("on_surface");
        auto inkText = [&](double x, double y, double alpha) {
            alpha *= alphaMul;
            cairo_save(cr);
            cairo_rectangle(cr, tx, ty, tw, levelY - ty);
            cairo_clip(cr);
            setSource(cr, emptyInk, alpha);
            cairo_move_to(cr, x, y);
            pango_cairo_show_layout(cr, layout);
            cairo_restore(cr);
            cairo_save(cr);
            cairo_rectangle(cr, tx, levelY, tw, ty + th - levelY);
            cairo_clip(cr);
            setSource(cr, on, alpha);
            cairo_move_to(cr, x, y);
            pango_cairo_show_layout(cr, layout);
            cairo_restore(cr);
        };

        const double ic = std::clamp(th * 0.2, 28.0, 40.0), p = std::clamp(th * 0.085, 10.0, 16.0);
        const bool tiny = th < 2 * p + ic + 24;  // no room for the icon and the number: the name in the icon's place
        if (pass == 0 && !tiny) {
            cairo_save(cr); cairo_translate(cr, -dx, 0);
            cairo_new_path(cr);
            cairo_arc(cr, tx + p + ic / 2, ty + p + ic / 2, ic / 2, 0, 2 * M_PI);
            setSource(cr, app.color("surface_container_lowest"), 0.9);
            cairo_fill(cr);
            cairo_restore(cr);
        }
        cairo_push_group(cr);
        if (!tiny) drawIcon(cr, C.icon, tx + p + ic * 0.22, ty + p + ic * 0.22, static_cast<int>(ic * 0.56), app.color("on_surface"), true);
        cairo_pop_group_to_source(cr);
        cairo_paint_with_alpha(cr, alphaMul);

        const double labelPx = std::clamp(th * 0.1, 12.0, 16.0), textW = tw - 2 * p;
        double valPx = std::clamp(th * 0.27, 20.0, 46.0);
        if (const double wide = clkTextWidth(layout, C.big, valPx, true) + 2 + clkTextWidth(layout, C.unit, valPx * 0.52, true); wide > textW) valPx *= textW / wide;
        font(labelPx, true);
        pango_layout_set_width(layout, static_cast<int>(textW * PANGO_SCALE));
        pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END);
        pango_layout_set_text(layout, C.label.c_str(), -1);
        int lw = 0, lh = 0;
        pango_layout_get_pixel_size(layout, &lw, &lh);
        const double labelY = ty + p + ic + std::clamp(th * 0.05, 6.0, 12.0);
        const bool low = labelY + lh > ty + th - p - valPx * 1.25;  // no room above the number: beside the icon, where it fits
        if (tiny) inkText(tx + p, ty + 7, 1.0);
        else if (!low) inkText(tx + p, labelY, 1.0);
        else {
            pango_layout_set_width(layout, -1);
            pango_layout_get_pixel_size(layout, &lw, &lh);
            if (lw <= textW - ic - 8) inkText(tx + p + ic + 8, ty + p + (ic - lh) / 2, 1.0);
            pango_layout_set_width(layout, static_cast<int>(textW * PANGO_SCALE));
        }
        if (!C.sub.empty() && th > 120) {
            font(labelPx * 0.82, false);
            pango_layout_set_text(layout, C.sub.c_str(), -1);
            inkText(tx + p, labelY + lh + 1, 0.72);
        }
        pango_layout_set_width(layout, -1);
        pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_NONE);
        font(valPx, true);
        pango_layout_set_text(layout, C.big.c_str(), -1);
        int vw = 0, vh = 0;
        pango_layout_get_pixel_size(layout, &vw, &vh);
        const double vy = ty + th - p - vh + 2;
        inkText(tx + p, vy, 1.0);
        {
            font(valPx * 0.52, true);
            pango_layout_set_text(layout, C.unit.c_str(), -1);
            int pw = 0, ph = 0;
            pango_layout_get_pixel_size(layout, &pw, &ph);
            inkText(tx + p + vw + 2, vy + vh - ph - valPx * 0.12, 1.0);
        }
        cairo_restore(cr);
        }
    }
    g_object_unref(layout);
}

void resWTick(App& app, std::chrono::steady_clock::time_point now, int& timeoutMs) {
    ResW& X = app.resW;
    if (!X.open() || !X.configured) return;
    resWTurns(app);
    const bool rotating = !app.batPresent && X.turnNames.size() > 1;
    if (rotating) {
        if (X.turnAt == std::chrono::steady_clock::time_point{}) X.turnAt = now;
        if (now >= X.turnAt + std::chrono::seconds(kResWTurnSeconds) && !X.turnAnim.fading) {
            X.prev = resWBattery(app);
            X.turn = (X.turn + 1) % static_cast<int>(X.turnNames.size());
            X.turnAt = now;
            X.turnAnim.select(X.turnAnim.tab + 1, now);
            X.dirty = true;
        }
        if (X.turnAnim.fading) {
            X.turnAnim.stepNow(now);
            X.dirty = true;
            timeoutMs = timeoutMs < 0 ? 16 : std::min(timeoutMs, 16);
        } else {
            const int ms = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(X.turnAt + std::chrono::seconds(kResWTurnSeconds) - now).count());
            if (ms > 0) timeoutMs = timeoutMs < 0 ? ms : std::min(timeoutMs, ms);
        }
    } else { X.turnAt = {}; if (X.turnAnim.fading) { X.turnAnim.endFade(); X.dirty = true; } }
    const bool network = listHas(app.cfg.resCards, "network") || (!app.batPresent && X.turnNames.empty());
    if (network && now >= X.netAt + std::chrono::milliseconds(std::max(1000, app.cfg.resInterval))) resWNetSample(app, now);
    std::string key;
    for (const ResWCard& c : resWCards(app).list) key += c.label + "|" + c.big + c.unit + "|" + c.sub + "|" + std::to_string(std::lround(c.level * 100)) + "|";
    if (X.key != key || X.dirty) {
        X.key = key;
        X.dirty = false;
        deskDraw(app, X);
    }
}

void resWToggled(App&, bool open) { (void)open; }

void resWInit(ResW& X) {
    X.name = "resources";
    X.minW = 200; X.maxW = 640;
    X.minH = 200; X.maxH = 640;
    X.w = 330; X.h = 330;
    X.radius = 32;
    X.blurCard = true;
    X.paint = resWPaint;
    X.onToggle = resWToggled;
}
