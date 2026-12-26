// Dashboard > Weather: today and the week, side by side.
ClockPanel g_dashWx;
void dashWxPaint(DashCtx& X) {
    ClockPanel& P = g_dashWx;
    weatherSvcGet(P.wx, &P.wxSeen);
    P.hits.clear();
    ClkCtx C{X.app, P, X.cr, X.L};
    const double w = (X.w - 20) / 2;
    clkWxToday(C, 0, 0, w, clkLocalTm());
    clkWxWeek(C, w + 20, 0, w);
}
bool dashWxTick(App&) {
    WeatherData wx;
    uint64_t version = 0;
    weatherSvcGet(wx, &version);
    return version != g_dashWx.wxSeen;
}
void dashWxShow(App& app, bool) { weatherSvcWant(app, inBarLayout(app, "weather") || app.weather.open()); }  // (this tab counts by itself: 14a_weather_service.inc)
const DashTab kDashWeather{"weather", "cloud", "Weather", 772, kClkBodyH, dashWxPaint, nullptr, nullptr, nullptr, nullptr, dashWxTick, dashWxShow};
