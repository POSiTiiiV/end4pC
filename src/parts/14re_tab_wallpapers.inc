// Dashboard > Wallpapers: a quick pick. The pictures, their thumbnails and the way one is set are those of the wallpaper picker (app.sel); so are the
// rules for several wallpapers at once: a click fills the tile that is chosen on the small screen.
struct DashWp {
    struct Lists { std::vector<std::string> all, recent, favourite; };
    struct Theme { std::string id, name; std::array<Color, 4> c; };  // surface, primary, secondary, tertiary
    Lists lists;
    std::vector<std::string> shown, random;
    std::future<Lists> job;
    std::future<std::string> schemeJob, themeJob;
    std::string schemesFor, themesFor;
    std::map<std::string, std::array<Color, 3>> schemes;
    std::vector<Theme> themes;
    DashField query;
    int filter = 0;                 // Recent, New, Random, Favourites
    double scroll = 0, max = 0, themeX = 0, themeMax = 0;
    bool loaded = false, waiting = false;  // waiting: a picture on the screen is not there yet
};
DashWp g_dashWp;
enum { kWpSearch = 1, kWpSurprise = 2, kWpPicker = 3, kWpDark = 4, kWpLight = 5, kWpFilter = 10, kWpScheme = 20, kWpTheme = 100, kWpScreen = 400, kWpPic = 1000 };
constexpr double kWpW = 828, kWpH = 388, kWpLeft = 560, kWpGridY = 92, kWpCellW = 181, kWpCellH = 106, kWpGap = 8, kWpRx = kWpLeft + 16, kWpRw = kWpW - kWpRx;

void wpFill() {
    DashWp& S = g_dashWp;
    const std::string want = lowerCopy(trimmed(S.query.text));
    const auto& from = !want.empty() || S.filter == 1 ? S.lists.all : S.filter == 0 ? S.lists.recent : S.filter == 2 ? S.random : S.lists.favourite;
    S.shown.clear();
    for (const std::string& p : from) if (want.empty() || lowerCopy(baseName(dirName(p), false) + "/" + baseName(p, true)).find(want) != std::string::npos) S.shown.push_back(p);  // (its folder too: often that is the name)
    S.scroll = 0;
}
void wpShuffle() {
    static std::mt19937 dice{std::random_device{}()};
    g_dashWp.random = g_dashWp.lists.all;
    std::shuffle(g_dashWp.random.begin(), g_dashWp.random.end(), dice);
}
void wpFree(App& app) {  // the pictures belong to the picker: while it is open they are its business
    if (app.sel.open()) return;
    for (auto& [path, surf] : app.sel.thumbs) if (surf) cairo_surface_destroy(surf);
    app.sel.thumbs.clear();
    app.sel.requested.clear();
    app.sel.jobs.clear();
}
cairo_surface_t* wpPicture(App& app, const std::string& path, int& budget) {  // null: not loaded yet (a few per frame, the rest in the next ones)
    if (path.empty()) return nullptr;
    if (!app.sel.thumbs.count(path) && budget-- <= 0) { g_dashWp.waiting = true; return nullptr; }
    cairo_surface_t* pic = thumbFor(app, path);
    if (!pic && !app.sel.thumbs.count(path)) g_dashWp.waiting = true;
    return pic;
}
void wpCover(cairo_t* cr, cairo_surface_t* img, double x, double y, double w, double h, double r) {
    const double iw = std::max(1, cairo_image_surface_get_width(img)), ih = std::max(1, cairo_image_surface_get_height(img)), k = std::max(w / iw, h / ih);
    cairo_save(cr);
    roundedRect(cr, x, y, w, h, r);
    cairo_translate(cr, x + (w - iw * k) / 2, y + (h - ih * k) / 2);
    cairo_scale(cr, k, k);
    cairo_set_source_surface(cr, img, 0, 0);
    cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_GOOD);
    cairo_fill(cr);
    cairo_restore(cr);
}
void wpRing(cairo_t* cr, const Rect& r, double radius, const Color& c, double line) {
    roundedRect(cr, r.x + line / 2, r.y + line / 2, r.w - line, r.h - line, radius);
    cairo_set_line_width(cr, line);
    setSource(cr, c);
    cairo_stroke(cr);
}

