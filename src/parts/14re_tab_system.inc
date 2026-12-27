// Dashboard > System, three views. Now: processor, memory, both graphics cards, network, battery, disks and the busiest programs, read once a second and
// only while it shows; a graphics card that sleeps is left alone (updateResources). Last hour: graphs of one small sample every 30 seconds, kept in
// memory. Laptop: fans, temperatures and switches, only to look at (there when the computer has fans it can tell about).
struct DashSys {
    ClockPanel P;  // (what the resources popup reads, read here again so both can be open)
    std::deque<double> cpu, down, up;
    procstat::Sample seen;
    std::vector<procstat::Program> top;
    std::future<procstat::Sample> job;
    std::chrono::steady_clock::time_point nextTop{};
};
DashSys g_dashSys;
constexpr size_t kSysHistory = 60;
constexpr double kSysHead = 52;
enum { kSyBody = 1, kSyView = 10 };
int g_sysView = 0;
std::deque<syshistory::Point> g_sysHour;
struct { syshistory::Laptop seen; bool read = false; std::future<syshistory::Laptop> job; std::chrono::steady_clock::time_point next{}; } g_sysLaptop;
constexpr double kSysGap = 10, kSysTopH = 222, kSysLowH = 156;

// Calm while there is room, warm when it gets tight.
Color sysHeat(const App& app, double v) {
    const Color warm = app.cfg.colorMode == "light" ? Color{0.78, 0.45, 0.02} : Color{1.0, 0.72, 0.36};
    return v < 0.78 ? mixColor(warm, app.color("primary"), std::clamp((v - 0.5) / 0.28, 0.0, 1.0)) : mixColor(app.color("error"), warm, std::clamp((v - 0.78) / 0.14, 0.0, 1.0));
}
std::string sysPct(double v) { return std::to_string(static_cast<int>(std::lround(std::clamp(v, 0.0, 1.0) * 100))); }

void sysBar(cairo_t* cr, double x, double y, double w, double h, double v, const Color& c, const Color& track) {
    roundedRect(cr, x, y, w, h, h / 2);
    setSource(cr, track, 0.14);
    cairo_fill(cr);
    if (v <= 0) return;
    roundedRect(cr, x, y, std::max(h, w * std::min(1.0, v)), h, h / 2);
    setSource(cr, c);
    cairo_fill(cr);
}
// The last minute as a soft curve, the newest value at the right edge.
void sysGraph(cairo_t* cr, const std::deque<double>& v, double peak, double x, double y, double w, double h, const Color& c, double fill) {
    if (v.size() < 2 || peak <= 0) return;
    const double step = w / (kSysHistory - 1), x0 = x + w - step * (v.size() - 1);
    const auto at = [&](size_t i) { return y + h - std::clamp(v[i] / peak, 0.0, 1.0) * h; };
    cairo_new_path(cr);
    cairo_move_to(cr, x0, at(0));
    for (size_t i = 1; i < v.size(); i++) {
        const double xa = x0 + (i - 1) * step, xb = xa + step, mid = (xa + xb) / 2;
        cairo_curve_to(cr, mid, at(i - 1), mid, at(i), xb, at(i));
    }
    if (fill > 0) {
        cairo_path_t* line = cairo_copy_path(cr);
        cairo_line_to(cr, x + w, y + h);
        cairo_line_to(cr, x0, y + h);
        cairo_close_path(cr);
        setSource(cr, c, fill);
        cairo_fill(cr);
        cairo_append_path(cr, line);
        cairo_path_destroy(line);
    }
    cairo_set_line_width(cr, 2.5);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    setSource(cr, c);
    cairo_stroke(cr);
}
// The icon and the name in the corner of a card, and what is said at its right (a temperature...).
void sysHead(DashCtx& X, double x, double y, double w, const char* icon, const std::string& name, const std::string& side, const char* ink, double hot = -1) {
    drawIcon(X.cr, icon, x + 16, y + 13, 18, X.app.color(ink), true);
    double right = x + w - 16;
    if (!side.empty()) {
        const double sw = clkTextWidth(X.L, side, 12, true);
        roundedRect(X.cr, right - sw - 18, y + 10, sw + 18, 24, 12);
        if (hot >= 0.5) setSource(X.cr, sysHeat(X.app, hot), 0.3); else setSource(X.cr, X.app.color(ink), 0.1);
        cairo_fill(X.cr);
        X.text(side, 12, true, right - sw - 9, y + 22, ink);
        right -= sw + 26;
    }
    X.textIn(name, 14, true, x + 42, y + 22, ink, right - x - 42);
}
int sysNumber(DashCtx& X, const std::string& n, const std::string& unit, double px, double x, double cy, const char* ink) {
    const int w = X.text(n, px, true, x, cy, ink);
    return w + 3 + X.text(unit, px * 0.45, true, x + w + 3, cy + px * 0.2, ink, 0.75);
}
std::string sysTemp(double c) { return c > 0 ? std::to_string(static_cast<int>(std::lround(c))) + " °C" : std::string(); }

