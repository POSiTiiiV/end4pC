// Dashboard > Weather: the sky as a moving scene, a day of hours as a curve, the week, the sun, and a second city to look at.
struct DashWx {
    WeatherData wx, wx2;  // of the first city (the weather service) and of the second one
    uint64_t seen = 0;
    int which = 0;
    std::string city2;    // "": none
    bool read = false, failed = false;
    std::future<std::pair<bool, WeatherData>> job;
    std::chrono::steady_clock::time_point asked{}, start = std::chrono::steady_clock::now();
    DashField field;
    const WeatherData& now() const { return which ? wx2 : wx; }
};
DashWx g_dashWx;
enum { kWxReload = 1, kWxCity = 2, kWxCity2 = 3, kWxAdd = 4, kWxDrop = 5, kWxField = 6 };
constexpr double kWxGap = 10, kWxLeft = 440, kWxHeroH = 212, kWxLowH = 174;
std::string wxCityFile() { return stateDir() + "/weather-city2.txt"; }

double wxNoise(int i) { const double v = std::sin(i * 127.1 + 311.7) * 43758.5453; return v - std::floor(v); }  // (0..1, always the same for i)
void wxCloud(cairo_t* cr, double x, double y, double s, double alpha) {
    cairo_push_group(cr);
    cairo_set_source_rgb(cr, 1, 1, 1);
    for (const auto& [cx, cy, r] : {std::tuple{0.26, 0.62, 0.2}, std::tuple{0.5, 0.42, 0.3}, std::tuple{0.76, 0.58, 0.22}}) {
        cairo_new_sub_path(cr);
        cairo_arc(cr, x + cx * s, y + cy * s, r * s, 0, 2 * M_PI);
    }
    cairo_fill(cr);
    roundedRect(cr, x + 0.06 * s, y + 0.5 * s, 0.92 * s, 0.32 * s, 0.16 * s);
    cairo_fill(cr);
    cairo_pop_group_to_source(cr);
    cairo_paint_with_alpha(cr, alpha);
}
// What the sky does, in a w x h box, t seconds after the tab opened.
void wxScene(cairo_t* cr, const WeatherData& W, double w, double h, double t) {
    const int c = W.code;
    const bool snow = (c >= 71 && c <= 77) || c == 85 || c == 86, storm = c >= 95, rain = storm || (c >= 51 && c <= 67) || (c >= 80 && c <= 82), fog = c == 45 || c == 48;
    const bool wet = rain || snow;
    const double sx = w - 92, sy = 78;
    if (!W.day) {
        for (int i = 0; i < 46; i++) {
            const double r = 0.6 + 1.3 * wxNoise(i + 300), tw = 0.55 + 0.45 * std::sin(t * (0.7 + 1.6 * wxNoise(i + 200)) + i);
            cairo_new_path(cr);
            cairo_arc(cr, w * wxNoise(i), h * 0.86 * wxNoise(i + 100), r, 0, 2 * M_PI);
            cairo_set_source_rgba(cr, 1, 1, 1, (wet || fog || c == 3 ? 0.25 : 0.9) * tw);
            cairo_fill(cr);
        }
    }
    if (!wet && !fog && c != 3) {
        if (W.day) {
            const double breath = 1 + 0.03 * std::sin(t * 1.1);
            for (const auto& [size, alpha, turn] : {std::tuple{210.0, 0.14, 0.05}, std::tuple{158.0, 0.24, -0.08}, std::tuple{112.0, 1.0, 0.12}}) {
                cairo_save(cr);
                cairo_translate(cr, sx, sy);
                cairo_rotate(cr, t * turn);
                shapePath(cr, "VerySunny", -size * breath / 2, -size * breath / 2, size * breath);
                cairo_restore(cr);
                cairo_set_source_rgba(cr, 1.0, 0.84, 0.42, alpha);
                cairo_fill(cr);
            }
        } else {
            for (const auto& [r, alpha] : {std::pair{74.0, 0.07}, std::pair{56.0, 0.12}}) {
                cairo_new_path(cr);
                cairo_arc(cr, sx, sy, r + 2 * std::sin(t), 0, 2 * M_PI);
                cairo_set_source_rgba(cr, 1, 1, 1, alpha);
                cairo_fill(cr);
            }
            cairo_push_group(cr);
            cairo_new_path(cr);
            cairo_arc(cr, sx, sy, 38, 0, 2 * M_PI);
            cairo_set_source_rgb(cr, 1.0, 0.96, 0.86);
            cairo_fill(cr);
            cairo_set_operator(cr, CAIRO_OPERATOR_DEST_OUT);
            cairo_arc(cr, sx + 18, sy - 12, 32, 0, 2 * M_PI);
            cairo_fill(cr);
            cairo_pop_group_to_source(cr);
            cairo_paint(cr);
        }
    }
    const int clouds = c == 0 ? 0 : c == 1 ? 1 : c == 2 ? 3 : 5;
    for (int i = 0; i < clouds; i++) {
        const double s = 90 + 80 * wxNoise(i + 40), span = w + s + 40, x = std::fmod(span * wxNoise(i + 50) + t * (4 + 7 * wxNoise(i + 60)), span) - s - 20;
        wxCloud(cr, x, -14 + 74 * wxNoise(i + 70) - (wet ? 26 : 0), s, (W.day ? 0.5 : 0.22) * (0.7 + 0.3 * wxNoise(i + 80)));
    }
    if (fog) for (int i = 0; i < 6; i++) {
        const double fw = 180 + 160 * wxNoise(i + 20), x = w * wxNoise(i + 30) - fw / 2 + 34 * std::sin(t * 0.25 + i * 1.7);
        roundedRect(cr, x, 24 + i * 29, fw, 14, 7);
        cairo_set_source_rgba(cr, 1, 1, 1, 0.2);
        cairo_fill(cr);
    }
    if (rain) {
        const int drops = c <= 57 ? 34 : 70;
        cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
        cairo_set_line_width(cr, 2);
        cairo_new_path(cr);
        for (int i = 0; i < drops; i++) {
            const double len = 9 + 10 * wxNoise(i + 400), v = 210 + 150 * wxNoise(i + 500), y = std::fmod(h * wxNoise(i + 600) + t * v, h + 40) - 20;
            const double x = (w + 40) * wxNoise(i + 700) - y * 0.16;
            cairo_move_to(cr, x, y);
            cairo_line_to(cr, x - len * 0.16, y + len);
        }
        cairo_set_source_rgba(cr, 0.86, 0.93, 1, 0.5);
        cairo_stroke(cr);
    }
    if (snow) for (int i = 0; i < 54; i++) {
        const double y = std::fmod(h * wxNoise(i + 600) + t * (18 + 26 * wxNoise(i + 500)), h + 16) - 8, x = w * wxNoise(i + 700) + 10 * std::sin(t * (0.6 + wxNoise(i)) + i);
        cairo_new_path(cr);
        cairo_arc(cr, x, y, 1.4 + 2.4 * wxNoise(i + 800), 0, 2 * M_PI);
        cairo_set_source_rgba(cr, 1, 1, 1, 0.8);
        cairo_fill(cr);
    }
    if (storm) {
        const int round = static_cast<int>(t / 3.7);
        const double at = t - round * 3.7 - 2.2 * wxNoise(round), on = at < 0 || at > 0.45 ? 0 : at < 0.08 ? 1 : at < 0.14 ? 0.25 : 1 - (at - 0.14) / 0.31;
        if (on > 0) {
            cairo_set_source_rgba(cr, 1, 1, 1, 0.22 * on);
            cairo_paint(cr);
            const double bx = w * (0.55 + 0.35 * wxNoise(round + 9));
            cairo_new_path(cr);
            cairo_move_to(cr, bx + 16, 30);
            for (const auto& [dx, y] : {std::pair{-8, 84}, std::pair{6, 84}, std::pair{-14, 146}, std::pair{26, 70}, std::pair{10, 70}, std::pair{30, 30}}) cairo_line_to(cr, bx + dx, y);
            cairo_close_path(cr);
            cairo_set_source_rgba(cr, 1.0, 0.9, 0.5, on);
            cairo_fill(cr);
        }
    }
}

