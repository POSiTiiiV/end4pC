// Dashboard > Calendar: the month and the day that is picked.
ClockPanel g_dashCal;
void dashCalPaint(DashCtx& X) {
    ClockPanel& P = g_dashCal;
    const std::tm now = clkLocalTm();
    if (!P.year) { P.year = now.tm_year + 1900; P.month = now.tm_mon; }
    P.lastMin = now.tm_min;
    P.hits.clear();
    P.hover = std::max(0, X.app.ic.hover);
    ClkCtx C{X.app, P, X.cr, X.L};
    const double mw = 388;
    clkCalendar(C, 0, 0, mw, now);
    for (const auto& h : P.hits) X.hit(h.first, h.second.x, h.second.y, h.second.w, h.second.h);
    std::tm d = now;
    if (P.selY > 0) { d = {}; d.tm_year = P.selY - 1900; d.tm_mon = P.selM; d.tm_mday = P.selD; d.tm_hour = 12; std::mktime(&d); }
    const double x = mw + 20, w = X.w - x;
    X.card(x, 0, w, X.h, "primary_container");
    X.text(clkFormat("%A", d), 15, true, x + 20, 28, "on_primary_container", 0.85, w - 40);
    X.text(std::to_string(d.tm_mday), 76, true, x + 18, 84, "on_primary_container");
    X.text(clkFormat("%B %Y", d), 15, false, x + 20, 138, "on_primary_container", 0.85, w - 40);
    const long days = std::lround((std::mktime(&d) - std::time(nullptr)) / 86400.0);
    if (clkDayKey(d) != clkDayKey(now)) X.text((days >= 0 ? "+" : "") + std::to_string(days) + " " + i18n::tr("days"), 13, false, x + 20, 162, "on_primary_container", 0.7, w - 40);
}
void dashCalClick(App& app, int id, double, double, uint32_t button) {
    ClockPanel& P = g_dashCal;
    if (button != 0x110) return;
    const std::tm now = clkLocalTm();
    if (id == ClkPrev) clkShiftMonth(P, -1);
    else if (id == ClkNext) clkShiftMonth(P, 1);
    else if (id == ClkToday) { P.year = now.tm_year + 1900; P.month = now.tm_mon; P.selY = -1; }
    else if (id >= ClkDay && id < ClkDay + 42) clkPickDay(app, P, id - ClkDay);
}
bool dashCalScroll(App&, int, int dir) { clkShiftMonth(g_dashCal, dir); return true; }
bool dashCalTick(App&) { return clkLocalTm().tm_min != g_dashCal.lastMin; }
const DashTab kDashCalendar{"calendar", "calendar", "Calendar", 640, kClkBodyH, dashCalPaint, dashCalClick, nullptr, dashCalScroll, nullptr, dashCalTick};
