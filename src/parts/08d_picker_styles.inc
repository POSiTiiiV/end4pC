// The other styles of the wallpaper selector (`pickerStyle`): slices, hexagons, a wall and the sand one, over the whole screen. They are looks of
// skwd-wall (see picker_layout.h), drawn over the list, thumbnails, search and keys of the selector itself: what is not here is in the grid.

struct PickPicture {
    cairo_surface_t* image = nullptr;
    int w = 0, h = 0;     // the size asked for
    bool big = false;     // made from the 1280x720 picture, not from the thumbnail
    bool loading = false;
    unsigned used = 0;
};
struct PickHit { int file; long slot; std::vector<std::pair<double, double>> shape; };
struct PickStage {
    int w = 0, h = 0;
    bool fresh = true;    // another list: start at its focused file
    long goal = 0;        // the slot that is chosen; the slices go round, so it can be outside the list
    picker::Spring cam;
    double lean = 0;
    std::chrono::steady_clock::time_point last{};
    bool moving = false;
    int first = 0, end = 0;  // the files on the screen
    std::map<std::string, PickPicture> pictures;
    unsigned frame = 0;
    std::vector<PickHit> hits;
    std::vector<std::pair<Rect, int>> chips;  // (>= 0: a category, or one of the buttons below)
    Rect bar;
    std::string sandFrom, sandTo;
    std::chrono::steady_clock::time_point sandAt{};
    std::vector<uint32_t> canvas;
};
PickStage g_pick;
enum { kPickGrid = 900, kPickShuffle, kPickFavourite };

struct PickLoaded { std::string key; cairo_surface_t* image; int w, h; bool big; int gen; };
std::mutex g_pickMx;
std::vector<PickLoaded> g_pickLoaded;
std::atomic<int> g_pickLoading{0};
int g_pickGen = 0;

bool pickSand(const App& app) { return app.cfg.pickerStyle == "sandy"; }
bool pickLooping(const App& app) { return (app.cfg.pickerStyle == "slices" || pickSand(app)) && app.sel.files.size() > 30; }

// Called when wp-wake is written: the pictures the threads made.
void pickerCollect(App& app) {
    std::vector<PickLoaded> got;
    {
        std::lock_guard<std::mutex> lock(g_pickMx);
        got.swap(g_pickLoaded);
    }
    if (got.empty()) return;
    for (PickLoaded& l : got) {
        PickPicture* p = nullptr;
        if (l.gen == g_pickGen) if (const auto it = g_pick.pictures.find(l.key); it != g_pick.pictures.end()) p = &it->second;
        if (p) p->loading = false;
        if (!p || !l.image) { if (l.image) cairo_surface_destroy(l.image); continue; }
        if (p->image) cairo_surface_destroy(p->image);
        p->image = l.image;
        p->w = l.w;
        p->h = l.h;
        p->big = l.big;
    }
    if (app.sel.full) drawSelector(app);
}

void pickerClear() {
    ++g_pickGen;
    for (auto& [key, p] : g_pick.pictures) if (p.image) cairo_surface_destroy(p.image);
    g_pick = PickStage{};
}
void pickerFresh() { g_pick.fresh = true; }
std::pair<int, int> pickerSeen() { return {g_pick.first, g_pick.end}; }

// The picture of a file cut to w x h (null: not there yet). Threads read and scale it; `sharp` asks for the larger one.
cairo_surface_t* pickPicture(App& app, const std::string& path, int w, int h, double scale, double round, bool sharp) {
    Selector& sel = app.sel;
    if (isSetTile(path) || isLayoutTile(path)) return setCard(app, path);
    PickPicture& p = g_pick.pictures[path + "|" + (round > 0 ? "r" : "") + std::to_string(w > h * 3 / 4 ? 1 : 0)];
    p.used = g_pick.frame;
    if (p.loading || (p.image && p.w == w && p.h == h && (p.big || !sharp)) || g_pickLoading >= 4) return p.image;
    std::string file;
    bool big = false;
    if (sharp || p.big) {
        file = heroCachePath(path);
        big = access(file.c_str(), R_OK) == 0;
        if (!big && sharp && sel.requested.insert(file).second) {
            sel.jobs.insert(sel.jobs.begin(), {path, file});
            startThumbJobs(app);
        }
        if (!big && p.image && p.w == w && p.h == h) return p.image;
    }
    if (!big) {
        file = thumbCachePath(path);
        if (access(file.c_str(), R_OK) != 0) {
            if (sel.requested.insert(path).second) { sel.jobs.emplace_back(path, file); startThumbJobs(app); }
            return p.image;
        }
    }
    p.loading = true;
    ++g_pickLoading;
    std::thread([key = path + "|" + (round > 0 ? "r" : "") + std::to_string(w > h * 3 / 4 ? 1 : 0), file, w, h, scale, round, big, gen = g_pickGen] {
        cairo_surface_t* out = nullptr;
        if (cairo_surface_t* in = loadPicture(file)) {
            const double iw = cairo_image_surface_get_width(in), ih = cairo_image_surface_get_height(in);
            out = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, std::max(1, static_cast<int>(std::lround(w * scale))), std::max(1, static_cast<int>(std::lround(h * scale))));
            cairo_t* cr = mkcr(out);
            cairo_scale(cr, scale, scale);
            if (round > 0) { roundedRect(cr, 0, 0, w, h, round); cairo_clip(cr); }
            const double k = std::max(w / iw, h / ih);
            cairo_translate(cr, (w - iw * k) / 2, (h - ih * k) / 2);
            cairo_scale(cr, k, k);
            cairo_set_source_surface(cr, in, 0, 0);
            cairo_pattern_set_extend(cairo_get_source(cr), CAIRO_EXTEND_PAD);
            cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_GOOD);
            cairo_paint(cr);
            cairo_destroy(cr);
            cairo_surface_destroy(in);
            cairo_surface_set_device_scale(out, scale, scale);
        }
        {
            std::lock_guard<std::mutex> lock(g_pickMx);
            g_pickLoaded.push_back({key, out, w, h, big, gen});
        }
        --g_pickLoading;
        (void)!write(g_wpWakeWrite, "x", 1);
    }).detach();
    return p.image;
}