// "Rain in 3 h", from the hours to come; "" when the data does not say.
std::string wxRainSoon(const WeatherData& W) {
    int known = 0;
    for (size_t i = 0; i < W.next.size() && i < 12; i++) {
        const HourW& h = W.next[i];
        if (h.rain < 0) continue;
        known++;
        if (h.rain < 50 && h.mm < 0.3) continue;
        const bool snow = (h.code >= 71 && h.code <= 77) || h.code == 85 || h.code == 86;
        const std::string what = i18n::tr(snow ? "Snow" : "Rain");
        return (i == 0 ? what + " " + i18n::tr("now") : what + " " + i18n::tr("in") + " " + std::to_string(i) + " h") + (h.rain > 0 ? "  ·  " + std::to_string(h.rain) + "%" : "");
    }
    return known ? i18n::tr("No rain in the next 12 hours") : "";
}

void wxHero(DashCtx& X, double w, double h) {
    DashWx& S = g_dashWx;
    const WeatherData& W = S.now();
    cairo_t* cr = X.cr;
    const Color white{1, 1, 1};
    const auto put = [&](const std::string& s, double px, bool bold, double x, double cy, double alpha = 1) { return clkText(cr, X.L, s, px, bold, x, cy, white, alpha); };
    cairo_save(cr);
    roundedRect(cr, 0, 0, w, h, 28);
    ClipGroup clip;
    beginClipGroup(cr, clip);
    Color top, bottom;
    weatherSky(X.app, W, top, bottom);
    cairo_pattern_t* sky = cairo_pattern_create_linear(0, 0, w * 0.3, h);
    cairo_pattern_add_color_stop_rgb(sky, 0, top.r, top.g, top.b);
    cairo_pattern_add_color_stop_rgb(sky, 1, bottom.r, bottom.g, bottom.b);
    cairo_set_source(cr, sky);
    cairo_paint(cr);
    cairo_pattern_destroy(sky);
    if (W.ok) wxScene(cr, W, w, h, g_animEnabled ? std::chrono::duration<double>(std::chrono::steady_clock::now() - S.start).count() : 0);
    endClipGroup(cr, clip);
    cairo_restore(cr);

    const auto pill = [&](int id, double x, double y, const std::string& label, const char* icon, bool on, double maxW = 150) {
        const double tw = label.empty() ? 0 : std::min<double>(maxW, clkTextWidth(X.L, label, 13, true)), pw = label.empty() ? 32 : tw + (icon ? 44 : 26);
        roundedRect(cr, x, y, pw, 32, 16);
        cairo_set_source_rgba(cr, 1, 1, 1, (on ? 0.3 : 0.14) + (X.down(id) ? 0.14 : X.hot(id) ? 0.08 : 0));
        cairo_fill(cr);
        if (icon) drawIcon(cr, icon, x + (label.empty() ? 7 : 11), y + 7, 18, white, on);
        if (!label.empty()) {
            pango_layout_set_width(X.L, static_cast<int>((tw + 1) * PANGO_SCALE));
            pango_layout_set_ellipsize(X.L, PANGO_ELLIPSIZE_END);
            put(label, 13, true, x + (icon ? 34 : 13), y + 16);
            pango_layout_set_width(X.L, -1);
            pango_layout_set_ellipsize(X.L, PANGO_ELLIPSIZE_NONE);
        }
        if (id > 0) X.hit(id, x, y, pw, 32);
        return x + pw + 6;
    };
    double x = 16;
    if (S.field.focus) dashFieldPaint(X, S.field, kWxField, "map-point", i18n::tr("City, then Enter"), 14, 12, 250, 36);
    else {
        x = pill(kWxCity, x, 14, S.wx.city.empty() ? i18n::tr("Here") : S.wx.city, "gps", S.which == 0);
        if (S.city2.empty()) pill(kWxAdd, x, 14, "", "add-circle", false);
        else {
            x = pill(kWxCity2, x, 14, S.wx2.city.empty() ? S.city2 : S.wx2.city, "map-point", S.which == 1);
            if (S.which == 1) pill(kWxDrop, x, 14, "", "close-circle", false);
        }
    }
    if (!W.ok) { put(i18n::tr(S.which && S.failed ? "This city could not be found" : "Loading…"), 16, true, 20, h / 2 + 10, 0.9); return; }
    std::string label, icon;
    weatherDescribe(W.code, W.day, label, icon);
    const int nw = put(std::to_string(static_cast<int>(std::lround(W.temp))), 80, true, 16, 96);
    put("°", 44, true, 18 + nw, 80);
    put(i18n::tr(label.c_str()), 18, true, 20, 154);
    put("↑ " + clkDeg(W.hi) + "   ↓ " + clkDeg(W.lo), 14, true, 20 + 14 + clkTextWidth(X.L, i18n::tr(label.c_str()), 18, true), 155, 0.85);
    const std::string soon = wxRainSoon(W);
    if (!soon.empty()) pill(0, 16, h - 42, soon, "umbrella", false, 300);
    pill(kWxReload, w - 48, h - 46, "", "refresh", false);
}

