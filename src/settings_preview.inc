// The preview of the wallpaper transition (Settings > Desktop > Wallpaper): the last two wallpapers, with the real shaders of the shell. It plays
// once when it comes into view, when the transition or its length changes, and on a click; the graphics card is only used while it plays.
constexpr int kTransW = 480, kTransH = 270;
struct PreviewPic { cairo_surface_t* pic = nullptr; wallpaper::SubjectArt art; };  // art: its cut-out, if the Subject finder has made one, and its name
using PicturePair = std::array<PreviewPic, 2>;
void freePic(PreviewPic& p) {
    for (cairo_surface_t* s : {p.pic, p.art.mask, p.art.title, p.art.depth}) if (s) cairo_surface_destroy(s);
    p = {};
}
struct Preview {
    std::future<PicturePair> loading;
    PicturePair pics{};  // [0] is the old one, [1] the new one
    cairo_surface_t* frame = nullptr;
    std::string kind, played;  // played: the settings it has been played with
    Clock::time_point start, next;
    double ms = 0;
    bool seen = false, playing = false;  // seen: it was in the last picture of the window
#ifdef END4PC_HAVE_WALLPAPER_EGL
    std::unique_ptr<wallpaper::EglRenderer> renderer;
    wl_surface* surface = nullptr;  // it never gets a role: the frames are read back
    std::unique_ptr<wallpaper::EglTransition> transition;
#endif
} g_preview;

bool previewBusy() { return g_preview.playing || g_preview.loading.valid(); }
int previewWait(Clock::time_point now) {  // ms until its next frame; the 16 ms of the other animations would only spin
    return g_preview.playing ? std::clamp<long>(std::chrono::ceil<std::chrono::milliseconds>(g_preview.next - now).count(), 0, 33) : 32;
}
void previewStop() {
    g_preview.playing = false;
#ifdef END4PC_HAVE_WALLPAPER_EGL
    g_preview.transition.reset();
    g_preview.renderer.reset();
    if (g_preview.surface) { wl_surface_destroy(g_preview.surface); g_preview.surface = nullptr; }
#endif
}
PicturePair previewPictures() {
    std::vector<std::string> paths = {collageWallpaper()};
    std::ifstream recent(stateDir() + "/wallpaper-recent.txt");
    for (std::string line; std::getline(recent, line);) if (!line.empty() && line != paths[0]) paths.push_back(line);
    PicturePair out{};
    int found = 0;
    for (size_t i = 0; i < std::min<size_t>(paths.size(), 8) && found < 2; i++)  // (a video or a set of pictures is passed over)
        if (cairo_surface_t* s = coverSurface(paths[i], kTransW, kTransH)) {
            PreviewPic& p = out[1 - found++];
            p.pic = s;
            struct stat st{};
            if (stat(paths[i].c_str(), &st) == 0)
                if (const std::string cut = cutoutFile(paths[i], st), depth = depthFile(cut); true) {
                    if (fileHasContent(cut)) p.art.mask = coverSurface(cut, kTransW, kTransH);
                    if (fileHasContent(depth)) p.art.depth = coverSurface(depth, kTransW, kTransH);
                }
            if (const std::string name = wallpaper::pictureTitle(paths[i]); !name.empty()) p.art.title = renderPictureTitle(name, kTransW, kTransH, 1, p.art.titleBox);
        }
    return out;
}
void previewPlay() {
    previewStop();
    Preview& p = g_preview;
    std::swap(p.pics[0], p.pics[1]);
    p.kind = g.val["wallpaperTransition"];
    if (p.kind == "random") {
        const Opts all = wallpaperTransitions();
        p.kind = all[2 + std::rand() % (all.size() - 2)].first;  // (after None and Random)
    }
    if (p.kind == "none") return;
    p.kind = std::string(wallpaper::playable(p.kind, p.pics[1].art.mask, p.pics[1].art.title));  // (what the shell would play too)
    p.ms = std::max(std::atoi(g.val["wallpaperTransitionMs"].c_str()), wallpaper::transitionMinMs(p.kind));
#ifdef END4PC_HAVE_WALLPAPER_EGL
    const Color accent = g.color("primary");
    const float tint[3] = {static_cast<float>(accent.r), static_cast<float>(accent.g), static_cast<float>(accent.b)};
    p.renderer = std::make_unique<wallpaper::EglRenderer>(g.display);
    p.surface = wl_compositor_create_surface(g.compositor);
    p.transition = p.renderer->begin(p.surface, p.pics[0].pic, p.pics[1].pic, p.kind, kTransW, kTransH, tint, p.pics[1].art);
#endif
    p.start = p.next = Clock::now();
    p.playing = true;
}
void previewTick(Clock::time_point now) {
    Preview& p = g_preview;
    if (p.loading.valid()) {
        if (p.loading.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
        const PicturePair got = p.loading.get();
        for (int i = 0; i < 2; i++) {
            p.pics[i] = got[i];
            if (p.pics[i].pic) continue;  // no two wallpapers to show: a plain colour
            p.pics[i].pic = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, kTransW, kTransH);
            cairo_t* cr = cairo_create(p.pics[i].pic);
            src(cr, g.color(i ? "primary" : "tertiary"));
            cairo_paint(cr);
            cairo_destroy(cr);
        }
        std::swap(p.pics[0], p.pics[1]);  // (previewPlay turns them round)
        p.frame = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, kTransW, kTransH);
        g.dirty = true;
    }
    if (!p.seen) {
        if (!p.frame) return;
        previewStop();
        for (PreviewPic& pic : p.pics) freePic(pic);
        cairo_surface_destroy(p.frame);
        p.frame = nullptr;
        p.played.clear();
        return;
    }
    if (!p.frame) { p.loading = std::async(std::launch::async, previewPictures); return; }
    if (g.dragHit >= 0 || g.animT < 1) return;
    if (const std::string want = g.val["wallpaperTransition"] + "|" + g.val["wallpaperTransitionMs"]; want != p.played) { p.played = want; previewPlay(); g.dirty = true; }
    if (!p.playing || now < p.next) return;
    p.next = now + std::chrono::milliseconds(33);
    g.dirty = true;
    double t = std::chrono::duration<double, std::milli>(now - p.start).count() / p.ms;
    if (t >= 1) { previewStop(); return; }
    if (wallpaper::transitionMinMs(p.kind) <= 0) t = t < 0.5 ? 4 * t * t * t : 1 - std::pow(2 - 2 * t, 3) / 2;  // (as the shell does)
