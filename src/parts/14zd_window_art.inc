// Instagram reels have no artwork (the browser gives its own logo or a tiny site icon): while one is the player, the picture of the media widget,
// the player card and the bar is a frame of the Instagram window itself, a new one every 2 s while it plays.
void windowArtShow(App& app, bool on) {
    g_windowArt = on;
    loadCover(app, mediaCoverPath(app));
    refreshMediaCover(app);
    app.mediaW.blurKey = "\x01";
    drawAll(app);
    if (app.mediaW.open()) deskDraw(app, app.mediaW);
}

void windowArtTick(App& app, std::chrono::steady_clock::time_point now, int& timeoutMs) {
    static OverviewState& state = *new OverviewState;
    static std::unique_ptr<OvWin> win;
    static std::chrono::steady_clock::time_point next{};
    const bool wanted = wmKind() == Wm::Hyprland && !app.musicStatus.empty() && app.musicTitle.find("Instagram") != std::string::npos;
    if (!wanted) {
        if (win) { ovCaptureStop(*win); win.reset(); }
        if (g_windowArt) windowArtShow(app, false);  // back to the player's own picture
        next = {};
        return;
    }
    if (win && win->dead) { ovCaptureStop(*win); win.reset(); next = now + std::chrono::seconds(5); }
    if (win && state.dirty && win->hasFrame && win->surf) {
        state.dirty = false;
        constexpr int side = 300;
        const double iw = cairo_image_surface_get_width(win->surf), ih = cairo_image_surface_get_height(win->surf), s = side / std::min(iw, ih);
        cairo_surface_t* out = cairo_image_surface_create(CAIRO_FORMAT_RGB24, side, side);
        cairo_t* cr = cairo_create(out);
        cairo_scale(cr, s, s);
        cairo_set_source_surface(cr, win->surf, (side / s - iw) / 2, (side / s - ih) / 2);
        cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_GOOD);
        cairo_paint(cr);
        cairo_destroy(cr);
        const bool written = cairo_surface_write_to_png(out, windowArtPath().c_str()) == CAIRO_STATUS_SUCCESS;
        cairo_surface_destroy(out);
        if (written) windowArtShow(app, true);
    }
    const bool seen = anyBarSeen(app) || app.ic.open() || app.media.open() || (app.mediaW.open() && !deskCovered(app));
    const bool playing = seen && (app.musicStatus == "Playing" || !g_windowArt);
    if (now >= next && playing) {
        next = now + std::chrono::seconds(2);
        if (!win) {
            std::string id = captureArgv({"sh", "-c", "hyprctl -j clients | jq -r 'first(.[] | select(.class | test(\"instagram\"; \"i\"))) | .stableId'"});
            while (!id.empty() && id.back() == '\n') id.pop_back();
            if (!id.empty()) {
                win = std::make_unique<OvWin>();
                win->handleId = id;
                win->ov = &state;
                win->app = &app;
                ovCaptureStart(app, *win);
                next = now + std::chrono::milliseconds(200);
            }
        } else ovRequestFrame(*win);
    }
    if (playing) {
        const int ms = std::max(20, static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(next - now).count()));
        timeoutMs = timeoutMs < 0 ? ms : std::min(timeoutMs, ms);
    }
}