// A day of hours: the temperature as a curve, how likely rain is as drops of colour under it.
void wxHours(DashCtx& X, double x, double y, double w, double h) {
    const WeatherData& W = g_dashWx.now();
    cairo_t* cr = X.cr;
    X.card(x, y, w, h, "surface_container_high", 28);
    const size_t n = W.next.size();
    if (n < 4) { X.text(i18n::tr("Loading…"), 13, false, x, y + h / 2, "on_surface_variant", 1, w, 1); return; }
    double lo = 1e9, hi = -1e9;
    for (const HourW& a : W.next) { lo = std::min(lo, a.temp); hi = std::max(hi, a.temp); }
    const double x0 = x + 28, step = (w - 56) / (n - 1), y0 = y + 72, ch = 44, base = y + h - 30;
    const auto px = [&](size_t i) { return x0 + i * step; };
    const auto py = [&](size_t i) { return y0 + (hi - W.next[i].temp) / std::max(1.0, hi - lo) * ch; };
    for (size_t i = 0; i < n; i++) {
        if (W.next[i].rain <= 5) continue;
        const double bh = 4 + 26 * W.next[i].rain / 100.0, bw = std::min(10.0, step - 4);
        roundedRect(cr, px(i) - bw / 2, base - bh, bw, bh, std::min(bw / 2, bh / 2));
        setSource(cr, X.app.color("tertiary"), 0.3 + 0.6 * W.next[i].rain / 100.0);
        cairo_fill(cr);
    }
    cairo_new_path(cr);
    cairo_move_to(cr, px(0), py(0));
    for (size_t i = 1; i < n; i++) {
        const double mid = (px(i - 1) + px(i)) / 2;
        cairo_curve_to(cr, mid, py(i - 1), mid, py(i), px(i), py(i));
    }
    cairo_path_t* line = cairo_copy_path(cr);
    cairo_line_to(cr, px(n - 1), base);
    cairo_line_to(cr, px(0), base);
    cairo_close_path(cr);
    cairo_pattern_t* fade = cairo_pattern_create_linear(0, y0, 0, base);
    const Color p = X.app.color("primary");
    cairo_pattern_add_color_stop_rgba(fade, 0, p.r, p.g, p.b, 0.28);
    cairo_pattern_add_color_stop_rgba(fade, 1, p.r, p.g, p.b, 0);
    cairo_set_source(cr, fade);
    cairo_fill(cr);
    cairo_pattern_destroy(fade);
    cairo_append_path(cr, line);
    cairo_path_destroy(line);
    cairo_set_line_width(cr, 3.5);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    setSource(cr, p);
    cairo_stroke(cr);
    shapePath(cr, "Cookie9Sided", px(0) - 8, py(0) - 8, 16);
    setSource(cr, X.app.color("tertiary"));
    cairo_fill(cr);
    for (size_t i = 0; i < n; i += 3) {
        const HourW& a = W.next[i];
        std::string label, icon;
        weatherDescribe(a.code, a.day, label, icon);
        const double cx = std::clamp(px(i), x + 28, x + w - 28);
        drawIcon(cr, icon, cx - 10, y + 12, 20, X.app.color(i ? "on_surface" : "primary"), true);
        X.text(clkDeg(a.temp), 13, true, cx - 24, y + 46, "on_surface", 1, 48, 1);
        X.text(weatherHourLabel(X.app, i ? a.hour : -1), 11, false, cx - 28, y + h - 15, "on_surface_variant", 1, 56, 1);
    }
}