using PickShape = std::vector<std::pair<double, double>>;
void pickPath(cairo_t* cr, const PickShape& s, double dx, double dy, double r) {  // a polygon with rounded corners
    const size_t n = s.size();
    for (size_t i = 0; i < n; i++) {
        const auto [x, y] = s[i];
        const auto toward = [&](const std::pair<double, double>& o) {
            const double lx = o.first - x, ly = o.second - y, len = std::max(1e-6, std::hypot(lx, ly)), k = std::min(r, len / 2) / len;
            return std::pair{x + lx * k + dx, y + ly * k + dy};
        };
        const auto a = toward(s[(i + n - 1) % n]), b = toward(s[(i + 1) % n]);
        if (i == 0) cairo_move_to(cr, a.first, a.second);
        else cairo_line_to(cr, a.first, a.second);
        const double vx = x + dx, vy = y + dy;
        cairo_curve_to(cr, a.first + (vx - a.first) * 0.55, a.second + (vy - a.second) * 0.55, b.first + (vx - b.first) * 0.55, b.second + (vy - b.second) * 0.55, b.first, b.second);
    }
    cairo_close_path(cr);
}
bool pickInside(const PickShape& s, double x, double y) {
    bool in = false;
    for (size_t i = 0, j = s.size() - 1; i < s.size(); j = i++)
        if ((s[i].second > y) != (s[j].second > y) && x < (s[j].first - s[i].first) * (y - s[i].second) / (s[j].second - s[i].second) + s[i].first) in = !in;
    return in;
}
PickShape pickRect(double cx, double cy, double w, double h, double skew = 0) {  // w: along the edge
    return {{cx - w / 2 + skew / 2, cy - h / 2}, {cx + w / 2 + skew / 2, cy - h / 2}, {cx + w / 2 - skew / 2, cy + h / 2}, {cx - w / 2 - skew / 2, cy + h / 2}};
}

struct PickCard {
    long slot;
    double cx, cy, scale = 1, alpha = 1, dark = 0, shift = 0;  // shift: the picture inside the card
    PickShape shape = {};
    double chosen = 0;  // 0..1: how much this is the chosen one
    cairo_surface_t* image = nullptr;
    bool hot = false;
};
// Only reads its arguments: several threads draw at once.
void pickDrawCard(cairo_t* cr, const PickCard& c, int picW, int picH, double scale, double round, const Color& empty, const Color& accent) {
    const bool hot = c.hot;
    if (c.alpha < 0.02) return;
    if (c.chosen > 0.05) {
        for (const auto& [dy, a] : {std::pair{10.0, 0.22}, std::pair{4.0, 0.22}}) {
            pickPath(cr, c.shape, 0, dy, round);
            cairo_set_source_rgba(cr, 0, 0, 0, a * c.alpha * c.chosen);
            cairo_fill(cr);
        }
    }
    pickPath(cr, c.shape, 0, 0, round);
    if (!c.image) {
        setSource(cr, empty, 0.9 * c.alpha);
        cairo_fill_preserve(cr);
    } else {
        double sx = 1, sy = 1;
        cairo_surface_get_device_scale(c.image, &sx, &sy);
        const int pw = cairo_image_surface_get_width(c.image), ph = cairo_image_surface_get_height(c.image);
        const double iw = pw / sx, ih = ph / sy;
        // (a wrapper of its own: pixman counts the users of an image without a lock)
        cairo_surface_t* img = cairo_image_surface_create_for_data(cairo_image_surface_get_data(c.image), cairo_image_surface_get_format(c.image), pw, ph, cairo_image_surface_get_stride(c.image));
        cairo_surface_set_device_scale(img, sx, sy);
        const double k = std::max(picW / iw, picH / ih) * c.scale;
        cairo_set_source_surface(cr, img, 0, 0);
        cairo_matrix_t at;
        cairo_matrix_init_scale(&at, 1 / k, 1 / k);
        const auto whole = [&](double v) { return std::abs(k - 1) < 1e-3 ? std::round(v * scale) / scale : v; };  // (on whole pixels it is only copied)
        cairo_matrix_translate(&at, whole(iw * k / 2 - c.cx - c.shift), whole(ih * k / 2 - c.cy));
        cairo_pattern_set_matrix(cairo_get_source(cr), &at);
        cairo_pattern_set_extend(cairo_get_source(cr), CAIRO_EXTEND_PAD);
        cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_BILINEAR);
        if (c.alpha > 0.99) cairo_fill_preserve(cr);
        else {
            cairo_save(cr);
            cairo_clip_preserve(cr);
            cairo_paint_with_alpha(cr, c.alpha);
            cairo_restore(cr);
        }
        cairo_surface_destroy(img);
    }
    const double dark = c.dark * (hot ? 0.3 : 1);
    if (dark > 0.01) {
        cairo_set_source_rgba(cr, 0, 0, 0, dark * c.alpha);
        cairo_fill_preserve(cr);
    }
    if (c.chosen > 0.05 || hot) {
        setSource(cr, accent, c.alpha * (hot ? 0.7 : c.chosen));
        cairo_set_line_width(cr, hot ? 2 : 3.5);
        cairo_stroke(cr);
    } else cairo_new_path(cr);
}