void wpGrid(DashCtx& X, int& budget) {
    App& app = X.app;
    DashWp& S = g_dashWp;
    const double view = kWpH - kWpGridY, pitch = kWpCellH + kWpGap;
    const int rows = (static_cast<int>(S.shown.size()) + 2) / 3;
    S.max = std::max(0.0, rows * pitch - kWpGap - view);
    S.scroll = std::clamp(S.scroll, 0.0, S.max);
    if (S.shown.empty()) {
        X.card(0, kWpGridY, kWpLeft, view, "surface_container_high", 28);
        const char* why = !S.loaded ? "Looking for wallpapers…" : S.lists.all.empty() ? "There are no pictures in the wallpaper folder" : !S.query.text.empty() ? "Nothing with this name" : S.filter == 3 ? "No favourites yet" : "Nothing here yet";
        drawIcon(X.cr, "gallery-wide", kWpLeft / 2 - 20, kWpGridY + view / 2 - 48, 40, app.color("on_surface_variant"), true);
        X.textIn(i18n::tr(why), 14, true, 16, kWpGridY + view / 2 + 14, "on_surface_variant", kWpLeft - 32, 1, 1);
        return;
    }
    const std::string now = selectorWallpaper(app);
    cairo_save(X.cr);
    roundedRect(X.cr, 0, kWpGridY, kWpLeft, view, 20);
    cairo_clip(X.cr);
    for (int i = static_cast<int>(S.scroll / pitch) * 3; i < static_cast<int>(S.shown.size()); i++) {
        const Rect r{(i % 3) * (kWpCellW + kWpGap), kWpGridY + (i / 3) * pitch - S.scroll, kWpCellW, kWpCellH};
        if (r.y >= kWpH) break;
        if (i >= 8000) break;
        const std::string& path = S.shown[static_cast<size_t>(i)];
        const int id = kWpPic + i;
        const double top = std::max(r.y, kWpGridY), bottom = std::min(r.y + r.h, kWpH);
        if (bottom > top) X.hit(id, r.x, top, r.w, bottom - top);
        const bool chosen = path == now;
        const double radius = X.down(id) ? 10 : chosen ? 32 : 20;
        if (cairo_surface_t* pic = wpPicture(app, path, budget)) wpCover(X.cr, pic, r.x, r.y, r.w, r.h, radius);
        else { X.card(r.x, r.y, r.w, r.h, "surface_container_high", radius); drawIcon(X.cr, "gallery", r.x + r.w / 2 - 12, r.y + r.h / 2 - 12, 24, app.color("on_surface_variant"), true); }
        if (isVideoPath(path)) {
            roundedRect(X.cr, r.x + 8, r.y + 8, 26, 26, 13);
            cairo_set_source_rgba(X.cr, 0, 0, 0, 0.55);
            cairo_fill(X.cr);
            drawIcon(X.cr, "play", r.x + 14, r.y + 14, 14, Color{1, 1, 1}, true);
        }
        if (X.hot(id)) {
            const std::string name = baseName(path, true);
            const double nw = std::min<double>(r.w - 16, clkTextWidth(X.L, name, 11, true) + 18);
            roundedRect(X.cr, r.x + 8, r.y + r.h - 30, nw, 22, 11);
            setSource(X.cr, app.color("inverse_surface"), 0.92);
            cairo_fill(X.cr);
            X.textIn(name, 11, true, r.x + 17, r.y + r.h - 19, "inverse_on_surface", nw - 16);
        }
        if (!chosen) continue;
        wpRing(X.cr, r, radius, app.color("primary"), 4);
        shapePath(X.cr, "Cookie9Sided", r.x + r.w - 36, r.y + 8, 28);
        setSource(X.cr, app.color("primary"));
        cairo_fill(X.cr);
        drawIcon(X.cr, "check", r.x + r.w - 30, r.y + 14, 16, app.color("on_primary"), true);
    }
    cairo_restore(X.cr);
}