void sysCpu(DashCtx& X, double x, double y, double w, double h) {
    const App& app = X.app;
    const ClockPanel& P = g_dashSys.P;
    const char* ink = "on_primary_container";
    X.card(x, y, w, h, "primary_container", 28);
    cairo_save(X.cr);
    roundedRect(X.cr, x, y, w, h, 28);
    cairo_clip(X.cr);
    sysGraph(X.cr, g_dashSys.cpu, 1, x, y + h - 88, w, 80, sysHeat(app, app.res.cpu), 0.28);
    cairo_restore(X.cr);
    sysHead(X, x, y, w, "cpu", i18n::tr("CPU"), sysTemp(app.res.tempC), ink, (app.res.tempC - 40) / 55);
    sysNumber(X, sysPct(app.res.cpu), "%", 56, x + 16, y + 74, ink);
    const size_t n = P.cores.size();
    if (!n) return;
    const double ax = x + 138, aw = w - 138 - 18, ah = 46, pitch = aw / n, bw = std::clamp(pitch - 3, 2.0, 10.0);
    for (size_t i = 0; i < n; i++) {
        const double v = std::clamp(P.cores[i], 0.0, 1.0), bh = std::max(bw, ah * v), bx = ax + i * pitch;
        roundedRect(X.cr, bx, y + 52, bw, ah, bw / 2);
        setSource(X.cr, app.color(ink), 0.1);
        cairo_fill(X.cr);
        roundedRect(X.cr, bx, y + 52 + ah - bh, bw, bh, bw / 2);
        setSource(X.cr, sysHeat(app, v));
        cairo_fill(X.cr);
    }
    X.textIn(std::to_string(n) + " " + i18n::tr("threads") + "  ·  " + std::to_string(P.procs) + " " + i18n::tr("processes"), 12, false, x + 18, y + 118, ink, w - 36, 0.8);
}

void sysGpu(DashCtx& X, double x, double y, double w, double h, const std::string& name, const gpuinfo::Sample& G) {
    const App& app = X.app;
    const char* ink = "on_surface";
    X.card(x, y, w, h, "surface_container_high", 26);
    sysHead(X, x, y, w, "display", name, sysTemp(G.tempC), ink, (G.tempC - 45) / 45);
    const double top = y + 40 + std::max(0.0, h - 106) / 3;
    if (!G.present) {
        drawIcon(X.cr, "moon-sleep", x + 16, top + 6, 30, app.color("tertiary"), true);
        X.text(i18n::tr("Asleep"), 20, true, x + 56, top + 14, ink);
        X.textIn(i18n::tr("Wakes when an app needs it"), 12, false, x + 56, top + 36, "on_surface_variant", w - 72);
        return;
    }
    const double usage = std::max(0.0, G.usage);
    const int nw = G.usageIsClock
        ? sysNumber(X, std::to_string(static_cast<int>(std::lround(G.freqMhz))), "MHz", 26, x + 16, top + 18, ink)
        : sysNumber(X, G.usage < 0 ? "–" : sysPct(usage), "%", 34, x + 16, top + 18, ink);
    const double bx = x + std::max(118.0, 26.0 + nw), bw = x + w - 16 - bx;
    sysBar(X.cr, bx, top + 4, bw, 12, usage, sysHeat(app, usage), app.color(ink));
    if (G.vramTotalGb <= 0) return;
    const double mem = G.vramUsedGb / G.vramTotalGb;
    sysBar(X.cr, bx, top + 24, bw, 6, mem, G.vramTotalGb < 2 ? app.color("secondary") : sysHeat(app, mem), app.color(ink));  // (the little an integrated card sets aside is always full)
    X.textIn("VRAM", 11, true, bx, top + 43, "on_surface_variant", 40);
    X.textIn(clkGb(G.vramUsedGb) + " / " + clkGb(G.vramTotalGb) + " GB", 11, false, bx + 40, top + 43, "on_surface_variant", bw - 40, 1, 2);
}

