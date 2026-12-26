// Dashboard > System: processor, memory and network next to each other, sampled once a second while it shows.
ClockPanel g_dashSys;
constexpr int kDashSysTasks = 1;
void dashSysPaint(DashCtx& X) {
    ClkCtx C{X.app, g_dashSys, X.cr, X.L};
    static const struct { const char *name, *icon; int tab; } kCols[3] = {{"CPU", "cpu", 0}, {"Memory", "server-square", 1}, {"Network", "wi-fi-router", 3}};
    const double gap = 16, w = (X.w - 2 * gap) / 3;
    for (int i = 0; i < 3; i++) {
        const double x = i * (w + gap);
        drawIcon(X.cr, kCols[i].icon, x + 4, 4, 18, X.app.color("primary"), true);
        X.text(i18n::tr(kCols[i].name), 14, true, x + 30, 13, "on_surface");
        const double pct = i == 0 ? X.app.res.cpu : i == 1 ? X.app.res.ram : -1;
        if (pct >= 0) X.text(std::to_string(static_cast<int>(std::lround(pct * 100))) + "%", 14, true, x, 13, pct >= 0.9 ? "error" : "primary", 1, w - 6, 2);
        clkResBody(C, x, 30, w, X.h - 30, kCols[i].tab);
        X.hit(kDashSysTasks, x, 0, w, X.h);
    }
}
void dashSysClick(App& app, int, double, double, uint32_t button) { if (button == 0x110) { retractIslandCard(app); toggleTasks(); } }
bool dashSysTick(App& app) {
    const int sec = clkLocalTm().tm_sec;
    if (sec == g_dashSys.lastSec) return false;
    g_dashSys.lastSec = sec;
    clkSampleResources(app, g_dashSys);
    return true;
}
const DashTab kDashSystem{"system", "cpu", "System", 772, 310, dashSysPaint, dashSysClick, nullptr, nullptr, nullptr, dashSysTick};