void wxWeek(DashCtx& X, double x, double y, double w, double h) {
    const WeatherData& W = g_dashWx.now();
    cairo_t* cr = X.cr;
    X.card(x, y, w, h, "surface_container_high", 28);
    if (W.nDays == 0) { X.text(i18n::tr("Loading…"), 13, false, x, y + h / 2, "on_surface_variant", 1, w, 1); return; }
    double lo = 1e9, hi = -1e9;
    for (int i = 0; i < W.nDays; i++) { lo = std::min(lo, W.days[i].lo); hi = std::max(hi, W.days[i].hi); }
    const double span = std::max(1.0, hi - lo), rowH = (h - 20) / 7, bx = x + 186, bw = w - 186 - 58;
    for (int i = 0; i < W.nDays; i++) {
        const DayW& d = W.days[i];
        const double cy = y + 10 + (i + 0.5) * rowH;
        if (i == 0) { roundedRect(cr, x + 8, cy - rowH / 2, w - 16, rowH, rowH / 2); setSource(cr, X.app.color("primary"), 0.14); cairo_fill(cr); }
        std::tm tm{};
        tm.tm_year = d.year - 1900; tm.tm_mon = d.mon; tm.tm_mday = d.mday; tm.tm_hour = 12;
        std::mktime(&tm);
        std::string label, icon;
        weatherDescribe(d.code, true, label, icon);
        X.textIn(i == 0 ? std::string(i18n::tr("Today")) : clkFormat("%A", tm), 13, i == 0, x + 20, cy, i == 0 ? "primary" : "on_surface", 88);
        drawIcon(cr, icon, x + 114, cy - 10, 20, X.app.color("on_surface"), true);
        X.text(clkDeg(d.lo), 13, false, x + 140, cy, "on_surface_variant", 1, 36, 2);
        roundedRect(cr, bx, cy - 4, bw, 8, 4);
        setSource(cr, X.app.color("on_surface"), 0.1);
        cairo_fill(cr);
        const double a = bx + (d.lo - lo) / span * bw, b = std::max(a + 8, bx + (d.hi - lo) / span * bw);
        cairo_pattern_t* warm = cairo_pattern_create_linear(bx, 0, bx + bw, 0);  // (cold left, warm right: the same colour is the same temperature in every row)
        const Color c0 = X.app.color("tertiary"), c1 = X.app.color("primary");
        cairo_pattern_add_color_stop_rgb(warm, 0, c0.r, c0.g, c0.b);
        cairo_pattern_add_color_stop_rgb(warm, 1, c1.r, c1.g, c1.b);
        roundedRect(cr, a, cy - 4, b - a, 8, 4);
        cairo_set_source(cr, warm);
        cairo_fill(cr);
        cairo_pattern_destroy(warm);
        X.text(clkDeg(d.hi), 13, true, bx + bw + 8, cy, "on_surface");
    }
}