void sysMemory(DashCtx& X, double x, double y, double w, double h) {
    const App& app = X.app;
    const ClockPanel& P = g_dashSys.P;
    const char* ink = "on_secondary_container";
    X.card(x, y, w, h, "secondary_container", 28);
    sysHead(X, x, y, w, "server-square", i18n::tr("Memory"), "", ink);
    const int nw = sysNumber(X, sysPct(app.res.ram), "%", 40, x + 16, y + 62, ink);
    X.textIn(clkGb(app.res.ramUsedGb) + " / " + clkGb(app.res.ramTotalGb) + " GB", 13, true, x + 24 + nw, y + 56, ink, w - 40 - nw, 0.95, 2);
    X.textIn(clkGb(P.ramFreeGb) + " GB " + i18n::tr("free"), 12, false, x + 24 + nw, y + 74, ink, w - 40 - nw, 0.75, 2);
    sysBar(X.cr, x + 16, y + 92, w - 32, 14, app.res.ram, sysHeat(app, app.res.ram), app.color(ink));
    if (P.swapTotalGb <= 0) return;
    X.text(i18n::tr("Swap"), 12, true, x + 16, y + 124, ink, 0.9);
    X.textIn(clkGb(P.swapUsedGb) + " / " + clkGb(P.swapTotalGb) + " GB", 12, false, x + 70, y + 124, ink, w - 86, 0.8, 2);
    sysBar(X.cr, x + 16, y + 136, w - 32, 6, app.res.swap, sysHeat(app, app.res.swap), app.color(ink));
}

void sysNetwork(DashCtx& X, double x, double y, double w, double h) {
    const App& app = X.app;
    X.card(x, y, w, h, "surface_container_high", 28);
    double peak = 200e3;
    for (const auto* v : {&g_dashSys.down, &g_dashSys.up}) for (double r : *v) peak = std::max(peak, r * 1.1);
    cairo_save(X.cr);
    roundedRect(X.cr, x, y, w, h, 28);
    cairo_clip(X.cr);
    sysGraph(X.cr, g_dashSys.down, peak, x, y + 84, w, h - 92, app.color("primary"), 0.22);
    sysGraph(X.cr, g_dashSys.up, peak, x, y + 84, w, h - 92, app.color("tertiary"), 0);
    cairo_restore(X.cr);
    const char* kind = app.netKind == "none" ? "Offline" : app.netKind == "vpn" ? "VPN" : app.netKind == "wifi" ? "Wi-Fi" : "Ethernet";
    sysHead(X, x, y, w, "global", i18n::tr("Network"), i18n::tr(kind), "on_surface");
    double cx = x + 16;
    for (const auto& [icon, rate, role] : {std::tuple{"arrow-down", g_dashSys.P.netDown, "primary"}, std::tuple{"arrow-up", g_dashSys.P.netUp, "tertiary"}}) {
        std::string n, unit;
        clkRate(rate, n, unit);
        drawIcon(X.cr, icon, cx, y + 50, 18, app.color(role), true);
        sysNumber(X, n, unit, 24, cx + 24, y + 59, "on_surface");
        cx += (w - 24) / 2;
    }
}

