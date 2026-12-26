// Dashboard > AI: how much of the limits of Claude (and Codex) is used, and the Claude Code sessions that are open; a click brings one to the front.
struct AiSession { std::string state, id, folder, name; int pid = 0; long long since = 0; };
struct DashAi {
    std::vector<AiSession> list;
    bool read = false;
    int first = 0;  // the first one in sight
    std::future<std::string> job;
    std::chrono::steady_clock::time_point next{};
};
DashAi g_dashAi;
constexpr double kAiW = 780, kAiH = 316, kAiLeft = 300, kAiRow = 68;
constexpr int kAiRows = 4, kAiSession = 10;

std::string aiSpan(long long secs) {
    const long long m = std::max(0ll, secs) / 60;
    if (m >= 1440) return std::to_string(m / 1440) + " d " + std::to_string(m / 60 % 24) + " h";
    return m >= 60 ? std::to_string(m / 60) + " h " + std::to_string(m % 60) + " min" : std::to_string(m) + " min";
}
// The 5 hours are the outer ring, the week the inner one. Beside the numbers, or above them when the card has the whole height.
void aiLimitsPaint(DashCtx& X, const char* name, const char* icon, const App::BarAi& now, const App::BarAi& week, double y, double h) {
    const bool tall = h > 200;
    const double r = tall ? 72 : 44, lw = tall ? 13 : 8, cx = tall ? kAiLeft / 2 : 62, cy = tall ? 124 : y + h / 2, sz = tall ? 36 : 22;
    X.card(0, y, kAiLeft, h, "surface_container_high", 28);
    const auto tone = [](double f, const char* role) { return f >= 0.9 ? "error" : role; };
    homeRing(X, cx, cy, r, lw, now.pct, X.app.color(tone(now.pct, "primary")), X.app.color("surface_container_highest"));
    homeRing(X, cx, cy, r - lw - 5, lw, week.pct, X.app.color(tone(week.pct, "tertiary")), X.app.color("surface_container_highest"));
    drawIcon(X.cr, icon, cx - sz / 2, cy - sz / 2, static_cast<int>(sz), X.app.color("on_surface"), true);
    X.text(name, 13, true, tall ? 20 : 124, y + 22, "on_surface_variant");
    const App::BarAi* rows[2] = {&now, &week};
    for (int i = 0; i < 2; i++) {
        const double tx = tall ? 24 + i * 136 : 124, ry = tall ? 236 : cy - 12 + i * 40, room = tall ? 124 : kAiLeft - 136;
        const int w = X.text(std::to_string(static_cast<int>(std::lround(rows[i]->pct * 100))) + "%", tall ? 26 : 20, true, tx, ry, tone(rows[i]->pct, i ? "tertiary" : "primary"));
        X.textIn(i18n::tr(i ? "Weekly" : "5 hours"), 12, false, tall ? tx : tx + w + 8, tall ? ry + 24 : ry + 2, "on_surface", tall ? room : room - w - 8);
        const long long left = rows[i]->resetsAt - std::time(nullptr);
        X.textIn(left > 0 ? std::string(i18n::tr("Resets in")) + " " + aiSpan(left) : i18n::tr("Nothing used"), 11, false, tx, ry + (tall ? 43 : 18), "on_surface_variant", room);
    }
}
void dashAiPaint(DashCtx& X) {
    App& app = X.app;
    DashAi& A = g_dashAi;
    const bool claude = app.barAi[0].seen || app.claudeWeekly.seen, codex = app.cfg.aiCodex && (app.barAi[1].seen || app.codexWeekly.seen);
    const double h = codex ? (kAiH - 12) / 2 : kAiH;
    if (claude) aiLimitsPaint(X, "Claude", "claude", app.barAi[0], app.claudeWeekly, 0, h);
    else { X.card(0, 0, kAiLeft, h, "surface_container_high", 28); X.text(i18n::tr("No AI usage yet"), 13, false, 0, h / 2, "on_surface_variant", 1, kAiLeft, 1); }
    if (codex) aiLimitsPaint(X, "Codex", "openai", app.barAi[1], app.codexWeekly, h + 12, h);

    const double x = kAiLeft + 16, w = kAiW - x;
    const int n = static_cast<int>(A.list.size());
    if (!n) {
        X.card(x, 0, w, kAiH, "surface_container_high", 28);
        if (A.read) dashEmpty(X, "claude", i18n::tr("No open sessions"), i18n::tr("Start claude in a terminal and it shows up here"), x, w, kAiH / 2);
        return;
    }
    A.first = std::clamp(A.first, 0, std::max(0, n - kAiRows));
    X.text(std::to_string(n), 24, true, x + 4, 16, "primary");
    X.text(i18n::tr(n == 1 ? "open session" : "open sessions"), 14, false, x + 12 + clkTextWidth(X.L, std::to_string(n), 24, true), 18, "on_surface_variant");
    for (int k = A.first; k < std::min(n, A.first + kAiRows); k++) {
        const AiSession& s = A.list[static_cast<size_t>(k)];
        const double y = kAiH - (kAiRows - (k - A.first)) * (kAiRow + 2) + 2;
        const bool waits = s.state == "waiting", works = s.state == "working", hot = X.hot(kAiSession + k);
        const char* tone = waits ? "tertiary" : works ? "primary" : "surface_container_highest";
        X.hit(kAiSession + k, x, y, w, kAiRow);
        X.card(x, y, w, kAiRow, hot ? "surface_container_highest" : "surface_container_high", 22);
        shapePath(X.cr, waits ? "Cookie9Sided" : works ? "Sunny" : "Circle", x + 12, y + 12, 44);
        setSource(X.cr, app.color(tone));
        cairo_fill(X.cr);
        drawIcon(X.cr, waits ? "chat-round-unread" : works ? "magic-stick-3" : "check-circle", x + 23, y + 23, 22, app.color(waits ? "on_tertiary" : works ? "on_primary" : "on_surface_variant"), true);
        X.textIn(s.name, 14, true, x + 70, y + 24, "on_surface", w - 230);
        X.textIn(s.folder + (s.since ? "  ·  " + aiSpan(std::time(nullptr) - s.since) : "") + (s.pid ? "" : std::string("  ·  ") + i18n::tr("in the background")), 12, false, x + 70, y + 45, "on_surface_variant", w - 86);
        X.textIn(i18n::tr(waits ? "Waiting for you" : works ? "Working" : "Ready"), 12, true, x + w - 154, y + 24, waits ? "tertiary" : works ? "primary" : "on_surface_variant", 138, 1, 2);
    }
}
// Its window: the one whose process started it. One terminal can have several windows, so the one with its name in the title wins.
std::string aiWindow(int pid, const std::string& name) {
    std::istringstream in(wmWindowsPidTsv());
    std::string best;
    for (std::string line; std::getline(in, line);) {
        std::istringstream l(line);
        std::string f[5];
        for (std::string& v : f) std::getline(l, v, '\t');
        if (!trayPidIsAbove(std::atoi(f[2].c_str()), pid)) continue;
        if (f[4].find(name) != std::string::npos) return f[0];
        if (best.empty()) best = f[0];
    }
    return best;
}
void dashAiClick(App& app, int id, double, double, uint32_t button) {
    const size_t k = static_cast<size_t>(id - kAiSession);
    if (id < kAiSession || k >= g_dashAi.list.size() || button != 0x110) return;
    const AiSession s = g_dashAi.list[k];
    if (s.pid) {
        std::thread([s] {
            const std::string at = aiWindow(s.pid, s.name);
            if (!at.empty()) dashPost([at](App& app) { wmFocusWindow(at); if (!g_dash.pinned) retractIslandCard(app); });
        }).detach();
    } else if (s.id != "-") {
        runDetached({app.cfg.terminal.c_str(), "-e", "claude", "attach", s.id.c_str()});
        if (!g_dash.pinned) retractIslandCard(app);
    }
}
bool dashAiScroll(App&, int, int dir) {
    const int most = static_cast<int>(g_dashAi.list.size()) - kAiRows;
    if (most <= 0) return false;
    g_dashAi.first = std::clamp(g_dashAi.first + dir, 0, most);
    return true;
}
bool dashAiTick(App&) {
    DashAi& A = g_dashAi;
    const auto now = std::chrono::steady_clock::now();
    if (dashReady(A.job)) {
        std::istringstream in(A.job.get());
        A.list.clear();
        A.read = true;
        for (std::string line; std::getline(in, line);) {
            std::istringstream l(line);
            std::string f[6];
            for (std::string& v : f) std::getline(l, v, '\t');
            if (!f[5].empty()) A.list.push_back({f[0], f[2], f[4], notes_ui::validUtf8(f[5]), std::atoi(f[1].c_str()), std::atoll(f[3].c_str())});
        }
        return true;
    }
    if (!A.job.valid() && now >= A.next) {
        A.next = now + std::chrono::seconds(3);
        A.job = dashJob([script = assetsDir() + "/../scripts/claude_sessions.py"] { return captureArgv({"python3", "-I", script}); });
    }
    return false;
}
void dashAiShow(App&, bool on) { if (on) { g_dashAi.first = 0; g_dashAi.next = {}; } }
const DashTab kDashAi{"ai", "claude", "AI", kAiW, kAiH, dashAiPaint, dashAiClick, nullptr, dashAiScroll, nullptr, dashAiTick, dashAiShow};