// The screen as it is now; with several wallpapers at once each tile can be chosen.
void wpScreen(DashCtx& X, int& budget) {
    App& app = X.app;
    constexpr int W = 1920, H = 1080;
    const double w = kWpRw, h = 134, k = w / W;
    selectorTileSync(app);
    const std::string output = app.sel.wallpaperTarget;
    const std::string wall = output.empty() ? app.wallpaper : wallpaperForOutput(app, output);
    cairo_save(X.cr);
    roundedRect(X.cr, 0 + kWpRx, 0, w, h, 24);
    setSource(X.cr, app.color("surface_container_highest"));
    cairo_fill_preserve(X.cr);
    cairo_clip(X.cr);
    if (!app.sel.multi) { if (cairo_surface_t* pic = wpPicture(app, wall, budget)) wpCover(X.cr, pic, kWpRx, 0, w, h, 24); }
    else {
        CollageSpec set = collageForOutput(app, output);
        set.margin = std::max(set.margin, 36);
        const auto tiles = collageTiles(set, W, static_cast<int>(h / k));
        for (const CollageTile& t : tiles) {
            const Rect r{kWpRx + t.rect.x * k, t.rect.y * k, t.rect.w * k, t.rect.h * k};
            const int id = kWpScreen + (&t - tiles.data());
            X.hit(id, r.x, r.y, r.w, r.h);
            const std::string path = t.img.empty() && !t.random ? wall : t.img;
            if (cairo_surface_t* pic = wpPicture(app, path, budget)) wpCover(X.cr, pic, r.x, r.y, r.w, r.h, 10);
            else { roundedRect(X.cr, r.x, r.y, r.w, r.h, 10); setSource(X.cr, app.color("secondary_container")); cairo_fill(X.cr); }
            if (X.hot(id)) { roundedRect(X.cr, r.x, r.y, r.w, r.h, 10); cairo_set_source_rgba(X.cr, 1, 1, 1, 0.12); cairo_fill(X.cr); }
            if (t.random && std::min(r.w, r.h) > 34) {
                roundedRect(X.cr, r.x + r.w - 26, r.y + 6, 20, 20, 10);
                cairo_set_source_rgba(X.cr, 0, 0, 0, 0.55);
                cairo_fill(X.cr);
                drawIcon(X.cr, "shuffle", r.x + r.w - 22, r.y + 10, 12, Color{1, 1, 1});
            }
            if (t.id == app.sel.tile) wpRing(X.cr, {r.x - 3, r.y - 3, r.w + 6, r.h + 6}, 12, app.color("primary"), 4);
        }
    }
    cairo_restore(X.cr);
}

