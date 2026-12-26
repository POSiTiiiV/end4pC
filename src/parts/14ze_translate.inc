// The screen translator (Super+Shift+T): the screen, frozen, with every text replaced by its translation. The wheel zooms, dragging moves the
// picture, Esc closes. scripts/screen_translate.py reads and translates it.
struct TransBox { Rect r; Color back, ink; std::string text; double px = 0; };
struct ScreenTranslate {
    wl_surface* surface = nullptr;
    hidpi::SurfaceScale scale;
    zwlr_layer_surface_v1* layer = nullptr;
    cairo_surface_t* shot = nullptr;
    cairo_surface_t* blur = nullptr;
    bool configured = false, over = false, drag = false, done = false, failed = false;
    int w = 0, h = 0, gen = 0;
    double zoom = 1, x = 0, y = 0;
    std::string status;
    std::vector<TransBox> boxes;
};
ScreenTranslate g_trans;

Color transColor(const std::string& hex) {
    unsigned rgb = 0;
    std::sscanf(hex.c_str(), "#%x", &rgb);
    return {((rgb >> 16) & 255) / 255.0, ((rgb >> 8) & 255) / 255.0, (rgb & 255) / 255.0};
}

// The biggest letters (at most 100 px) with which the text, wrapped at the width, is not higher than the box.
double transFit(PangoLayout* L, const std::string& text, double w, double h) {
    double lo = 1, hi = 100;
    pango_layout_set_text(L, text.c_str(), -1);
    pango_layout_set_width(L, static_cast<int>(w * PANGO_SCALE));
    while (hi - lo > 0.25) {
        const double mid = (lo + hi) / 2;
        PangoFontDescription* fd = pango_font_description_from_string("Sans");
        pango_font_description_set_absolute_size(fd, mid * PANGO_SCALE);
        pango_layout_set_font_description(L, fd);
        pango_font_description_free(fd);
        int tw = 0, th = 0;
        pango_layout_get_pixel_size(L, &tw, &th);
        (th > h || tw > w ? hi : lo) = mid;
    }
    return lo;
}

