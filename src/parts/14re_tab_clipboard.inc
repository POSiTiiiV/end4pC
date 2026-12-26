// Dashboard > Clipboard: the history of cliphist (the one the launcher shows too), with filters, pictures and favourites. A favourite is kept in
// clipboard-pins.txt (state folder, 09_launcher.inc) and outlives the history. What is on the clipboard never goes to a log.
struct ClipEntry { std::string line, text, full; ClipKind kind = ClipKind::Text; bool pinned = false, gone = false; Color colour{}; };  // gone: a favourite that the history has lost
struct DashClips {
    std::vector<ClipEntry> all;
    std::vector<int> shown;
    std::map<std::string, cairo_surface_t*> pics;  // null: asked for
    int filter = 0, reading = 0, drawing = 0;
    bool loaded = false, missing = false;  // missing: cliphist is not installed
    DashField search;
    double scroll = 0;
    std::string copied;
    timespec dbAt{};
    Clock::time_point checkedAt{}, clearAt{}, copiedAt{};
};
DashClips g_cb;
enum { CbSearch = 1, CbClear, CbFilter = 10, CbItem = 1000 };
enum { CbBody = 0, CbPin, CbDelete };
constexpr double kCbW = 780, kCbH = 378, kCbTop = 94, kCbCw = 252, kCbCh = 88, kCbGap = 12;
constexpr size_t kCbMax = 850, kCbPics = 80;
constexpr const char* kCbFilters[] = {"All", "Text", "Links", "Colours", "Code", "Images"};
constexpr ClipKind kCbKinds[] = {ClipKind::Text, ClipKind::Text, ClipKind::Link, ClipKind::Colour, ClipKind::Code, ClipKind::Image};