void sysBattery(DashCtx& X, double x, double y, double w, double h) {
    const App& app = X.app;
    const ClockPanel& P = g_dashSys.P;
    const char* ink = "on_tertiary_container";
    X.card(x, y, w, h, "tertiary_container", 26);
    if (!app.batPresent) {
        sysHead(X, x, y, w, "clock-circle", i18n::tr("Uptime"), "", ink);
        X.textIn(clkDuration(static_cast<long long>(P.uptimeS)), 30, true, x + 16, y + 66, ink, w - 32);
        return;
    }
    const bool low = !app.batPlugged && app.batPct <= app.cfg.batteryLow;
    sysHead(X, x, y, w, app.batCharging ? "battery-charge" : low ? "battery-low" : "battery-full", i18n::tr("Battery"), P.batHealth > 0 ? i18n::tr("Health") + std::string(" ") + sysPct(P.batHealth) + "%" : "", ink);
    const int nw = sysNumber(X, std::to_string(app.batPct), "%", 34, x + 16, y + 58, low ? "error" : ink);
    std::string line = i18n::tr(app.batPlugged && app.batPct >= 100 ? "Full" : app.batCharging ? "Charging" : app.batPlugged ? "Plugged in" : "On battery");
    if (P.batWatts > 0.05) { char b[24]; std::snprintf(b, sizeof b, " · %.1f W", P.batWatts); line += b; }
    const double tx = x + 26 + nw, tw = x + w - 16 - tx;
    X.textIn(line, 13, true, tx, y + (P.batHours > 0 ? 50 : 58), ink, tw, 0.95, 2);
    if (P.batHours > 0) X.textIn(clkDuration(static_cast<long long>(P.batHours * 3600)) + " " + i18n::tr(app.batCharging ? "until full" : "left"), 12, false, tx, y + 68, ink, tw, 0.8, 2);
    sysBar(X.cr, x + 16, y + h - 20, w - 32, 8, app.batPct / 100.0, app.color(low ? "error" : "tertiary"), app.color(ink));
}

void sysDisks(DashCtx& X, double x, double y, double w, double h) {
    const App& app = X.app;
    const auto& V = g_dashSys.P.volumes;
    X.card(x, y, w, h, "surface_container_high", 26);
    sysHead(X, x, y, w, "ssd-square", i18n::tr(V.size() > 1 ? "Disks" : "Disk"), "", "on_surface");
    const size_t n = std::min<size_t>(V.size(), 2);  // (the fullest ones)
    std::vector<ClockPanel::Volume> shown(V.begin(), V.end());
    std::stable_sort(shown.begin(), shown.end(), [](const auto& a, const auto& b) { return a.usedGb * b.totalGb > b.usedGb * a.totalGb; });
    const double pitch = n > 1 ? 32 : 40;
    for (size_t i = 0; i < n; i++) {
        const auto& v = shown[i];
        const double ry = y + (n > 1 ? 47 : 60) + i * pitch, f = v.totalGb > 0 ? v.usedGb / v.totalGb : 0;
        const std::string amount = clkGb(v.usedGb) + " / " + clkGb(v.totalGb) + " GB";
        const double aw = clkTextWidth(X.L, amount, 12, false);
        X.textIn(v.name == "/" ? i18n::tr("System") : v.name, 12, true, x + 16, ry, "on_surface", w - 44 - aw);
        X.text(amount, 12, false, x + w - 16 - aw, ry, "on_surface_variant");
        sysBar(X.cr, x + 16, ry + 11, w - 32, 6, f, sysHeat(app, f - 0.08), app.color("on_surface"));
    }
}

void sysPrograms(DashCtx& X, double x, double y, double w, double h) {
    const App& app = X.app;
    X.card(x, y, w, h, "surface_container_high", 28);
    sysHead(X, x, y, w, "fire", i18n::tr("Busiest"), app.batPresent ? i18n::tr("Up") + std::string(" ") + clkDuration(static_cast<long long>(g_dashSys.P.uptimeS)) : "", "on_surface");
    if (g_dashSys.top.empty()) { X.text(i18n::tr("Measuring…"), 13, false, x, y + h / 2 + 10, "on_surface_variant", 1, w, 1); return; }
    const double most = std::max(0.1, g_dashSys.top[0].cpu);
    double cy = y + 49;
    for (const auto& p : g_dashSys.top) {
        roundedRect(X.cr, x + 10, cy - 10, std::max(20.0, (w - 20) * p.cpu / most), 20, 10);
        setSource(X.cr, sysHeat(app, p.cpu * 1.5), 0.2);
        cairo_fill(X.cr);
        char b[32];
        std::snprintf(b, sizeof b, "%.1f%%", p.cpu * 100);
        X.textIn(p.name, 12, true, x + 18, cy, "on_surface", w - 148);
        X.text(p.rssMb >= 1000 ? clkGb(p.rssMb / 1024) + " GB" : std::to_string(static_cast<int>(p.rssMb)) + " MB", 11, false, x + w - 126, cy, "on_surface_variant", 1, 56, 2);
        X.text(b, 12, true, x + w - 66, cy, "on_surface", 1, 48, 2);
        cy += 21;
    }
}