void drawTranslate(App& app) {
    ScreenTranslate& S = g_trans;
    if (!S.surface || !S.configured || S.w <= 0 || S.h <= 0) return;
    hidpi::Frame hf;
    if (!hidpi::begin(hf, S.w, S.h, S.scale.factor(), "end4pC-translate")) return;
    cairo_t* cr = mkcr(hf.surface);
    cairo_set_source_rgb(cr, 0, 0, 0);
    cairo_paint(cr);
    const double iw = cairo_image_surface_get_width(S.shot), ih = cairo_image_surface_get_height(S.shot);
    cairo_save(cr);
    cairo_translate(cr, S.x, S.y);
    cairo_scale(cr, S.zoom * S.w / iw, S.zoom * S.h / ih);  // (from here in pixels of the screenshot, as the boxes are)
    cairo_set_source_surface(cr, S.shot, 0, 0);
    cairo_paint(cr);
    PangoLayout* L = pango_cairo_create_layout(cr);
    pango_layout_set_wrap(L, PANGO_WRAP_WORD_CHAR);
    pango_layout_set_alignment(L, PANGO_ALIGN_CENTER);
    for (TransBox& b : S.boxes) {
        cairo_save(cr);
        roundedRect(cr, b.r.x, b.r.y, b.r.w, b.r.h, 4);
        cairo_clip(cr);
        cairo_save(cr);
        cairo_scale(cr, iw / cairo_image_surface_get_width(S.blur), ih / cairo_image_surface_get_height(S.blur));
        cairo_set_source_surface(cr, S.blur, 0, 0);
        cairo_paint(cr);
        cairo_restore(cr);
        setSource(cr, b.back, 0.6);
        cairo_paint(cr);
        const bool upright = b.r.h > b.r.w && g_utf8_strlen(b.text.c_str(), -1) > 1;  // (a column of text: the translation is turned)
        const double w = upright ? b.r.h : b.r.w, h = upright ? b.r.w : b.r.h;
        if (b.px <= 0) b.px = transFit(L, b.text, w, h);
        PangoFontDescription* fd = pango_font_description_from_string("Sans");
        pango_font_description_set_absolute_size(fd, b.px * PANGO_SCALE);
        pango_layout_set_font_description(L, fd);
        pango_font_description_free(fd);
        pango_layout_set_width(L, static_cast<int>(w * PANGO_SCALE));
        pango_layout_set_text(L, b.text.c_str(), -1);
        int th = 0;
        pango_layout_get_pixel_size(L, nullptr, &th);
        cairo_translate(cr, b.r.x + b.r.w / 2, b.r.y + b.r.h / 2);
        if (upright) cairo_rotate(cr, M_PI / 2);
        cairo_move_to(cr, -w / 2, -th / 2.0);
        setSource(cr, b.ink);
        pango_cairo_show_layout(cr, L);
        cairo_restore(cr);
    }
    cairo_restore(cr);
    g_object_unref(L);
    if (!S.done) {
        cairo_set_source_rgba(cr, 0, 0, 0, 0.73);
        cairo_paint(cr);
        L = pango_cairo_create_layout(cr);
        const Color white{1, 1, 1};
        drawIcon(cr, S.failed ? "danger-triangle" : "text-square", S.w / 2.0 - 24, S.h / 2.0 - 70, 48, S.failed ? app.color("error") : white);
        clkText(cr, L, "Screen translator", 18, true, (S.w - clkTextWidth(L, "Screen translator", 18, true)) / 2.0, S.h / 2.0, white);
        const double w = std::min(clkTextWidth(L, S.status, 14, false) + 2.0, S.w - 80.0);
        clkText(cr, L, S.status, 14, false, (S.w - w) / 2, S.h / 2.0 + 30, white, 1, w);
        g_object_unref(L);
    }
    cairo_destroy(cr);
    wl_buffer* buffer = hidpi::buffer(hf, app.shm);
    if (!buffer) return;
    wl_buffer_add_listener(buffer, &kConfirmBuffer, nullptr);
    hidpi::present(S.surface, buffer, hf, S.scale);
}

void closeTranslate() {
    ScreenTranslate& S = g_trans;
    if (!S.surface) return;
    if (S.layer) zwlr_layer_surface_v1_destroy(S.layer);
    hidpi::detach(S.scale);
    wl_surface_destroy(S.surface);
    cairo_surface_destroy(S.shot);
    cairo_surface_destroy(S.blur);
    const int gen = S.gen + 1;  // (what the script still says is not for the next one)
    S = ScreenTranslate{};
    S.gen = gen;
}

void onTransConfigure(void* d, zwlr_layer_surface_v1* layer, uint32_t serial, uint32_t w, uint32_t h) {
    zwlr_layer_surface_v1_ack_configure(layer, serial);
    g_trans.w = static_cast<int>(w);
    g_trans.h = static_cast<int>(h);
    g_trans.configured = true;
    drawTranslate(*static_cast<App*>(d));
}
void onTransClosed(void*, zwlr_layer_surface_v1*) { closeTranslate(); }
const zwlr_layer_surface_v1_listener kTransListener = {onTransConfigure, onTransClosed};