double cbMaxScroll() { return std::max(0.0, std::ceil(g_cb.shown.size() / 3.0) * (kCbCh + kCbGap) - kCbGap - (kCbH - kCbTop)); }
void cbFilter() {
    DashClips& C = g_cb;
    const std::string q = lowerCopy(C.search.text);
    C.shown.clear();
    for (const bool pinned : {true, false})
        for (size_t i = 0; i < C.all.size(); i++) {
            const ClipEntry& e = C.all[i];
            if (e.pinned == pinned && (!C.filter || e.kind == kCbKinds[C.filter]) && (q.empty() || lowerCopy(e.text).find(q) != std::string::npos)) C.shown.push_back(static_cast<int>(i));
        }
    C.scroll = std::clamp(C.scroll, 0.0, cbMaxScroll());
}
void cbTake(const std::string& list) {
    DashClips& C = g_cb;
    auto pins = loadClipPins();
    std::vector<std::string> lines;
    std::istringstream in(list);
    for (std::string line; std::getline(in, line) && lines.size() < kCbMax;) if (line.find('\t') != std::string::npos) lines.push_back(line);
    C.all.clear();
    std::vector<bool> found(pins.size(), false);
    bool moved = false;
    for (size_t p = 0; p < pins.size(); p++) {  // a picture that was copied again has a new number
        const auto has = [&](auto test) { return std::find_if(lines.begin(), lines.end(), test); };
        if (pins[p].second.rfind("[[ binary data", 0) != 0 || has([&](const std::string& l) { return pinMatches(pins[p], l); }) != lines.end()) continue;
        const auto same = has([&](const std::string& l) { return clipText(l) == pins[p].second; });
        if (same != lines.end()) { pins[p].first = clipId(*same); moved = true; }
    }
    if (moved) saveClipPins(pins);
    const auto add = [&](ClipEntry e) {
        e.kind = clipIsImage(e.line) ? ClipKind::Image : clipKind(e.text);
        if (e.kind == ClipKind::Colour) clipColour(e.text, e.colour.r, e.colour.g, e.colour.b);
        C.all.push_back(std::move(e));
    };
    for (const std::string& l : lines) {
        ClipEntry e{l, notes_ui::validUtf8(clipText(l)), ""};
        for (size_t p = 0; p < pins.size(); p++) if (pinMatches(pins[p], l)) e.pinned = found[p] = true;
        add(std::move(e));
    }
    for (size_t p = 0; p < pins.size(); p++)
        if (!found[p] && !pins[p].full.empty()) { ClipEntry e{pins[p].first + "\t" + pins[p].second, pins[p].second, pins[p].full}; e.pinned = e.gone = true; add(std::move(e)); }
    C.loaded = true;
    cbFilter();
    g_dash.dirty = true;
}
timespec cbDbTime() {
    struct stat st{};
    const char* c = std::getenv("XDG_CACHE_HOME");
    return stat(((c && *c ? std::string(c) : homeDir() + "/.cache") + "/cliphist/db").c_str(), &st) == 0 ? st.st_mtim : timespec{};
}
// Reads the history in a thread, after taking out the entries of `remove` (lines of `cliphist list`).
void cbRead(const std::string& remove = "") {
    g_cb.dbAt = cbDbTime();
    g_cb.reading++;
    std::thread([remove] {
        static std::mutex one;
        std::lock_guard<std::mutex> lock(one);
        if (!remove.empty()) captureArgv({"cliphist", "delete"}, remove);
        dashPost([list = captureArgv({"cliphist", "list"})](App&) { if (--g_cb.reading == 0) cbTake(list); });
    }).detach();
}
void cbPicture(const std::string& id) {
    DashClips& C = g_cb;
    if (C.drawing >= 2 || C.pics.count(id)) return;
    if (C.pics.size() >= kCbPics) {
        for (auto& [k, s] : C.pics) if (s) cairo_surface_destroy(s);
        C.pics.clear();
    }
    C.pics[id] = nullptr;
    C.drawing++;
    std::thread([id] {
        const std::string data = captureArgv({"cliphist", "decode", id});
        cairo_surface_t* out = nullptr;
        GdkPixbufLoader* loader = gdk_pixbuf_loader_new();
        g_signal_connect(loader, "size-prepared", G_CALLBACK(+[](GdkPixbufLoader* l, int w, int h, gpointer) {  // (a huge picture is never held in full)
            const double k = std::min({1.0, std::max(2 * kCbCw / std::max(w, 1), 2 * kCbCh / std::max(h, 1)), 32767.0 / std::max({w, h, 1})});  // (cairo has no surface that is longer)
            gdk_pixbuf_loader_set_size(l, std::max(1, static_cast<int>(w * k + 0.5)), std::max(1, static_cast<int>(h * k + 0.5)));
        }), nullptr);
        const bool ok = gdk_pixbuf_loader_write(loader, reinterpret_cast<const guchar*>(data.data()), data.size(), nullptr);
        if (gdk_pixbuf_loader_close(loader, nullptr) && ok)
            if (GdkPixbuf* pb = gdk_pixbuf_loader_get_pixbuf(loader)) {
                cairo_surface_t* img = surfaceFromPixbuf(pb);
                const double iw = cairo_image_surface_get_width(img), ih = cairo_image_surface_get_height(img), k = std::max(2 * kCbCw / iw, 2 * kCbCh / ih);
                out = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, static_cast<int>(2 * kCbCw), static_cast<int>(2 * kCbCh));
                cairo_t* cr = cairo_create(out);
                cairo_translate(cr, kCbCw - iw * k / 2, kCbCh - ih * k / 2);
                cairo_scale(cr, k, k);
                cairo_set_source_surface(cr, img, 0, 0);
                cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_GOOD);
                cairo_paint(cr);
                cairo_destroy(cr);
                cairo_surface_destroy(img);
            }
        g_object_unref(loader);
        dashPost([id, out](App&) {
            g_cb.drawing--;
            g_dash.dirty = true;
            const auto it = g_cb.pics.find(id);
            if (it == g_cb.pics.end() || it->second) { if (out) cairo_surface_destroy(out); }  // (the tab was closed)
            else it->second = out;
        });
    }).detach();
}