void wxSun(DashCtx& X, double x, double y, double w, double h) {
    const WeatherData& W = g_dashWx.now();
    cairo_t* cr = X.cr;
    X.card(x, y, w, h, "secondary_container", 28);
    const char* ink = "on_secondary_container";
    drawIcon(cr, "sunrise", x + 16, y + 13, 18, X.app.color(ink), true);
    X.text(i18n::tr("Sun"), 14, true, x + 42, y + 22, ink);
    if (W.sunrise < 0 || W.sunset <= W.sunrise) return;
    const std::time_t local = std::time(nullptr) + W.utcOffset;  // (the clock of that city)
    std::tm tm{};
    gmtime_r(&local, &tm);
    const double minute = tm.tm_hour * 60 + tm.tm_min, f = (minute - W.sunrise) / (W.sunset - W.sunrise);
    const double r = w / 2 - 24, cx = x + w / 2, cy = y + h - 34, ry = std::min(r, 82.0);
    const auto arc = [&](double from, double to) {
        cairo_new_path(cr);
        for (int i = 0; i <= 40; i++) { const double a = M_PI * (1 - from - (to - from) * i / 40); cairo_line_to(cr, cx + r * std::cos(a), cy - ry * std::sin(a)); }
        cairo_stroke(cr);
    };
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_width(cr, 6);
    setSource(cr, X.app.color(ink), 0.14);
    arc(0, 1);
    if (f > 0) { setSource(cr, X.app.color("primary")); arc(0, std::min(1.0, f)); }
    if (f >= 0 && f <= 1) {
        const double a = M_PI * (1 - f);
        shapePath(cr, "VerySunny", cx + r * std::cos(a) - 13, cy - ry * std::sin(a) - 13, 26);
        setSource(cr, X.app.color("tertiary"));
        cairo_fill(cr);
    }
    const bool up = f >= 0 && f <= 1;
    const double left = (up ? W.sunset - minute : minute < W.sunrise ? W.sunrise - minute : 1440 - minute + W.sunrise) * 60;
    X.text(clkDuration(static_cast<long long>(left)), 14, true, x, cy - 22, ink, 1, w, 1);
    X.text(i18n::tr(up ? "to sunset" : "to sunrise"), 11, false, x, cy - 5, ink, 0.8, w, 1);
    X.text(clkMinutesText(X.app, W.sunrise), 12, true, x + 14, y + h - 15, ink);
    X.text(clkMinutesText(X.app, W.sunset), 12, true, x, y + h - 15, ink, 1, w - 14, 2);
}