void wpLooks(DashCtx& X) {
    App& app = X.app;
    DashWp& S = g_dashWp;
    cairo_t* cr = X.cr;
    const bool dark = app.cfg.colorMode == "dark";
    const double half = (kWpRw - 4) / 2;
    for (int i = 0; i < 2; i++) {
        const int id = kWpDark + i;
        const bool on = dark == (i == 0);
        const double x = kWpRx + i * (half + 4), y = 142, r = X.down(id) ? 8 : on ? 18 : 12;
        const char* ink = on ? "on_primary" : "on_secondary_container";
        X.hit(id, x, y, half, 36);
        roundedRect(cr, x, y, half, 36, r);
        setSource(cr, app.color(on ? "primary" : "secondary_container"));
        cairo_fill_preserve(cr);
        setSource(cr, app.color(ink), X.hot(id) && !on ? 0.08 : 0);
        cairo_fill(cr);
        const std::string name = i18n::tr(i ? "Light" : "Dark");
        const double tw = clkTextWidth(X.L, name, 13, true), tx = x + (half - tw - 26) / 2;
        drawIcon(cr, i ? "sun" : "moon", tx, y + 9, 18, app.color(ink), on);
        X.text(name, 13, true, tx + 26, y + 18, ink);
    }
    int named = -1;
    constexpr double d = 40;
    const int per = 5;
    const double step = (kWpRw - d) / (per - 1);
    for (size_t i = 0; i < kSchemes.size(); i++) {
        const int id = kWpScheme + static_cast<int>(i);
        const bool on = app.cfg.theme.empty() && app.cfg.colorScheme == kSchemes[i];
        const double x = kWpRx + (i % per) * step, y = 206 + (i / per) * (d + 6);
        X.hit(id, x, y, d, d);
        if (X.hot(id)) named = static_cast<int>(i);
        const auto it = S.schemes.find(kSchemes[i]);
        shapePath(cr, on ? "Cookie9Sided" : "Circle", x, y, d);
        if (it == S.schemes.end()) { setSource(cr, app.color("surface_container_highest")); cairo_fill(cr); }
        else {
            cairo_save(cr);
            cairo_clip(cr);
            cairo_rectangle(cr, x, y, d, d / 2);
            setSource(cr, it->second[0]);
            cairo_fill(cr);
            cairo_rectangle(cr, x, y + d / 2, d / 2, d / 2);
            setSource(cr, it->second[1]);
            cairo_fill(cr);
            cairo_rectangle(cr, x + d / 2, y + d / 2, d / 2, d / 2);
            setSource(cr, it->second[2]);
            cairo_fill(cr);
            cairo_restore(cr);
        }
        if (on || X.hot(id)) {
            cairo_new_path(cr);
            cairo_arc(cr, x + d / 2, y + d / 2, on ? 11 : 6, 0, 2 * M_PI);
            setSource(cr, app.color("surface"));
            cairo_fill(cr);
            if (on) drawIcon(cr, "check", x + d / 2 - 7, y + d / 2 - 7, 14, app.color("primary"), true);
        }
    }
    const std::string scheme = named >= 0 ? kSchemes[static_cast<size_t>(named)] : app.cfg.theme.empty() ? app.cfg.colorScheme : "";
    X.text(i18n::tr("Colours"), 12, true, kWpRx + 2, 193, "on_surface");
    X.textIn(scheme.empty() ? i18n::tr("From the theme") : i18n::tr(schemeLabel(scheme).c_str()), 12, false, kWpRx + 70, 193, "on_surface_variant", kWpRw - 72, 1, 2);

    X.text(i18n::tr("Theme"), 12, true, kWpRx + 2, 309, "on_surface");
    constexpr double tw = 96, th = 66, ty = kWpH - th;
    const size_t n = S.themes.size() + 1;
    S.themeMax = std::max(0.0, n * (tw + 6) - 6 - kWpRw);
    S.themeX = std::clamp(S.themeX, 0.0, S.themeMax);
    cairo_save(cr);
    roundedRect(cr, kWpRx, ty, kWpRw, th, 18);
    cairo_clip(cr);
    std::string current = i18n::tr("From the wallpaper");
    for (size_t i = 0; i < n && i < 290; i++) {
        const DashWp::Theme* T = i ? &S.themes[i - 1] : nullptr;
        const double x = kWpRx + i * (tw + 6) - S.themeX;
        const bool on = app.cfg.theme == (T ? T->id : "");
        const int id = kWpTheme + static_cast<int>(i);
        if (on && T) current = T->name;
        const double a = std::max(x, kWpRx), b = std::min(x + tw, kWpW);
        if (b <= a) continue;
        X.hit(id, a, ty, b - a, th);
        roundedRect(cr, x, ty, tw, th, X.down(id) ? 10 : 18);
        setSource(cr, T ? T->c[0] : app.color("secondary_container"));
        cairo_fill(cr);
        if (T) for (int k = 0; k < 3; k++) {
            cairo_new_path(cr);
            cairo_arc(cr, x + tw / 2 + (k - 1) * 20, ty + 22, 7, 0, 2 * M_PI);
            setSource(cr, T->c[static_cast<size_t>(k) + 1]);
            cairo_fill(cr);
        }
        else drawIcon(cr, "gallery-wide", x + tw / 2 - 11, ty + 11, 22, app.color("on_secondary_container"), true);
        const Color ink = T ? T->c[1] : app.color("on_secondary_container");
        pango_layout_set_width(X.L, static_cast<int>((tw - 12) * PANGO_SCALE));
        pango_layout_set_ellipsize(X.L, PANGO_ELLIPSIZE_END);
        clkText(cr, X.L, T ? T->name : i18n::tr("Wallpaper"), 11, true, x + 6, ty + 48, ink, 1, tw - 12, 1);
        pango_layout_set_width(X.L, -1);
        pango_layout_set_ellipsize(X.L, PANGO_ELLIPSIZE_NONE);
        if (on || X.hot(id)) wpRing(cr, {x, ty, tw, th}, 18, on ? app.color("primary") : app.color("outline_variant"), on ? 3 : 2);
    }
    cairo_restore(cr);
    X.textIn(current, 12, false, kWpRx + 70, 309, "on_surface_variant", kWpRw - 72, 1, 2);
}