// Up to four lines of an entry in a box.
void cbText(DashCtx& X, const std::string& s, const char* font, double px, double x, double y, double w, int lines, const Color& ink) {
    PangoFontDescription* fd = pango_font_description_from_string(font);
    pango_font_description_set_absolute_size(fd, px * PANGO_SCALE);
    PangoLayout* L = pango_cairo_create_layout(X.cr);
    pango_layout_set_font_description(L, fd);
    pango_font_description_free(fd);
    pango_layout_set_width(L, static_cast<int>(w * PANGO_SCALE));
    pango_layout_set_height(L, -lines);
    pango_layout_set_wrap(L, PANGO_WRAP_WORD_CHAR);
    pango_layout_set_ellipsize(L, PANGO_ELLIPSIZE_END);
    pango_layout_set_text(L, s.c_str(), static_cast<int>(s.size()));
    int h = 0;
    pango_layout_get_pixel_size(L, nullptr, &h);
    setSource(X.cr, ink);
    cairo_move_to(X.cr, x, y + (kCbCh - h) / 2);
    pango_cairo_show_layout(X.cr, L);
    g_object_unref(L);
}
void cbCard(DashCtx& X, int k, double x, double y) {
    DashClips& C = g_cb;
    const ClipEntry& e = C.all[static_cast<size_t>(C.shown[static_cast<size_t>(k)])];
    const int id = CbItem + k * 10;
    const bool hot = X.app.ic.hover >= id && X.app.ic.hover < id + 10;
    const auto hit = [&](int part, double hx, double hy, double w, double h) {
        const double top = std::max(hy, kCbTop), bottom = std::min(hy + h, kCbH);
        if (bottom > top) X.hit(id + part, hx, top, w, bottom - top);
    };
    hit(CbBody, x, y, kCbCw, kCbCh);
    cairo_save(X.cr);
    if (C.copied == e.line) {
        X.card(x, y, kCbCw, kCbCh, "primary", 22);
        drawIcon(X.cr, "check-circle", x + 20, y + kCbCh / 2 - 13, 26, X.app.color("on_primary"), true);
        X.text(i18n::tr("Copied"), 16, true, x + 56, y + kCbCh / 2, "on_primary");
    } else if (e.kind == ClipKind::Image) {
        const std::string pic = clipId(e.line);
        cbPicture(pic);
        const auto it = C.pics.find(pic);
        X.card(x, y, kCbCw, kCbCh, "secondary_container", 22);
        if (it != C.pics.end() && it->second) {
            roundedRect(X.cr, x, y, kCbCw, kCbCh, 22);
            cairo_clip(X.cr);
            cairo_translate(X.cr, x, y);
            cairo_scale(X.cr, 0.5, 0.5);
            cairo_set_source_surface(X.cr, it->second, 0, 0);
            cairo_paint(X.cr);
        } else {
            drawIcon(X.cr, "gallery", x + 18, y + kCbCh / 2 - 14, 28, X.app.color("on_secondary_container"), true);
            dashLine(X, clipLabel(e.line), 13, false, x + 58, y + kCbCh / 2, kCbCw - 74, "on_secondary_container");
        }
    } else if (e.kind == ClipKind::Colour) {
        roundedRect(X.cr, x, y, kCbCw, kCbCh, 22);
        setSource(X.cr, e.colour);
        cairo_fill(X.cr);
        const double light = 0.299 * e.colour.r + 0.587 * e.colour.g + 0.114 * e.colour.b;
        clkText(X.cr, X.L, e.text, 18, true, x + 20, y + kCbCh / 2, light > 0.55 ? Color{0, 0, 0} : Color{1, 1, 1}, 0.9);
    } else if (e.kind == ClipKind::Link) {
        X.card(x, y, kCbCw, kCbCh, "surface_container_high", 22);
        X.card(x + 16, y + kCbCh / 2 - 20, 40, 40, "primary_container", 20);
        drawIcon(X.cr, "link", x + 26, y + kCbCh / 2 - 10, 20, X.app.color("on_primary_container"));
        std::string rest = e.text.substr(e.text.find("//") + 2);
        if (rest.rfind("www.", 0) == 0) rest.erase(0, 4);
        const size_t slash = std::min(rest.find('/'), rest.size());
        const bool more = rest.size() > slash + 1;
        dashLine(X, rest.substr(0, slash), 14, true, x + 68, y + kCbCh / 2 - (more ? 10 : 0), kCbCw - 84, "on_surface");
        if (more) dashLine(X, rest.substr(slash), 12, false, x + 68, y + kCbCh / 2 + 11, kCbCw - 84, "on_surface_variant");
    } else {
        const bool code = e.kind == ClipKind::Code;
        X.card(x, y, kCbCw, kCbCh, code ? "tertiary_container" : "surface_container_high", 22);
        cbText(X, e.text, code ? "Monospace" : "Sans", code ? 12 : 13.5, x + 18, y, kCbCw - 36, 3, X.app.color(code ? "on_tertiary_container" : "on_surface"));
    }
    cairo_restore(X.cr);
    if (hot && C.copied != e.line) {
        roundedRect(X.cr, x, y, kCbCw, kCbCh, 22);
        setSource(X.cr, X.app.color("on_surface"), X.down(id) ? 0.14 : 0.07);
        cairo_fill(X.cr);
    }
    const auto disc = [&](int part, const char* icon, double cx, bool on) {
        hit(part, cx, y + 8, 30, 30);
        X.card(cx, y + 8, 30, 30, on ? "primary" : X.hot(id + part) ? "primary_container" : "surface_container", 15);
        drawIcon(X.cr, icon, cx + 7, y + 15, 16, X.app.color(on ? "on_primary" : X.hot(id + part) ? "on_primary_container" : "on_surface"), on);
    };
    if (hot || e.pinned) disc(CbPin, "pin", x + kCbCw - (hot ? 72 : 38), e.pinned);
    if (hot) disc(CbDelete, "trash-bin-minimalistic", x + kCbCw - 38, false);
}
bool cbAsking() { return Clock::now() - g_cb.clearAt < std::chrono::seconds(3); }
void dashClipboardPaint(DashCtx& X) {
    DashClips& C = g_cb;
    if (C.loaded && C.all.empty()) {
        X.card(0, 0, kCbW, kCbH, "surface_container_high", 28);
        dashEmpty(X, "clipboard", i18n::tr(C.missing ? "cliphist is not installed" : "Nothing copied yet"), i18n::tr(C.missing ? "It keeps what you copy, install it to see it here" : "What you copy shows up here"), 0, kCbW, kCbH / 2 + 4);
        return;
    }
    const bool rest = std::any_of(C.all.begin(), C.all.end(), [](const ClipEntry& e) { return !e.pinned; });
    const double used = rest ? dashPill(X, CbClear, "broom", i18n::tr(cbAsking() ? "Click again to clear" : "Clear all"), kCbW, 0, 40, cbAsking(), true) + 10 : 0;
    dashFieldPaint(X, C.search, CbSearch, "magnifer", i18n::tr("Search the clipboard"), 0, 0, kCbW - used);
    double x = 0;
    for (int i = 0; i < 6; i++) x += dashPill(X, CbFilter + i, "", i18n::tr(kCbFilters[i]), x, 50, 32, C.filter == i) + 8;
    if (C.shown.empty()) {
        if (C.loaded) X.text(i18n::tr("Nothing found"), 16, true, 0, (kCbTop + kCbH) / 2, "on_surface_variant", 1, kCbW, 1);
        return;
    }
    cairo_save(X.cr);
    cairo_rectangle(X.cr, 0, kCbTop, kCbW, kCbH - kCbTop);
    cairo_clip(X.cr);
    for (int k = 0; k < static_cast<int>(C.shown.size()); k++) {
        const double y = kCbTop + k / 3 * (kCbCh + kCbGap) - C.scroll;
        if (y + kCbCh > kCbTop && y < kCbH) cbCard(X, k, k % 3 * (kCbCw + kCbGap), y);
    }
    cairo_restore(X.cr);
}
void cbCopy(App& app, const ClipEntry& e) {
    if (e.gone) copyToClipboard(e.full);
    else runDetached({"sh", "-c", "cliphist decode \"$1\" | wl-copy", "sh", clipId(e.line).c_str()});
    if (!g_dash.pinned) { retractIslandCard(app); return; }
    g_cb.copied = e.line;
    g_cb.copiedAt = Clock::now();
}
void dashClipboardClick(App& app, int id, double, double, uint32_t button) {
    DashClips& C = g_cb;
    if (button != 0x110) return;
    C.search.focus = id == CbSearch;
    if (id >= CbFilter && id < CbFilter + 6) { C.filter = id - CbFilter; C.scroll = 0; cbFilter(); return; }
    if (id == CbClear) {
        if (!cbAsking()) { C.clearAt = Clock::now(); return; }
        C.clearAt = {};
        std::string lines;
        for (const ClipEntry& e : C.all) if (!e.pinned) lines += e.line + "\n";
        std::erase_if(C.all, [](const ClipEntry& e) { return !e.pinned; });
        cbFilter();
        cbRead(lines);
    }
    if (id < CbItem || id >= CbItem + 10 * static_cast<int>(C.shown.size())) return;
    const size_t at = static_cast<size_t>(C.shown[static_cast<size_t>((id - CbItem) / 10)]);
    const ClipEntry e = C.all[at];
    const int part = (id - CbItem) % 10;
    if (part == CbBody) cbCopy(app, e);
    else if (part == CbPin) {
        clipTogglePin(e.line);
        C.all[at].pinned = !e.pinned;
        if (e.gone) C.all.erase(C.all.begin() + static_cast<std::ptrdiff_t>(at));
        cbFilter();
    } else if (part == CbDelete) {
        if (e.pinned) clipTogglePin(e.line);
        C.all.erase(C.all.begin() + static_cast<std::ptrdiff_t>(at));
        cbFilter();
        if (!e.gone) cbRead(e.line + "\n");
    }
}
bool dashClipboardScroll(App&, int, int dir) {
    if (cbMaxScroll() <= 0) return false;
    g_cb.scroll = std::clamp(g_cb.scroll + dir * (kCbCh + kCbGap) / 2, 0.0, cbMaxScroll());
    return true;
}
bool dashClipboardKey(App& app, uint32_t key) {
    DashClips& C = g_cb;
    if (key == KEY_ESC && C.search.text.empty()) { C.search.focus = false; return false; }
    if (key == KEY_ESC) { C.search = {}; cbFilter(); return true; }
    if (key == KEY_ENTER && !C.shown.empty() && (C.search.focus || !C.search.text.empty())) { cbCopy(app, C.all[static_cast<size_t>(C.shown[0])]); return true; }
    if (!C.search.focus && (key == KEY_TAB || (key >= KEY_1 && key <= KEY_9))) return false;
    if (!dashFieldKey(app, C.search, key)) return false;  // (a letter starts a search)
    C.search.focus = true;
    C.scroll = 0;
    cbFilter();
    return true;
}
bool dashClipboardTick(App& app) {
    DashClips& C = g_cb;
    dashMail(app);
    const auto now = Clock::now();
    bool redraw = false;
    if (now - C.checkedAt > std::chrono::seconds(1)) {
        C.checkedAt = now;
        const timespec db = cbDbTime();
        if (!C.reading && (db.tv_sec != C.dbAt.tv_sec || db.tv_nsec != C.dbAt.tv_nsec)) cbRead();
    }
    if (C.clearAt != Clock::time_point{} && !cbAsking()) { C.clearAt = {}; redraw = true; }
    if (!C.copied.empty() && now - C.copiedAt > std::chrono::milliseconds(1200)) { C.copied.clear(); redraw = true; }
    return redraw;
}
void dashClipboardShow(App&, bool on) {
    DashClips& C = g_cb;
    if (on) {
        gchar* program = g_find_program_in_path("cliphist");
        C.missing = !program;
        g_free(program);
        cbRead();
        return;
    }
    for (auto& [id, s] : C.pics) if (s) cairo_surface_destroy(s);
    C.pics.clear();
    C.all.clear();
    C.shown.clear();
    C.search = {};
    C.copied.clear();
    C.filter = 0;
    C.scroll = 0;
    C.clearAt = {};
    C.loaded = false;
}
const DashTab kDashClipboard{"clipboard", "clipboard", "Clipboard", kCbW, kCbH, dashClipboardPaint, dashClipboardClick, nullptr, dashClipboardScroll, dashClipboardKey, dashClipboardTick, dashClipboardShow};