void wxTile(DashCtx& X, double x, double y, double w, double h, const char* icon, const std::string& value, const char* name, const char* role, const char* ink) {
    X.card(x, y, w, h, role, 24);
    drawIcon(X.cr, icon, x + 10, y + 11, 18, X.app.color(ink), true);
    X.textIn(i18n::tr(name), 11, false, x + 30, y + 20, ink, w - 36, 0.85);
    X.textIn(value, std::min(21.0, 21 * (w - 22) / clkTextWidth(X.L, value, 21, true)), true, x + 12, y + h - 24, ink, w - 20);
}

void dashWxPaint(DashCtx& X) {
    const WeatherData& W = g_dashWx.now();
    const double rx = kWxLeft + kWxGap, rw = X.w - rx, ly = kWxHeroH + kWxGap, sw = 156, tx = rx + sw + kWxGap, tw = (X.w - tx - kWxGap) / 2, th = (kWxLowH - kWxGap) / 2;
    wxHero(X, kWxLeft, kWxHeroH);
    wxHours(X, 0, ly, kWxLeft, kWxLowH);
    wxWeek(X, rx, 0, rw, kWxHeroH);
    wxSun(X, rx, ly, sw, kWxLowH);
    int rain = -1;
    for (size_t i = 0; i < W.next.size() && i < 12; i++) rain = std::max(rain, W.next[i].rain);
    wxTile(X, tx, ly, tw, th, "waterdrop", W.humidity >= 0 ? std::to_string(W.humidity) + "%" : "–", "Humidity", "surface_container_high", "on_surface");
    wxTile(X, tx + tw + kWxGap, ly, tw, th, "wind", W.ok ? std::to_string(static_cast<int>(std::lround(W.wind))) + " km/h" : "–", "Wind", "surface_container_high", "on_surface");
    wxTile(X, tx, ly + th + kWxGap, tw, th, "thermometer", W.ok ? clkDeg(W.feels) : "–", "Feels like", "tertiary_container", "on_tertiary_container");
    wxTile(X, tx + tw + kWxGap, ly + th + kWxGap, tw, th, "umbrella", rain >= 0 ? std::to_string(rain) + "%" : "–", "Rain", "primary_container", "on_primary_container");
}