void openTranslate(App& app) {
    ScreenTranslate& S = g_trans;
    if (S.surface || app.cap.open() || !app.compositor || !app.layerShell || !app.shm) return;
    if (anyPopupOpen(app)) { closeAllPopups(app); syncCatcher(app); drawAll(app); usleep(120000); }
    std::string mon, other;
    std::istringstream(capFocusedOutputInfo(other)) >> mon;
    cairo_surface_t* shot = mon.empty() ? nullptr : capFreezeOutput(mon);
    std::string file = capCacheDir() + "/translate-XXXXXX.png";
    const int fd = shot ? mkstemps(file.data(), 4) : -1;
    if (fd >= 0) close(fd);
    if (fd < 0 || cairo_surface_write_to_png(shot, file.c_str()) != CAIRO_STATUS_SUCCESS) {
        if (shot) cairo_surface_destroy(shot);
        if (fd >= 0) unlink(file.c_str());
        runDetached({"notify-send", "-a", "end4pC", "Screen translator", "The screen could not be captured (is grim installed?)"});
        return;
    }
    S.shot = shot;
    S.blur = cairo_image_surface_create(CAIRO_FORMAT_RGB24, 96, 54);  // (so small that nothing can be read once it is stretched again)
    cairo_t* cr = mkcr(S.blur);
    cairo_scale(cr, 96.0 / cairo_image_surface_get_width(shot), 54.0 / cairo_image_surface_get_height(shot));
    cairo_set_source_surface(cr, shot, 0, 0);
    cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_GOOD);
    cairo_paint(cr);
    cairo_destroy(cr);
    S.status = "Getting ready";
    S.surface = wl_compositor_create_surface(app.compositor);
    attachScale(app, S.scale, S.surface, [&app] { drawTranslate(app); });
    wl_output* output = nullptr;
    for (const auto& bar : app.bars) if (bar->connector == mon) output = bar->output;
    S.layer = zwlr_layer_shell_v1_get_layer_surface(app.layerShell, S.surface, output, ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY, "end4pC-capture");
    zwlr_layer_surface_v1_set_anchor(S.layer, ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP | ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM | ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT | ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
    zwlr_layer_surface_v1_set_exclusive_zone(S.layer, -1);
    zwlr_layer_surface_v1_set_keyboard_interactivity(S.layer, ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE);
    zwlr_layer_surface_v1_add_listener(S.layer, &kTransListener, &app);
    wl_surface_commit(S.surface);

    std::string python = homeDir() + "/.local/state/quickshell/.venv/bin/python";  // (it has Google's sign-in and OpenCV, as end4-pC uses them)
    if (access(python.c_str(), X_OK) != 0) python = "python3";
    const char* locale = std::getenv("LANG");
    const std::vector<std::string> args = {python, "-I", scriptPath("screen_translate.py"), file, app.cfg.language.empty() ? locale ? locale : "en" : app.cfg.language};
    const int gen = S.gen;
    std::thread([args, gen] {
        const std::string all = captureArgv(args, "", [gen](const std::string& line) { if (line.rfind("stage\t", 0) == 0) onlinePost({"translate", "", line, "", gen}); });
        unlink(args[3].c_str());  // (the script did, unless it could not start)
        onlinePost({"translate", "", all.empty() ? "error\tThe translation failed" : all, "done", gen});
    }).detach();
}

// What the script says: the stages as they come, then everything at once.
void translateEvent(App& app, const OnlineEvent& ev) {
    ScreenTranslate& S = g_trans;
    if (!S.surface || ev.gen != S.gen) return;
    std::istringstream in(ev.text);
    for (std::string line; std::getline(in, line);) {
        const auto f = splitTabs(line);
        if (f.size() > 1 && f[0] != "box") { S.status = f[1]; S.failed = f[0] == "error"; }
        else if (f.size() > 7) S.boxes.push_back({{std::atof(f[1].c_str()), std::atof(f[2].c_str()), std::atof(f[3].c_str()), std::atof(f[4].c_str())}, transColor(f[5]), transColor(f[6]), f[7]});
    }
    S.done = !ev.id.empty() && !S.failed;
    drawTranslate(app);
}

void translateMotion(App& app, double x, double y) {
    ScreenTranslate& S = g_trans;
    if (S.drag) { S.x += x - app.pointerX; S.y += y - app.pointerY; }
    app.pointerX = x;
    app.pointerY = y;
    if (S.drag) drawTranslate(app);
}
void translateZoom(App& app, bool out) {
    ScreenTranslate& S = g_trans;
    const double to = std::clamp(S.zoom * (out ? 0.9 : 1.1), 0.1, 5.0);
    S.x = app.pointerX - (app.pointerX - S.x) / S.zoom * to;
    S.y = app.pointerY - (app.pointerY - S.y) / S.zoom * to;
    S.zoom = to;
    drawTranslate(app);
}