void dashWallpapersPaint(DashCtx& X) {
    DashWp& S = g_dashWp;
    S.waiting = false;
    if (X.app.sel.thumbs.size() > 160) wpFree(X.app);  // (they come back from the cache on the disk)
    const auto pill = [&](int id, double x, double y, double h, const char* icon, const std::string& name, bool on, const char* role, const char* ink, bool right) {
        const double w = clkTextWidth(X.L, name, 13, true) + (icon ? 56 : 30);
        if (right) x -= w;
        X.hit(id, x, y, w, h);
        roundedRect(X.cr, x, y, w, h, X.down(id) ? 8 : on ? h / 2 : 12);
        setSource(X.cr, X.app.color(role));
        cairo_fill_preserve(X.cr);
        setSource(X.cr, X.app.color(ink), X.hot(id) ? 0.1 : 0);
        cairo_fill(X.cr);
        if (icon) drawIcon(X.cr, icon, x + 15, y + h / 2 - 9, 18, X.app.color(ink), true);
        X.text(name, 13, true, x + (icon ? 40 : 15), y + h / 2, ink);
        return right ? x - 8 : x + w + 6;
    };
    double x = pill(kWpSurprise, kWpLeft, 0, 40, "magic-stick-3", i18n::tr("Surprise me"), true, "primary", "on_primary", true);
    dashFieldPaint(X, S.query, kWpSearch, "magnifer", i18n::tr("Search wallpapers"), 0, 0, x);
    const char* names[] = {"Recent", "New", "Random", "Favourites"};
    x = 0;
    for (int i = 0; i < 4; i++) {
        const bool on = S.filter == i && trimmed(S.query.text).empty();
        x = pill(kWpFilter + i, x, 50, 32, nullptr, i18n::tr(names[i]), on, on ? "primary" : "secondary_container", on ? "on_primary" : "on_secondary_container", false);
    }
    pill(kWpPicker, kWpLeft, 50, 32, "gallery-wide", i18n::tr("Open picker"), true, "tertiary_container", "on_tertiary_container", true);
    int budget = 3;
    wpScreen(X, budget);
    wpGrid(X, budget);
    wpLooks(X);
}