// Called on every turn of the main loop; says when it wants the next one.
std::chrono::steady_clock::time_point sysHistoryTick(App& app, std::chrono::steady_clock::time_point now) {
    static std::chrono::steady_clock::time_point next{};
    static unsigned long long idleBefore = 0, allBefore = 0;
    if (now < next) return next;
    next = now + std::chrono::seconds(syshistory::kEvery);
    syshistory::Point p;
    p.at = std::time(nullptr);
    std::ifstream stat("/proc/stat");
    std::string word;
    stat >> word;
    unsigned long long idle = 0, all = 0, v = 0;
    for (int i = 0; i < 8 && stat >> v; i++) { all += v; if (i == 3 || i == 4) idle += v; }
    const bool first = !allBefore;
    if (all > allBefore) p.cpu = 1.0 - static_cast<double>(idle - std::min(idle, idleBefore)) / static_cast<double>(all - allBefore);
    idleBefore = idle;
    allBefore = all;
    std::ifstream mem("/proc/meminfo");
    double total = 0, free = 0;
    for (std::string line; std::getline(mem, line);) {
        if (line.rfind("MemTotal:", 0) == 0) total = std::atof(line.c_str() + 9);
        else if (line.rfind("MemAvailable:", 0) == 0) { free = std::atof(line.c_str() + 13); break; }
    }
    if (total > 0) p.ram = 1 - free / total;
    if (app.res.tempPath.empty()) app.res.tempPath = findCpuTempPath();
    if (!app.res.tempPath.empty()) if (const double t = syshistory::number(app.res.tempPath); t > 0) p.temp = t / 1000;
    for (const auto& f : syshistory::fans()) p.fan = std::max(p.fan, f.second);
    if (!first) syshistory::add(g_sysHour, p);  // (the first one would be the average since the computer started)
    return next;
}