// The categories, the search and three buttons, at the top.
void pickDrawBar(App& app, cairo_t* cr, double show) {
    Selector& sel = app.sel;
    PickStage& S = g_pick;
    S.chips.clear();
    PangoLayout* layout = pango_cairo_create_layout(cr);
    PangoFontDescription* font = pango_font_description_from_string("Sans 10");
    pango_layout_set_font_description(layout, font);
    const auto measure = [&](const std::string& t) {
        int w = 0, h = 0;
        pango_layout_set_text(layout, t.c_str(), -1);
        pango_layout_get_pixel_size(layout, &w, &h);
        return std::pair{w, h};
    };
    const auto text = [&](const std::string& t, double x, double cy) {
        const int h = measure(t).second;
        cairo_move_to(cr, x, cy - h / 2.0);
        pango_cairo_show_layout(cr, layout);
    };
    std::vector<std::tuple<int, std::string, double>> items;
    double all = 0;
    for (size_t i = 0; i < sel.cats.size(); i++) {
        const std::string& key = sel.cats[i].second;
        if (key == "sets" || key == "layouts" || key.rfind("online:", 0) == 0 || (isDirCat(key) && dirDepth(sel, key) > 0)) continue;
        const double w = measure(sel.cats[i].first).first + 32;
        items.emplace_back(static_cast<int>(i), sel.cats[i].first, w);
        all += w + 4;
    }
    constexpr double kH = 56, kSearch = 230, kButtons = 3 * 44;
    const double room = std::min(all, S.w * 0.92 - kSearch - kButtons - 32), w = kSearch + room + kButtons + 32;
    S.bar = {(S.w - w) / 2, std::max(18.0, S.h * 0.04) - 30 * (1 - show), w, kH};
    const Rect& b = S.bar;
    const double cy = b.y + kH / 2;
    const bool fading = show < 1;
    if (fading) cairo_push_group(cr);
    roundedRect(cr, b.x, b.y, b.w, b.h, kH / 2);
    setSource(cr, app.color("surface_container"));
    cairo_fill(cr);
    roundedRect(cr, b.x + 8, b.y + 8, kSearch - 12, kH - 16, (kH - 16) / 2);
    setSource(cr, app.color("surface_container_highest"));
    cairo_fill(cr);
    drawIcon(cr, "search", b.x + 20, cy - 9, 18, app.color("on_surface_variant"));
    cairo_save(cr);
    cairo_rectangle(cr, b.x + 46, b.y, kSearch - 64, kH);
    cairo_clip(cr);
    setSource(cr, app.color(sel.query.empty() ? "on_surface_variant" : "on_surface"));
    const double tw = measure(sel.query).first;
    text(sel.query.empty() ? "Type to search" : sel.query, b.x + 46 - std::max(0.0, tw - (kSearch - 70)), cy);
    cairo_restore(cr);

    double scroll = 0, at = 0;
    for (const auto& [id, name, cw] : items) { if (id == sel.cat) scroll = std::clamp(at + cw / 2 - room / 2, 0.0, std::max(0.0, all - room)); at += cw + 4; }
    double x = b.x + kSearch + 8 - scroll;
    cairo_save(cr);
    cairo_rectangle(cr, b.x + kSearch + 4, b.y, room + 4, kH);
    cairo_clip(cr);
    for (const auto& [id, name, cw] : items) {
        const Rect r = {x, b.y + 8, cw, kH - 16};
        const bool on = id == sel.cat;
        x += cw + 4;
        if (r.x + r.w < b.x + kSearch || r.x > b.x + kSearch + 8 + room) continue;
        if (on || sel.hoverChip == id) {
            roundedRect(cr, r.x, r.y, r.w, r.h, r.h / 2);
            setSource(cr, app.color(on ? "secondary_container" : "surface_container_highest"));
            cairo_fill(cr);
        }
        setSource(cr, app.color(on ? "on_secondary_container" : "on_surface_variant"));
        text(name, r.x + 16, cy);
        const double left = std::max(r.x, b.x + kSearch + 4), right = std::min(r.x + r.w, b.x + kSearch + 8 + room);
        S.chips.push_back({{left, r.y, right - left, r.h}, id});
    }
    cairo_restore(cr);
    const std::string now = sel.files.empty() ? "" : sel.files[std::clamp(sel.focusIdx, 0, static_cast<int>(sel.files.size()) - 1)];
    const bool fav = std::find(sel.favs.begin(), sel.favs.end(), now) != sel.favs.end();
    double bx = b.x + b.w - kButtons - 6;
    for (const auto& [id, name] : {std::pair{kPickFavourite, "heart"}, std::pair{kPickShuffle, "shuffle"}, std::pair{kPickGrid, "widget-4"}}) {
        const Rect r = {bx, b.y + 8, 40, 40};
        bx += 44;
        if (sel.hoverBtn == id) {
            roundedRect(cr, r.x, r.y, r.w, r.h, 20);
            setSource(cr, app.color("surface_container_highest"));
            cairo_fill(cr);
        }
        const bool lit = id == kPickFavourite && fav;
        drawIcon(cr, name, r.x + 10, r.y + 10, 20, app.color(lit ? "primary" : "on_surface_variant"), lit);
        S.chips.push_back({r, id});
    }
    // What is chosen, at the bottom.
    if (!now.empty()) {
        std::string line = isSetTile(now) ? "Saved set" : baseName(now, false);
        if (isVideoPath(now)) line += "  ·  video";
        if (now == sel.shownNow) line += "  ·  on the desktop";
        line += "  ·  " + std::to_string(sel.focusIdx + 1) + " of " + std::to_string(sel.files.size());
        const double lw = measure(line).first + 36, ly = S.h - 64 + 30 * (1 - show);
        roundedRect(cr, (S.w - lw) / 2, ly, lw, 36, 18);
        setSource(cr, app.color("surface_container"));
        cairo_fill(cr);
        setSource(cr, app.color("on_surface"));
        text(line, (S.w - lw) / 2 + 18, ly + 18);
    } else {
        const std::string none = sel.query.empty() ? "No wallpapers here" : "Nothing found";
        setSource(cr, Color{1, 1, 1});
        text(none, (S.w - measure(none).first) / 2.0, S.h / 2.0);
    }
    if (fading) {
        cairo_pop_group_to_source(cr);
        cairo_paint_with_alpha(cr, show);
    }
    pango_font_description_free(font);
    g_object_unref(layout);
}