void wpSet(App& app, const std::string& key, const std::string& value) {  // as `end4pC set` does it
    if (setConfig(app, key, value).empty()) applyConfig(app);
}
void dashWallpapersClick(App& app, int id, double, double, uint32_t button) {
    DashWp& S = g_dashWp;
    if (button != 0x110) return;
    S.query.focus = id == kWpSearch;
    if (id == kWpSurprise) selectorShuffle(app);
    else if (id == kWpPicker) { const std::string output = app.ic.bar ? app.ic.bar->connector : ""; closeIslandCard(app); toggleSelector(app, output); }
    else if (id == kWpDark || id == kWpLight) {
        const std::string mode = id == kWpDark ? "dark" : "light";
        if (mode == app.cfg.colorMode) return;
        wpSet(app, "colorMode", mode);
        runPalette(app, app.wallpaper);
    }
    else if (id >= kWpFilter && id < kWpFilter + 4) {
        S.filter = id - kWpFilter;
        S.query.text.clear();
        if (S.filter == 2) wpShuffle();
        wpFill();
    }
    else if (id >= kWpScheme && id < kWpScheme + static_cast<int>(kSchemes.size())) {
        if (!app.cfg.theme.empty()) wpSet(app, "theme", "-");  // (a theme has colours of its own)
        wpSet(app, "colorScheme", kSchemes[static_cast<size_t>(id - kWpScheme)]);
        runPalette(app, app.wallpaper);
    }
    else if (id >= kWpTheme && id <= kWpTheme + static_cast<int>(S.themes.size())) {
        wpSet(app, "theme", id == kWpTheme ? "-" : S.themes[static_cast<size_t>(id - kWpTheme) - 1].id);
        runPalette(app, app.wallpaper);
    }
    else if (id >= kWpScreen && id < kWpPic) {
        const auto tiles = collageTiles(collageForOutput(app, app.sel.wallpaperTarget), 1920, 1080);
        if (static_cast<size_t>(id - kWpScreen) < tiles.size()) app.sel.tile = tiles[static_cast<size_t>(id - kWpScreen)].id;
    }
    else if (id >= kWpPic && static_cast<size_t>(id - kWpPic) < S.shown.size()) chooseSelectorWallpaper(app, S.shown[static_cast<size_t>(id - kWpPic)]);
}
bool dashWallpapersScroll(App&, int id, int dir) {
    DashWp& S = g_dashWp;
    if (id >= kWpTheme && id < kWpScreen) S.themeX = std::clamp(S.themeX + dir * 102.0, 0.0, S.themeMax);
    else if (id >= kWpPic || id < 0) { if (S.max <= 0) return false; S.scroll = std::clamp(S.scroll + dir * 57.0, 0.0, S.max); }
    else return false;
    return true;
}
bool dashWallpapersKey(App& app, uint32_t key) {
    DashWp& S = g_dashWp;
    if (!S.query.focus) return false;
    const std::string before = S.query.text;
    const bool taken = dashFieldKey(app, S.query, key);
    if (S.query.entered) S.query.focus = S.query.entered = false;
    if (S.query.text != before) wpFill();
    return taken;
}
bool dashWallpapersTick(App& app) {
    DashWp& S = g_dashWp;
    bool redraw = S.waiting && (app.sel.inflight > 0 || !app.sel.jobs.empty());
    if (S.waiting && !redraw) redraw = std::any_of(S.shown.begin(), S.shown.end(), [&](const std::string& p) { return !app.sel.requested.count(p) && !app.sel.thumbs.count(p); });
    if (dashReady(S.job)) {
        S.lists = S.job.get();
        S.loaded = true;
        wpShuffle();
        if (S.filter == 0 && S.lists.recent.size() < 3) S.filter = 1;
        wpFill();
        redraw = true;
    }
    if (const std::string want = app.cfg.colorMode; S.themesFor != want && !S.themeJob.valid()) {
        S.themesFor = want;
        S.themeJob = dashJob([args = std::vector<std::string>{"python3", "-I", assetsDir() + "/../matugen/named_scheme.py", "--list", want}] { return captureArgv(args); });
    }
    if (dashReady(S.themeJob)) {
        S.themes.clear();
        std::istringstream in(S.themeJob.get());
        for (std::string line; std::getline(in, line);) {
            const auto f = splitTabs(line);
            if (f.size() < 10) continue;
            DashWp::Theme t{f[0], f[1], {}};
            const int from[] = {3, 7, 8, 9};
            for (size_t k = 0; k < 4; k++) {
                unsigned v = 0;
                std::sscanf(f[static_cast<size_t>(from[k])].c_str(), "#%x", &v);
                t.c[k] = {((v >> 16) & 255) / 255.0, ((v >> 8) & 255) / 255.0, (v & 255) / 255.0};
            }
            S.themes.push_back(std::move(t));
        }
        redraw = true;
    }
    if (const std::string want = app.wallpaper + "|" + app.cfg.colorMode + "|" + app.cfg.accent; S.schemesFor != want && !S.schemeJob.valid() && !app.wallpaper.empty()) {
        S.schemesFor = want;
        S.schemeJob = dashJob([args = std::vector<std::string>{"python3", "-I", assetsDir() + "/../matugen/schemes.py", app.cfg.colorMode, app.cfg.accent}] { return captureArgv(args); });
        redraw = true;
    }
    if (dashReady(S.schemeJob)) { S.schemeJob.get(); S.schemes = dmSchemeColors(); redraw = true; }
    return redraw;
}
void dashWallpapersShow(App& app, bool on) {
    DashWp& S = g_dashWp;
    if (!on) {
        wpFree(app);
        S = DashWp{};
        return;
    }
    if (!app.sel.open()) {
        const std::string output = app.ic.bar ? app.ic.bar->connector : "";
        app.sel.wallpaperTarget = app.cfg.perMonitorWallpapers && wallpaperTargetAvailable(app, output) ? output : "";
    }
    S.job = dashJob([dir = expandHome(app.cfg.wallpaperDir)] {
        DashWp::Lists L;
        L.all = collectWallpapersDeep(dir);
        sortNewestFirst(L.all);
        for (auto [to, file] : {std::pair{&L.recent, "wallpaper-recent.txt"}, std::pair{&L.favourite, "wallpaper-favorites.txt"}})
            for (std::string& p : readPathList(wpListFile(file))) if (p[0] == '/' && access(p.c_str(), R_OK) == 0) to->push_back(std::move(p));
        return L;
    });
    S.schemes = dmSchemeColors();  // (those of the last time, until the new ones are worked out)
    dashWallpapersTick(app);
}
const DashTab kDashWallpapers{"wallpapers", "gallery", "Wallpapers", kWpW, kWpH, dashWallpapersPaint, dashWallpapersClick, nullptr, dashWallpapersScroll, dashWallpapersKey, dashWallpapersTick, dashWallpapersShow};