// One graph of the last hour; f gives the value of a point, less than 0 when it has none.
template <class F> void sysHourCard(DashCtx& X, double x, double y, double w, double h, const char* icon, const char* name, const char* unit, double peak, const char* role, F f) {
    X.card(x, y, w, h, "surface_container_high", 28);
    const syshistory::Point* top = nullptr;
    double last = -1;
    for (const auto& p : g_sysHour) if (const double v = f(p); v >= 0) { last = v; if (!top || v >= f(*top)) top = &p; }
    const auto say = [&](double v) { return std::to_string(std::lround(v)) + unit; };
    sysHead(X, x, y, w, icon, i18n::tr(name), last < 0 ? "" : say(last), "on_surface");
    if (!top) { X.text(i18n::tr("The graph starts in a minute"), 13, false, x, y + h / 2 + 8, "on_surface_variant", 1, w, 1); return; }
    peak = std::max(peak, f(*top) * 1.08);
    const double gx = x + 16, gw = w - 32, gy = y + 48, gh = h - 82;
    const std::time_t now = g_sysHour.back().at;
    cairo_set_line_width(X.cr, 1);
    for (int i = 0; i <= 2; i++) {
        const double ly = std::floor(gy + gh * i / 2) + 0.5;
        cairo_move_to(X.cr, gx, ly);
        cairo_line_to(X.cr, gx + gw, ly);
    }
    setSource(X.cr, X.app.color("on_surface"), 0.09);
    cairo_stroke(X.cr);
    const auto px = [&](const syshistory::Point& p) { return gx + gw * (1 - static_cast<double>(now - p.at) / syshistory::kSpan); };
    const auto py = [&](const syshistory::Point& p) { return gy + gh * (1 - std::min(1.0, f(p) / peak)); };
    for (size_t i = 0; i < g_sysHour.size();) {  // each stretch without a hole (the computer slept) is a line of its own
        if (f(g_sysHour[i]) < 0) { i++; continue; }
        size_t end = i + 1;
        while (end < g_sysHour.size() && f(g_sysHour[end]) >= 0 && g_sysHour[end].at - g_sysHour[end - 1].at <= 4 * syshistory::kEvery) end++;
        for (const bool fill : {true, false}) {
            cairo_move_to(X.cr, px(g_sysHour[i]), py(g_sysHour[i]));
            for (size_t k = i + 1; k < end; k++) cairo_line_to(X.cr, px(g_sysHour[k]), py(g_sysHour[k]));
            if (fill) {
                cairo_line_to(X.cr, px(g_sysHour[end - 1]), gy + gh);
                cairo_line_to(X.cr, px(g_sysHour[i]), gy + gh);
                cairo_close_path(X.cr);
                setSource(X.cr, X.app.color(role), 0.2);
                cairo_fill(X.cr);
            } else {
                cairo_set_line_width(X.cr, 2.5);
                cairo_set_line_join(X.cr, CAIRO_LINE_JOIN_ROUND);
                cairo_set_line_cap(X.cr, CAIRO_LINE_CAP_ROUND);
                setSource(X.cr, X.app.color(role));
                cairo_stroke(X.cr);
            }
        }
        i = end;
    }
    cairo_set_line_cap(X.cr, CAIRO_LINE_CAP_BUTT);
    cairo_arc(X.cr, px(*top), py(*top), 4.5, 0, 2 * G_PI);
    setSource(X.cr, X.app.color(role));
    cairo_fill(X.cr);
    std::tm tm{};
    localtime_r(&top->at, &tm);
    char at[16];
    std::strftime(at, sizeof at, X.app.cfg.clock24 ? "%H:%M" : "%I:%M %p", &tm);
    X.text(i18n::tr("1 h ago"), 11, false, gx, y + h - 17, "on_surface_variant");
    X.text(std::string(i18n::tr("Highest")) + " " + say(f(*top)) + ", " + at, 11, true, gx, y + h - 17, "on_surface", 1, gw, 1);
    X.text(i18n::tr("Now"), 11, false, gx, y + h - 17, "on_surface_variant", 1, gw, 2);
}
void sysHourPaint(DashCtx& X, double y, double h) {
    const double w = (X.w - kSysGap) / 2, ch = (h - kSysGap) / 2, x2 = w + kSysGap, y2 = y + ch + kSysGap;
    const bool fan = std::any_of(g_sysHour.begin(), g_sysHour.end(), [](const auto& p) { return p.fan >= 0; });
    sysHourCard(X, 0, y, w, ch, "cpu", "CPU", "%", 100, "primary", [](const auto& p) { return p.cpu * 100; });
    sysHourCard(X, x2, y, w, ch, "temperature", "CPU temperature", " °C", 90, "tertiary", [](const auto& p) { return p.temp; });
    sysHourCard(X, 0, y2, fan ? w : X.w, ch, "server-square", "Memory", "%", 100, "secondary", [](const auto& p) { return p.ram * 100; });
    if (fan) sysHourCard(X, x2, y2, w, ch, "wind", "Fastest fan", " rpm", 3000, "primary", [](const auto& p) { return p.fan; });
}

