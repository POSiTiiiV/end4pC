// "Find song": a card that listens to the computer's sound or to the microphone and says which song it is (scripts/find_song.py, with songrec and Shazam).
// It listens as soon as it opens and only while it is open.
struct FindSong {
    wl_surface* surface = nullptr;
    hidpi::SurfaceScale scale;
    zwlr_layer_surface_v1* layer = nullptr;
    cairo_surface_t* cover = nullptr;
    bool configured = false, over = false, mic = false, listening = false;
    int gen = 0, hover = -1;
    pid_t pid = 0;
    double level = 0, spin = 0;
    std::string title, artist, url, error;
};
FindSong g_find;
enum { kFsClose, kFsDesktop, kFsMic, kFsFirst, kFsSecond, kFsThird, kFsCount };
constexpr double kFsPad = 24, kFsShape = 176, kFsW = 400, kFsH = 452, kFsBtnY = kFsH - kFsPad - 44, kFsSrcY = 72;
Rect fsRect(int id) {
    const double in = kFsW - 2 * kFsPad, third = (in - 16) / 3, half = (in - 4) / 2;
    if (id == kFsClose) return {kFsW - kFsPad - 32, kFsPad - 4, 32, 32};
    if (id <= kFsMic) return {kFsPad + (id - kFsDesktop) * (half + 4), kFsSrcY, half, 40};
    return {kFsPad + (id - kFsFirst) * (third + 8), kFsBtnY, third, 44};
}
bool fsSpotify() { static const bool has = access("/usr/bin/spotify", X_OK) == 0; return has; }