void wxAsk2(App& app) {
    DashWx& S = g_dashWx;
    if (S.city2.empty() || S.job.valid()) return;
    S.asked = std::chrono::steady_clock::now();
    S.failed = false;
    S.job = dashJob([city = S.city2, unit = app.cfg.weatherUnit] { WeatherData w; const bool ok = wsRead(city, unit, w); return std::pair{ok, w}; });
}
void wxSetCity2(App& app, const std::string& city) {
    DashWx& S = g_dashWx;
    std::error_code ec;
    std::filesystem::create_directories(stateDir(), ec);
    std::ofstream(wxCityFile() + ".tmp", std::ios::trunc) << city << "\n";
    std::filesystem::rename(wxCityFile() + ".tmp", wxCityFile(), ec);
    S.city2 = city;
    S.wx2 = {};
    S.job = {};
    S.which = city.empty() ? 0 : 1;
    wxAsk2(app);
}
bool dashWxTick(App& app) {
    DashWx& S = g_dashWx;
    g_dash.pollMs = g_animEnabled ? 40 : 100;
    bool redraw = g_animEnabled && S.now().ok;
    uint64_t version = 0;
    WeatherData wx;
    weatherSvcGet(wx, &version);
    if (version != S.seen) { S.seen = version; S.wx = wx; redraw = true; }
    if (dashReady(S.job)) {
        auto [ok, w] = S.job.get();
        S.failed = !ok;
        if (ok) S.wx2 = w;
        redraw = true;
    }
    const auto age = std::chrono::steady_clock::now() - S.asked;
    if (S.wx2.ok && S.wx2.unit != app.cfg.weatherUnit) { S.wx2 = {}; wxAsk2(app); }
    if (!S.city2.empty() && age > (S.failed ? std::chrono::minutes(1) : std::chrono::minutes(std::max(10, app.cfg.weatherInterval)))) wxAsk2(app);
    return redraw;
}
void dashWxShow(App& app, bool on) {
    DashWx& S = g_dashWx;
    weatherSvcWant(app, inBarLayout(app, "weather") || app.weather.open() || (app.deskClock.open() && app.cfg.clockStyle == "daily"));  // (this tab counts by itself: 14a_weather_service.inc)
    S.field = {};
    if (!on) return;
    if (!S.read) {
        S.read = true;
        std::ifstream f(wxCityFile());
        std::getline(f, S.city2);
    }
    if (!S.wx2.ok) wxAsk2(app);
    dashWxTick(app);
}
void dashWxClick(App& app, int id, double, double, uint32_t button) {
    DashWx& S = g_dashWx;
    if (button != 0x110) return;
    if (id != kWxField) S.field.focus = false;
    if (id == kWxReload) { if (S.which) wxAsk2(app); else weatherSvcRefreshNow(); }
    else if (id == kWxCity || id == kWxCity2) S.which = id == kWxCity2;
    else if (id == kWxAdd) S.field = {"", true, false};
    else if (id == kWxDrop) wxSetCity2(app, "");
}
bool dashWxKey(App& app, uint32_t key) {
    DashWx& S = g_dashWx;
    if (!S.field.focus) return false;
    const bool taken = dashFieldKey(app, S.field, key);
    if (S.field.entered) {
        const std::string city = trimmed(S.field.text);
        S.field = {};
        if (!city.empty()) wxSetCity2(app, city);
    }
    return taken || key == KEY_TAB;
}
const DashTab kDashWeather{"weather", "cloud", "Weather", 828, kWxHeroH + kWxGap + kWxLowH, dashWxPaint, dashWxClick, nullptr, nullptr, dashWxKey, dashWxTick, dashWxShow};