void sysLaptopPaint(DashCtx& X, double y, double h) {
    const App& app = X.app;
    const syshistory::Laptop& L = g_sysLaptop.seen;
    const double w = (X.w - 2 * kSysGap) / 3, x2 = w + kSysGap, x3 = 2 * x2, top = 222, low = h - top - kSysGap, y2 = y + top + kSysGap;
    if (!g_sysLaptop.read) return;
    // the fans, as rings
    X.card(0, y, x2 + w, top, "primary_container", 28);
    sysHead(X, 0, y, x2 + w, "wind", i18n::tr("Fans"), "", "on_primary_container");
    const size_t n = std::min<size_t>(L.fans.size(), 3);
    for (size_t i = 0; i < n; i++) {
        const double cx = (x2 + w) * (i + 0.5) / n, cy = y + 124;
        const auto& [name, rpm] = L.fans[i];
        homeRing(X, cx, cy, 66, 12, std::min(1.0, rpm / 6000), app.color("primary"), mixColor(app.color("on_primary_container"), app.color("primary_container"), 0.14));
        X.text(rpm > 0 ? std::to_string(std::lround(rpm)) : i18n::tr("Off"), 24, true, cx - 60, cy - 8, "on_primary_container", 1, 120, 1);
        X.text(name == "cpu_fan" ? i18n::tr("CPU") : name == "gpu_fan" ? i18n::tr("Graphics") : name, 12, false, cx - 60, cy + 16, "on_primary_container", 0.8, 120, 1);
    }
    // temperatures
    X.card(x3, y, w, top, "surface_container_high", 28);
    sysHead(X, x3, y, w, "temperature", i18n::tr("Temperatures"), "", "on_surface");
    double ty = y + 58;
    for (const auto& [name, c] : L.temps) {
        X.text(i18n::tr(name.c_str()), 13, true, x3 + 16, ty, "on_surface");
        X.text(sysTemp(c), 13, false, x3 + 16, ty, "on_surface_variant", 1, w - 32, 2);
        sysBar(X.cr, x3 + 16, ty + 13, w - 32, 7, c / 100, sysHeat(app, (c - 35) / 55), app.color("on_surface"));
        ty += 41;
    }
    // the power profile, the battery and the switches
    X.card(0, y2, w, low, "secondary_container", 28);
    sysHead(X, 0, y2, w, "bolt", i18n::tr("Power profile"), "", "on_secondary_container");
    double py = y2 + 44;
    for (const std::string& p : L.profiles) {
        const bool on = p == L.profile;
        if (py + 30 > y2 + low) break;
        if (on) { roundedRect(X.cr, 10, py, w - 20, 30, 15); setSource(X.cr, app.color("primary")); cairo_fill(X.cr); }
        std::string name = p == "low-power" ? "Low power" : p;
        name[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(name[0])));
        X.text(i18n::tr(name.c_str()), 13, on, 24, py + 15, on ? "on_primary" : "on_secondary_container", on ? 1 : 0.75);
        py += 34;
    }
    const ClockPanel& P = g_dashSys.P;
    const auto fact = [&](double x, double& fy, const char* name, const std::string& value) {
        X.text(i18n::tr(name), 13, false, x + 16, fy, "on_surface_variant");
        X.text(value, 13, true, x + 16, fy, "on_surface", 1, w - 32, 2);
        fy += 24;
    };
    const auto pct = [](double v) { return std::to_string(std::lround(v)) + "%"; };
    X.card(x2, y2, w, low, "surface_container_high", 28);
    sysHead(X, x2, y2, w, "battery-full", i18n::tr("Battery"), app.batPresent ? pct(app.batPct) : "", "on_surface");
    double fy = y2 + 54;
    if (L.chargeLimit > 0) fact(x2, fy, "Charges up to", pct(L.chargeLimit));
    if (P.batHealth > 0) fact(x2, fy, "Health", pct(P.batHealth * 100));
    if (P.batCycles > 0) fact(x2, fy, "Full charges so far", std::to_string(P.batCycles));
    if (P.batWatts > 0.05) { char b[24]; std::snprintf(b, sizeof b, "%.1f W", P.batWatts); fact(x2, fy, app.batPlugged ? "Charging with" : "Uses", b); }
    X.card(x3, y2, w, low, "surface_container_high", 28);
    sysHead(X, x3, y2, w, "laptop", i18n::tr("Hardware"), "", "on_surface");
    fy = y2 + 54;
    const auto onOff = [](int v) { return std::string(i18n::tr(v ? "On" : "Off")); };
    static const bool nvidia = std::filesystem::exists("/proc/driver/nvidia/version");
    if (nvidia) fact(x3, fy, "NVIDIA GPU", i18n::tr(gpuinfo::nvidiaPower().asleep ? "Asleep" : "Awake"));
    if (L.overdrive >= 0) fact(x3, fy, "Screen overdrive", onOff(L.overdrive));
    if (L.bootSound >= 0) fact(x3, fy, "Sound at startup", onOff(L.bootSound));
}
bool sysHasLaptop() { static const bool fans = !syshistory::fans().empty(); return fans; }