void pickerDraw(App& app) {
    Selector& sel = app.sel;
    PickStage& S = g_pick;
    const Config& C = app.cfg;
    if (S.w <= 0 || S.h <= 0) return;
    const auto now = std::chrono::steady_clock::now();
    const double dt = S.last.time_since_epoch().count() ? std::chrono::duration<double>(now - S.last).count() : 0;
    S.last = now;
    S.frame++;
    sel.shownNow = selectorWallpaper(app);
    const int n = static_cast<int>(sel.files.size());
    const bool loop = pickLooping(app);
    const std::string& style = C.pickerStyle;
    const int rows = style == "hexagons" ? C.pickerHexRows : 1, columns = style == "wall" ? C.pickerWallColumns : 1;
    const auto line = [&](long slot) { return style == "hexagons" ? double(slot / rows) : style == "wall" ? double(slot / columns) : double(slot); };  // what the camera follows
    const double W = S.w, H = S.h, unit = std::min(H / 1080, W / 1920) * C.pickerSize / 100;
    const bool diamond = C.pickerHexShape == "diamond";
    const double hexR = 140 * unit * (rows < 3 ? 1.0 + 0.35 * (3 - rows) : 3.0 / rows), hexStep = (diamond ? hexR : 1.5 * hexR) + C.pickerGap * 0.87;
    const double wallGap = C.pickerGap + 4, wallW = (std::min(W * 0.94, W * 0.86 * C.pickerSize / 100) - (columns - 1) * wallGap) / columns, wallH = wallW * 9 / 16;
    const auto camera = [&](long slot) {  // at the ends of the wall and of the hexagons it stops before the screen gets empty
        const double last = line(std::max(0, n - 1)), half = style == "wall" ? H * 0.34 / (wallH + wallGap) : style == "hexagons" ? W * 0.36 / hexStep : 0;
        return half <= 0 ? line(slot) : last <= 2 * half ? last / 2 : std::clamp(line(slot), half, last - half);
    };
    if (S.fresh) {
        S.fresh = false;
        S.goal = std::clamp(sel.focusIdx, 0, std::max(0, n - 1));
        S.cam.snap(camera(S.goal));
        S.sandFrom = S.sandTo = "";
    }
    if (!loop) S.goal = std::clamp(S.goal, 0L, std::max(0L, long(n) - 1));
    if (n) sel.focusIdx = picker::wrap(S.goal, n);
    S.cam.to = camera(S.goal);
    const double speed = C.pickerSpeed / 100.0;
    if (std::abs(S.cam.to - S.cam.x) > 14) S.cam.x = S.cam.to - std::copysign(14, S.cam.to - S.cam.x);  // (a long way: only its end)
    S.cam.step(dt, speed, C.pickerWobble && (style == "slices"));
    S.lean += (std::clamp(S.cam.v * 7, -70.0, 70.0) - S.lean) * std::min(1.0, dt * 14);
    const bool still = !S.cam.moving();
    if (still && std::abs(S.lean) < 0.3) S.lean = 0;

    hidpi::PopupBuffer frame;
    const double scale = sel.scale.factor();
    if (!frame.begin(&sel.rendering, true, app.shm, S.w, S.h, scale, "end4pC-picker")) return;
    cairo_t* cr = mkcr(frame.pixels().surface);
    const double show = std::clamp(sel.anim.reveal, 0.0, 1.0), cx = W / 2, cy = H * 0.52, spread = 0.6 + 0.4 * show;
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    cairo_set_source_rgba(cr, 0, 0, 0, C.pickerDim / 100.0 * show);
    cairo_paint(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
    std::vector<PickCard> cards;
    int picW = 1, picH = 1;
    double round = 14;
    bool sandMoving = false;
    const double cam = S.cam.x;
    const auto slices = [&](double open, double narrow, double high, double skew, double atY, double gap, bool dark) {
        const picker::SliceRow row{cam, open, narrow, gap};
        const double tilt = skew + (C.pickerWobble ? S.lean : 0);
        const long mid = std::lround(cam), side = static_cast<long>(W / 2 / (narrow + gap)) + 2;
        for (long i = mid - side; i <= mid + side; i++) {
            if (!loop && (i < 0 || i >= n)) continue;
            PickCard c{.slot = i, .cx = cx + row.centre(i) * spread, .cy = atY};
            const double near = std::max(0.0, 1 - std::abs(i - cam)), edge = std::abs(c.cx - cx) / (W / 2);
            c.chosen = near;
            c.alpha = show * (1 - picker::smooth((edge - 0.72) / 0.34));
            c.dark = dark ? 0.42 * (1 - near) : 0.25 * (1 - near);
            if (C.pickerParallax && dark) c.shift = std::clamp((cx - c.cx) / W, -0.5, 0.5) * (open - narrow) * 0.35 * (1 - near);
            c.shape = pickRect(c.cx, c.cy, row.width(i), high, tilt);
            cards.push_back(std::move(c));
        }
    };
    if (style == "slices") {
        const double skew = C.pickerTilt * unit, open = 924 * unit - std::abs(skew), narrow = std::max(24.0, C.pickerSliceWidth * unit - std::abs(skew) * 0.5);
        picW = static_cast<int>(open + std::abs(skew) + (C.pickerWobble ? 70 : 0)) + 2;
        picH = static_cast<int>(520 * unit) + 2;
        slices(open, narrow, 520 * unit, skew, cy, C.pickerGap, true);
    } else if (style == "hexagons") {
        const double r = hexR, high = diamond ? 2 * r : r * 1.73205, stepX = hexStep, stepY = high + C.pickerGap;
        picW = static_cast<int>(2 * r) + 2;
        picH = static_cast<int>(high) + 2;
        round = 10;
        const long mid = std::lround(cam), side = static_cast<long>(W / 2 / stepX) + 2;
        for (long col = std::max(0L, mid - side); col <= mid + side; col++) for (int row = 0; row < rows; row++) {
            const long slot = col * rows + row;
            if (slot >= n) break;
            const double x = (col - cam) * stepX * spread, far = x / (W / 2);
            const double bend = C.pickerHexCurve == "arc" ? far * far * r * 1.2 : C.pickerHexCurve == "wave" ? std::sin(far * M_PI * 1.4) * r * 0.7 : 0;
            PickCard c{.slot = slot, .cx = cx + x, .cy = cy + ((row - (rows - 1) / 2.0) * stepY + (col % 2 ? 0.25 : -0.25) * stepY) * spread + bend * C.pickerHexBend / 100.0};
            c.scale = (1 - 0.35 * picker::smooth((std::abs(far) - 0.62) / 0.4)) * (slot == S.goal && still ? 1.06 : 1);
            c.alpha = show * (1 - picker::smooth((std::abs(far) - 0.8) / 0.25));
            c.chosen = slot == S.goal ? 1 : 0;
            c.dark = slot == S.goal ? 0 : 0.28;
            const double hr = r * c.scale, hh = high / 2 * c.scale;
            if (diamond) c.shape = {{c.cx, c.cy - hh}, {c.cx + hr, c.cy}, {c.cx, c.cy + hh}, {c.cx - hr, c.cy}};
            else c.shape = {{c.cx - hr / 2, c.cy - hh}, {c.cx + hr / 2, c.cy - hh}, {c.cx + hr, c.cy}, {c.cx + hr / 2, c.cy + hh}, {c.cx - hr / 2, c.cy + hh}, {c.cx - hr, c.cy}};
            cards.push_back(std::move(c));
        }
    } else if (style == "wall") {
        const double gap = wallGap, cw = wallW, ch = wallH;
        picW = static_cast<int>(cw * 1.08) + 2;
        picH = static_cast<int>(ch * 1.08) + 2;
        round = 18;
        const long mid = std::lround(cam), side = static_cast<long>(H / 2 / (ch + gap)) + 2;
        for (long row = std::max(0L, mid - side); row <= mid + side; row++) for (int col = 0; col < columns; col++) {
            const long slot = row * columns + col;
            if (slot >= n) break;
            const double shift = C.pickerWallLayout == "bricks" ? (row % 2 ? 0.25 : -0.25) * (cw + gap) : 0;
            PickCard c{.slot = slot, .cx = cx + ((col - (columns - 1) / 2.0) * (cw + gap) + shift) * spread, .cy = cy + (row - cam) * (ch + gap) * (2 - spread)};
            const double far = std::abs(c.cy - cy) / (H / 2);
            c.chosen = slot == S.goal ? 1 : 0;
            c.scale = slot == S.goal ? 1.08 : 1;
            c.alpha = show * (1 - picker::smooth((far - 0.72) / 0.3));
            c.dark = slot == S.goal ? 0 : 0.22;
            c.shape = pickRect(c.cx, c.cy, cw * c.scale, ch * c.scale);
            cards.push_back(std::move(c));
        }
    } else if (n) {  // sandy: a large picture over a strip
        const double bh = 500 * unit, bw = bh * 16 / 9, by = H * 0.43 - bh / 2, sh = 170 * unit;
        const int w = static_cast<int>(bw), h = static_cast<int>(bh);
        picW = static_cast<int>(sh * 1.2) + 2;
        picH = static_cast<int>(sh) + 2;
        slices(sh * 1.1, sh * 0.55, sh, 12 * unit, H - 64 - 34 - sh / 2, C.pickerGap + 6, false);
        const std::string& want = sel.files[sel.focusIdx];
        cairo_surface_t* next = pickPicture(app, want, w, h, scale, 24, still);
        const auto pixels = [](cairo_surface_t* s) {
            cairo_surface_flush(s);
            return picker::Pixels{reinterpret_cast<uint32_t*>(cairo_image_surface_get_data(s)), cairo_image_surface_get_width(s), cairo_image_surface_get_height(s), cairo_image_surface_get_stride(s) / 4};
        };
        double t = std::chrono::duration<double, std::milli>(now - S.sandAt).count() / (C.pickerSandMs / speed);
        const bool video = isSetTile(want) || isLayoutTile(want);
        if (next && want != S.sandTo) {
            if (S.sandFrom.empty() || t > 0.5) S.sandFrom = S.sandTo;  // (halfway already: go on from the one that was landing)
            if (S.sandFrom.empty()) S.sandFrom = want;
            S.sandTo = want;
            S.sandAt = now;
            t = S.sandFrom == want ? 1 : 0;
        }
        const double x0 = cx - bw / 2;
        cairo_surface_t* from = S.sandFrom.empty() ? nullptr : pickPicture(app, S.sandFrom, w, h, scale, 24, false);
        cairo_surface_t* to = S.sandTo.empty() ? nullptr : S.sandTo == want ? next : pickPicture(app, S.sandTo, w, h, scale, 24, false);
        const bool same = from && to && !video && cairo_image_surface_get_width(from) == cairo_image_surface_get_width(to) && cairo_image_surface_get_height(from) == cairo_image_surface_get_height(to);
        if (t < 1 && same) {
            sandMoving = true;
            const picker::Pixels a = pixels(from), b = pixels(to);
            const int mx = a.w * 3 / 10, my = static_cast<int>(std::min(a.h * 0.25, by * scale));
            const picker::Pixels out{nullptr, a.w + 2 * mx, a.h + 2 * my, a.w + 2 * mx};
            S.canvas.assign(static_cast<size_t>(out.w) * out.h, 0);
            const float p = static_cast<float>(std::max(0.0, t));
            picker::sand({S.canvas.data(), out.w, out.h, out.stride}, a, b, mx, my, p, C.pickerSand, std::max(1, static_cast<int>(std::lround(C.pickerGrain * scale))));
            cairo_surface_t* s = cairo_image_surface_create_for_data(reinterpret_cast<unsigned char*>(S.canvas.data()), CAIRO_FORMAT_ARGB32, out.w, out.h, out.stride * 4);
            cairo_surface_set_device_scale(s, scale, scale);
            cairo_set_source_surface(cr, s, std::round((x0 - mx / scale) * scale) / scale, std::round((by - my / scale) * scale) / scale);
            cairo_paint_with_alpha(cr, show);
            cairo_surface_destroy(s);
        } else if (cairo_surface_t* at = to ? to : next) {
            double sx = 1, sy = 1;
            cairo_surface_get_device_scale(at, &sx, &sy);
            const double k = bw / (cairo_image_surface_get_width(at) / sx);
            cairo_save(cr);
            cairo_translate(cr, std::round(x0 * scale) / scale, std::round(by * scale) / scale);
            if (std::abs(k - 1) > 0.01) cairo_scale(cr, k, k);
            cairo_set_source_surface(cr, at, 0, 0);
            cairo_paint_with_alpha(cr, show);
            cairo_restore(cr);
        }
        S.hits.clear();
    }

    // The chosen card is on top, the ones far from it below. Pictures are asked for in the other order: what is looked at first.
    std::sort(cards.begin(), cards.end(), [&](const PickCard& a, const PickCard& b) {
        return std::pair(a.chosen, -std::hypot(a.cx - cx, a.cy - cy)) < std::pair(b.chosen, -std::hypot(b.cx - cx, b.cy - cy));
    });
    S.hits.clear();
    int first = n, end = 0;
    for (const PickCard& c : cards) {
        first = std::min(first, picker::wrap(c.slot, n));
        end = std::max(end, picker::wrap(c.slot, n) + 1);
    }
    S.first = std::min(first, end);  // (the thumbnails of these are made first)
    S.end = end;
    if (!cards.empty() && still && (style == "slices")) pickPicture(app, sel.files[picker::wrap(cards.back().slot, n)], picW, picH, scale, 0, true);
    for (auto c = cards.rbegin(); c != cards.rend(); ++c) {
        const int file = picker::wrap(c->slot, n);
        if (c->alpha > 0.02) c->image = pickPicture(app, sel.files[file], picW, picH, scale, 0, false);
        if (c->image) cairo_surface_reference(c->image);  // (setCard frees an unfinished card when it draws the next one)
        if (c->image) cairo_surface_flush(c->image);
        c->hot = sel.hoverTile == file && c->chosen < 0.5;
    }
    for (const PickCard& c : cards) {
        const int file = picker::wrap(c.slot, n);
        if (c.alpha > 0.1) S.hits.push_back({file, c.slot, c.shape});
    }
    std::reverse(S.hits.begin(), S.hits.end());
    // The cards are the most work: each thread draws a strip of the screen.
    cairo_surface_t* whole = frame.pixels().surface;
    cairo_surface_flush(whole);
    const int stride = cairo_image_surface_get_stride(whole), fullW = cairo_image_surface_get_width(whole), fullH = cairo_image_surface_get_height(whole);
    unsigned char* data = cairo_image_surface_get_data(whole);
    double top = H, bottom = 0;
    for (const PickCard& c : cards) for (const auto& [x, y] : c.shape) { top = std::min(top, y - 6); bottom = std::max(bottom, y + 18); }
    const int y0 = std::clamp(static_cast<int>(top * scale), 0, fullH), y1 = std::clamp(static_cast<int>(bottom * scale) + 1, y0, fullH);
    const Color empty = app.color("surface_container_high"), accent = app.color("primary");
    const auto strip = [&](int from, int to) {
        if (to <= from) return;
        cairo_surface_t* part = cairo_image_surface_create_for_data(data + static_cast<ptrdiff_t>(from) * stride, CAIRO_FORMAT_ARGB32, fullW, to - from, stride);
        cairo_surface_set_device_scale(part, scale, scale);
        cairo_surface_set_device_offset(part, 0, -from);
        cairo_t* pcr = cairo_create(part);
        for (const PickCard& c : cards) {
            double low = H, high = 0;
            for (const auto& [x, y] : c.shape) { low = std::min(low, y); high = std::max(high, y); }
            if ((high + 18) * scale >= from && (low - 6) * scale <= to) pickDrawCard(pcr, c, picW, picH, scale, round, empty, accent);
        }
        cairo_destroy(pcr);
        cairo_surface_destroy(part);
    };
    {
        const int parts = std::clamp(static_cast<int>(std::thread::hardware_concurrency()) / 2, 1, 6);
        std::vector<std::jthread> threads;
        for (int i = 1; i < parts; i++) threads.emplace_back(strip, y0 + (y1 - y0) * i / parts, y0 + (y1 - y0) * (i + 1) / parts);
        strip(y0, y0 + (y1 - y0) / parts);
    }
    for (const PickCard& c : cards) if (c.image) cairo_surface_destroy(c.image);
    cairo_surface_mark_dirty(whole);
    pickDrawBar(app, cr, show);
    cairo_destroy(cr);
    // Pictures that are not on the screen any more make room.
    if (S.pictures.size() > 90)
        for (auto it = S.pictures.begin(); it != S.pictures.end();) {
            if (it->second.used + 40 < S.frame && !it->second.loading) { if (it->second.image) cairo_surface_destroy(it->second.image); it = S.pictures.erase(it); }
            else ++it;
        }
    S.moving = !still || S.lean != 0 || sandMoving;
    if (wl_buffer* buffer = frame.finish(app.shm, &kBufferListener)) frame.present(&sel.rendering, sel.surface, buffer, sel.scale);
}

void pickerConfigure(int w, int h) { g_pick.w = w; g_pick.h = h; }
bool pickerMoving(const App& app) { return app.sel.full && g_pick.moving; }

void pickerMove(App& app, long by) {
    const long n = static_cast<long>(app.sel.files.size());
    if (!n) return;
    if (!g_pick.moving) g_pick.last = std::chrono::steady_clock::now();
    if (pickLooping(app)) g_pick.goal += by;
    else g_pick.goal = std::clamp(g_pick.goal + by, 0L, n - 1);
    app.sel.focusIdx = picker::wrap(g_pick.goal, static_cast<int>(n));
    app.sel.hoverTile = -1;
    drawSelector(app);
}
void pickerCategory(App& app, int by) {
    std::vector<int> ids;
    for (size_t i = 0; i < app.sel.cats.size(); i++) {
        const std::string& key = app.sel.cats[i].second;
        if (key == "sets" || key == "layouts" || key.rfind("online:", 0) == 0 || (isDirCat(key) && dirDepth(app.sel, key) > 0)) continue;
        ids.push_back(static_cast<int>(i));
    }
    const auto at = std::find(ids.begin(), ids.end(), app.sel.cat);
    if (ids.empty()) return;
    selectCategory(app, ids[picker::wrap((at == ids.end() ? 0 : at - ids.begin()) + by, static_cast<int>(ids.size()))]);
    drawSelector(app);
}
void pickerChoose(App& app) {
    Selector& sel = app.sel;
    if (sel.files.empty()) return;
    chooseSelectorWallpaper(app, sel.files[std::clamp(sel.focusIdx, 0, static_cast<int>(sel.files.size()) - 1)]);
    if (app.cfg.pickerClose) retractSelector(app);
    else drawSelector(app);
}
void pickerToGrid(App& app) {
    const std::string target = app.sel.wallpaperTarget;
    closeSelector(app);
    g_pickerGrid = true;
    openSelector(app, target);
}

void pickerMotion(App& app) {
    Selector& sel = app.sel;
    int chip = -1, btn = -1, tile = -1;
    for (const auto& [r, id] : g_pick.chips)
        if (r.contains(app.pointerX, app.pointerY)) (id >= kPickGrid ? btn : chip) = id;
    if (chip < 0 && btn < 0 && !g_pick.bar.contains(app.pointerX, app.pointerY))
        for (const PickHit& h : g_pick.hits)
            if (pickInside(h.shape, app.pointerX, app.pointerY)) { tile = h.file; break; }
    if (chip == sel.hoverChip && btn == sel.hoverBtn && tile == sel.hoverTile) return;
    sel.hoverChip = chip;
    sel.hoverBtn = btn;
    sel.hoverTile = tile;
    drawSelector(app);
    updateCursor(app);
}
void pickerClick(App& app) {
    Selector& sel = app.sel;
    pickerMotion(app);  // (the cards may have moved under the pointer)
    if (sel.hoverChip >= 0) { selectCategory(app, sel.hoverChip); drawSelector(app); return; }
    if (sel.hoverBtn == kPickGrid) { pickerToGrid(app); return; }
    if (sel.hoverBtn == kPickShuffle) { pickerMove(app, sel.files.size() > 1 ? 1 + std::rand() % static_cast<long>(sel.files.size() - 1) : 0); return; }
    if (sel.hoverBtn == kPickFavourite) {
        if (!sel.files.empty()) toggleFavourite(app, sel.files[sel.focusIdx]);
        drawSelector(app);
        return;
    }
    if (g_pick.bar.contains(app.pointerX, app.pointerY)) return;
    for (const PickHit& h : g_pick.hits) {
        if (!pickInside(h.shape, app.pointerX, app.pointerY)) continue;
        g_pick.goal = h.slot;
        sel.focusIdx = h.file;
        pickerChoose(app);
        return;
    }
    if (pickSand(app) && !sel.files.empty()) {  // the large picture
        const double h = 500 * std::min(g_pick.h / 1080.0, g_pick.w / 1920.0) * app.cfg.pickerSize / 100, w = h * 16 / 9;
        if (Rect{g_pick.w / 2.0 - w / 2, g_pick.h * 0.43 - h / 2, w, h}.contains(app.pointerX, app.pointerY)) { pickerChoose(app); return; }
    }
    retractSelector(app);
}
void pickerRightClick(App& app) {
    if (app.sel.hoverTile >= 0 && app.sel.hoverTile < static_cast<int>(app.sel.files.size())) toggleFavourite(app, app.sel.files[app.sel.hoverTile]);
    drawSelector(app);
}
void pickerScroll(App& app, int by) {
    if (g_pick.bar.contains(app.pointerX, app.pointerY)) { pickerCategory(app, by); return; }
    pickerMove(app, by * (app.cfg.pickerStyle == "hexagons" ? app.cfg.pickerHexRows : app.cfg.pickerStyle == "wall" ? app.cfg.pickerWallColumns : 1));
}