#ifdef END4PC_HAVE_WALLPAPER_EGL
    if (p.transition && p.transition->paint(static_cast<float>(t), p.frame)) return;
#endif
    cairo_t* cr = cairo_create(p.frame);  // no graphics card: a fade, like the shell
    cairo_set_source_surface(cr, p.pics[0].pic, 0, 0);
    cairo_paint(cr);
    cairo_set_source_surface(cr, p.pics[1].pic, 0, 0);
    cairo_paint_with_alpha(cr, t);
    cairo_destroy(cr);
}
void drawPreview(cairo_t* cr, const Rect& r, int row, double oy, bool live) {
    Preview& p = g_preview;
    const double y = r.y + oy;
    if (live && y < cardH() && y + r.h > kHeader) p.seen = true;
    cairo_save(cr);
    rrect(cr, r.x, y, r.w, r.h, 16);
    src(cr, g.color("surface_container_highest"));
    cairo_fill_preserve(cr);
    cairo_clip(cr);
    if (p.frame) {
        cairo_translate(cr, r.x, y);
        cairo_scale(cr, r.w / kTransW, r.h / kTransH);
        cairo_set_source_surface(cr, p.playing ? p.frame : p.pics[1].pic, 0, 0);
        cairo_paint(cr);
    }
    cairo_restore(cr);
    if (!live) return;
    g.hits.push_back({r, row, -1, WallPreview});
    if (p.playing || g.hoverHit != static_cast<int>(g.hits.size()) - 1) return;
    cairo_new_sub_path(cr);
    cairo_arc(cr, r.x + r.w / 2, y + r.h / 2, 26, 0, 2 * M_PI);
    src(cr, g.color("primary_container"), 0.92);
    cairo_fill(cr);
    icon(cr, "play", r.x + r.w / 2 - 12, y + r.h / 2 - 12, 24, g.color("on_primary_container"), true);
}