void drawFindSong(App& app) {
    FindSong& S = g_find;
    if (!S.surface || !S.configured) return;
    hidpi::Frame hf;
    if (!hidpi::begin(hf, static_cast<int>(kFsW), static_cast<int>(kFsH), S.scale.factor(), "end4pC-find-song")) return;
    cairo_t* cr = mkcr(hf.surface);
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    cairo_set_source_rgba(cr, 0, 0, 0, 0);
    cairo_paint(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
    PangoLayout* L = pango_cairo_create_layout(cr);
    roundedRect(cr, 0, 0, kFsW, kFsH, 28);
    setSource(cr, app.color("surface_container"), 0.98);
    cairo_fill(cr);
    const Color ink = app.color("on_surface"), soft = app.color("on_surface_variant");
    clkText(cr, L, i18n::tr("Find song"), 18, true, kFsPad, fsRect(kFsClose).y + 16, ink);
    const auto button = [&](int id, const char* icon, const std::string& label, const char* role, double r) {
        const Rect b = fsRect(id);
        const Color on = app.color(("on_" + std::string(role)).c_str());
        roundedRect(cr, b.x, b.y, b.w, b.h, r);
        setSource(cr, app.color(role));
        cairo_fill_preserve(cr);
        setSource(cr, on, S.hover == id ? 0.1 : 0);
        cairo_fill(cr);
        const double tw = clkTextWidth(L, label, 13, true), x = b.x + (b.w - tw - (icon ? 26 : 0)) / 2;
        if (icon) drawIcon(cr, icon, x, b.y + b.h / 2 - 9, 18, on, true);
        clkText(cr, L, label, 13, true, x + (icon ? 26 : 0), b.y + b.h / 2, on);
    };
    const Rect c = fsRect(kFsClose);
    roundedRect(cr, c.x, c.y, c.w, c.h, 16);
    setSource(cr, ink, S.hover == kFsClose ? 0.14 : 0.07);
    cairo_fill(cr);
    drawIcon(cr, "close", c.x + 7, c.y + 7, 18, soft);
    button(kFsDesktop, "monitor", i18n::tr("Desktop audio"), S.mic ? "secondary_container" : "primary", S.mic ? 12 : 20);  // (connected buttons: the chosen one is round)
    button(kFsMic, "microphone", i18n::tr("Microphone"), S.mic ? "primary" : "secondary_container", S.mic ? 20 : 12);

    const double cx = kFsW / 2, cy = kFsSrcY + 40 + 20 + kFsShape / 2, size = kFsShape * (S.listening ? 0.72 + 0.28 * S.level : S.cover ? 1 : 0.8);
    cairo_save(cr);
    cairo_translate(cr, cx, cy);
    cairo_rotate(cr, S.listening ? S.spin : 0);
    shapePath(cr, S.title.empty() ? "Cookie12Sided" : "Cookie9Sided", -size / 2, -size / 2, size);
    if (S.cover) {
        cairo_clip(cr);
        cairo_scale(cr, size / cairo_image_surface_get_width(S.cover), size / cairo_image_surface_get_width(S.cover));
        cairo_set_source_surface(cr, S.cover, -cairo_image_surface_get_width(S.cover) / 2.0, -cairo_image_surface_get_width(S.cover) / 2.0);
        cairo_paint(cr);
    } else {
        setSource(cr, app.color(S.error.empty() ? "primary_container" : "surface_container_highest"));
        cairo_fill(cr);
    }
    cairo_restore(cr);
    if (!S.cover) drawIcon(cr, !S.error.empty() ? "music-library" : S.mic && S.listening ? "microphone" : "music-notes", cx - 28, cy - 28, 56, S.error.empty() ? app.color("on_primary_container") : soft, true);

    const auto centred = [&](const std::string& text, double px, bool bold, double y, const Color& color) {
        pango_layout_set_ellipsize(L, PANGO_ELLIPSIZE_END);
        pango_layout_set_width(L, static_cast<int>((kFsW - 2 * kFsPad) * PANGO_SCALE));
        clkText(cr, L, text, px, bold, kFsPad, y, color, 1, kFsW - 2 * kFsPad, 1);
        pango_layout_set_width(L, -1);
        pango_layout_set_ellipsize(L, PANGO_ELLIPSIZE_NONE);
    };
    const double ty = cy + kFsShape / 2 + 26;
    if (!S.title.empty()) {
        centred(S.title, 19, true, ty, ink);
        centred(S.artist, 14, false, ty + 25, soft);
        button(kFsFirst, nullptr, fsSpotify() ? "Spotify" : "Shazam", "primary", 22);
        button(kFsSecond, nullptr, "YouTube", "secondary_container", 22);
        button(kFsThird, nullptr, i18n::tr("Copy"), "secondary_container", 22);
    } else if (!S.error.empty()) {
        centred(i18n::tr(S.error.c_str()), 14, false, ty, ink);
        button(kFsSecond, nullptr, i18n::tr("Try again"), "primary", 22);
    } else {
        centred(i18n::tr("Listening…"), 19, true, ty, ink);
        centred(i18n::tr(S.mic ? "To what the microphone hears" : "To what this computer plays"), 14, false, ty + 25, soft);
    }
    g_object_unref(L);
    cairo_destroy(cr);
    wl_buffer* buffer = hidpi::buffer(hf, app.shm);
    if (!buffer) return;
    wl_buffer_add_listener(buffer, &kConfirmBuffer, nullptr);
    hidpi::present(S.surface, buffer, hf, S.scale);
}

void findSongStop() {
    FindSong& S = g_find;
    if (S.pid > 0) kill(S.pid, SIGTERM);
    S.pid = 0;
    S.gen++;  // (what the script still says is not for the next one)
    S.listening = false;
}
void findSongListen(App& app, bool mic) {
    FindSong& S = g_find;
    findSongStop();
    if (S.cover) cairo_surface_destroy(S.cover);
    S.cover = nullptr;
    S.title.clear();
    S.error.clear();
    S.level = 0;
    S.mic = mic;
    S.listening = true;
    std::filesystem::create_directories(capCacheDir());
    const std::vector<std::string> args = {"python3", "-I", scriptPath("find_song.py"), mic ? "mic" : "desktop", capCacheDir() + "/find-song.jpg"};
    const int gen = S.gen;
    std::thread([args, gen] {
        captureArgv(args, "", [gen](const std::string& line) { onlinePost({"song", "", line, "", gen}); });
        onlinePost({"song", "", "", "done", gen});
    }).detach();
    drawFindSong(app);
}
void closeFindSong() {
    FindSong& S = g_find;
    if (!S.surface) return;
    findSongStop();
    if (S.layer) zwlr_layer_surface_v1_destroy(S.layer);
    hidpi::detach(S.scale);
    wl_surface_destroy(S.surface);
    if (S.cover) cairo_surface_destroy(S.cover);
    const int gen = S.gen;
    S = FindSong{};
    S.gen = gen;
}

void findSongEvent(App& app, const OnlineEvent& ev) {
    FindSong& S = g_find;
    const auto f = splitTabs(ev.text);
    if (ev.gen != S.gen || !S.listening) {
        if (f.size() > 1 && f[0] == "pid") kill(std::atoi(f[1].c_str()), SIGTERM);  // (closed before it had said its number)
        return;
    }
    if (!ev.id.empty()) { S.listening = false; S.pid = 0; if (S.title.empty() && S.error.empty()) S.error = "Something went wrong"; }
    else if (f.size() < 2) return;
    else if (f[0] == "pid") S.pid = std::atoi(f[1].c_str());
    else if (f[0] == "level") {
        S.level += (std::atoi(f[1].c_str()) / 100.0 - S.level) * 0.35;
        if (g_animEnabled) S.spin = std::fmod(S.spin + 0.025, 2 * M_PI);
    } else {
        S.listening = false;
        S.pid = 0;
        if (f[0] == "error") S.error = f[1];
        else if (f.size() > 4) {
            S.title = f[1];
            S.artist = f[2];
            S.url = f[3];
            S.cover = loadSquare(f[4], 400);
        }
    }
    drawFindSong(app);
}

void onFindConfigure(void* d, zwlr_layer_surface_v1* layer, uint32_t serial, uint32_t, uint32_t) {
    zwlr_layer_surface_v1_ack_configure(layer, serial);
    g_find.configured = true;
    drawFindSong(*static_cast<App*>(d));
}
void onFindClosed(void*, zwlr_layer_surface_v1*) { closeFindSong(); }
const zwlr_layer_surface_v1_listener kFindListener = {onFindConfigure, onFindClosed};

void openFindSong(App& app, bool mic) {
    FindSong& S = g_find;
    if (!app.compositor || !app.layerShell || !app.shm) return;
    if (S.surface) { findSongListen(app, mic); return; }
    const Bar* bar = mainBar(app);
    S.surface = wl_compositor_create_surface(app.compositor);
    attachScale(app, S.scale, S.surface, [&app] { drawFindSong(app); });
    S.layer = zwlr_layer_shell_v1_get_layer_surface(app.layerShell, S.surface, bar ? bar->output : nullptr, ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY, "end4pC-find-song");
    zwlr_layer_surface_v1_set_anchor(S.layer, 0);  // (no anchor: centred on the screen)
    zwlr_layer_surface_v1_set_size(S.layer, static_cast<uint32_t>(kFsW), static_cast<uint32_t>(kFsH));
    zwlr_layer_surface_v1_set_exclusive_zone(S.layer, -1);
    zwlr_layer_surface_v1_set_keyboard_interactivity(S.layer, ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_ON_DEMAND);
    zwlr_layer_surface_v1_add_listener(S.layer, &kFindListener, &app);
    wl_surface_commit(S.surface);
    findSongListen(app, mic);
}

void findSongMotion(App& app) {
    FindSong& S = g_find;
    int over = -1;
    for (int id = 0; id < kFsCount; id++)
        if (fsRect(id).contains(app.pointerX, app.pointerY) && (id < kFsFirst || !S.title.empty() || (id == kFsSecond && !S.error.empty()))) over = id;
    if (over != S.hover) { S.hover = over; drawFindSong(app); }
}
void findSongClick(App& app) {
    FindSong& S = g_find;
    const std::string both = S.title + " " + S.artist;
    if (S.hover == kFsClose) closeFindSong();
    else if (S.hover == kFsDesktop || S.hover == kFsMic) findSongListen(app, S.hover == kFsMic);
    else if (S.hover == kFsSecond && S.title.empty()) findSongListen(app, S.mic);
    else if (S.hover == kFsFirst) runDetached({"xdg-open", (fsSpotify() ? "spotify:search:" + urlEncode(both) : S.url).c_str()});
    else if (S.hover == kFsSecond) runDetached({"xdg-open", ("https://www.youtube.com/results?search_query=" + urlEncode(both)).c_str()});
    else if (S.hover == kFsThird) runDetached({"wl-copy", "--", (S.title + " - " + S.artist).c_str()});
}