void dashSysPaint(DashCtx& X) {
    const App& app = X.app;
    X.hit(kSyBody, 0, kSysHead, X.w, X.h - kSysHead);
    std::vector<std::pair<const char*, const char*>> views = {{"cpu", "Now"}, {"graph-up", "Last hour"}};
    if (sysHasLaptop()) views.push_back({"laptop", "Laptop"});
    planChoice(X, kSyView, views, g_sysView, 0, 0, X.w, 40);
    if (g_sysView == 1) { sysHourPaint(X, kSysHead, X.h - kSysHead); return; }
    if (g_sysView == 2) { sysLaptopPaint(X, kSysHead, X.h - kSysHead); return; }
    cairo_translate(X.cr, 0, kSysHead);
    const double w = (X.w - 2 * kSysGap) / 3, x2 = w + kSysGap, x3 = 2 * x2, half = (kSysTopH - kSysGap) / 2, low = kSysTopH + kSysGap;
    sysCpu(X, 0, 0, w, kSysTopH);
    static const bool nvidia = std::filesystem::exists("/proc/driver/nvidia/version");
    const bool own = app.res.gpu.present && app.res.gpu.vendor != "nvidia", two = own && nvidia;
    if (own) sysGpu(X, x2, 0, w, two ? half : kSysTopH, i18n::tr(app.res.gpu.vendor == "amd" ? "AMD GPU" : "Intel GPU"), app.res.gpu);
    if (nvidia) sysGpu(X, x2, two ? half + kSysGap : 0, w, two ? half : kSysTopH, i18n::tr("NVIDIA GPU"), app.res.gpuNvidia);
    if (!own && !nvidia) { X.card(x2, 0, w, kSysTopH, "surface_container_high", 28); X.text(i18n::tr("No graphics card found"), 13, false, x2, kSysTopH / 2, "on_surface_variant", 1, w, 1); }
    sysBattery(X, x3, 0, w, half);
    sysDisks(X, x3, half + kSysGap, w, half);
    sysMemory(X, 0, low, w, kSysLowH);
    sysNetwork(X, x2, low, w, kSysLowH);
    sysPrograms(X, x3, low, w, kSysLowH);
    cairo_translate(X.cr, 0, -kSysHead);
}
void dashSysClick(App& app, int id, double, double, uint32_t button) {
    if (button != 0x110) return;
    if (id >= kSyView) { g_sysView = id - kSyView; g_sysLaptop.next = {}; }
    else if (id == kSyBody && g_sysView == 0) { retractIslandCard(app); toggleTasks(); }
}
bool dashSysTick(App& app) {
    DashSys& S = g_dashSys;
    bool redraw = false;
    const auto now = std::chrono::steady_clock::now();
    if (dashReady(S.job)) {
        procstat::Sample next = S.job.get();
        const double secs = std::chrono::duration<double>(next.at - S.seen.at).count();
        if (!S.seen.procs.empty()) {
            S.top = procstat::top(S.seen, next, secs * sysconf(_SC_CLK_TCK) * std::max(1u, std::thread::hardware_concurrency()), sysconf(_SC_PAGESIZE) / 1048576.0, 5);
            redraw = true;
        }
        S.seen = std::move(next);
    }
    if (!S.job.valid() && now >= S.nextTop) {
        S.nextTop = now + std::chrono::milliseconds(S.seen.procs.empty() ? 700 : 2000);
        S.job = dashJob([] { return procstat::read(); });
    }
    if (dashReady(g_sysLaptop.job)) { g_sysLaptop.seen = g_sysLaptop.job.get(); g_sysLaptop.read = redraw = true; }
    if (g_sysView == 2 && !g_sysLaptop.job.valid() && now >= g_sysLaptop.next) {
        g_sysLaptop.next = now + std::chrono::seconds(2);
        g_sysLaptop.job = dashJob([] { return syshistory::readLaptop(); });
    }
    const int sec = clkLocalTm().tm_sec;
    if (sec == S.P.lastSec) return redraw;
    S.P.lastSec = sec;
    clkSampleResources(app, S.P);
    clkReadBattery(app, S.P);
    for (auto [v, x] : {std::pair{&S.cpu, app.res.cpu}, std::pair{&S.down, S.P.netDown}, std::pair{&S.up, S.P.netUp}}) {
        v->push_back(x);
        if (v->size() > kSysHistory) v->pop_front();
    }
    return true;
}
void dashSysShow(App&, bool on) {
    if (on) return;
    std::future<procstat::Sample> job = std::move(g_dashSys.job);  // (its answer is not wanted any more)
    g_dashSys = {};
}
const DashTab kDashSystem{"system", "cpu", "System", 828, kSysHead + kSysTopH + kSysGap + kSysLowH, dashSysPaint, dashSysClick, nullptr, nullptr, nullptr, dashSysTick, dashSysShow};
