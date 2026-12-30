// Dashboard > Media: the player that counts, in one of three looks (a record, a cassette, the cover), with its synced lyrics and the visualizer.
constexpr double kDmW = 824, kDmH = 392, kDmLeft = 344, kDmX = 368, kDmRight = kDmW - kDmX, kDmArt = 256, kDmArtX = (kDmLeft - kDmArt) / 2, kDmArtY = 60;
constexpr int kDmBars = 24;
enum DmId { DmPrev = 1, DmPlay, DmNext, DmShuffle, DmLoop, DmSeek, DmVol, DmClear, DmLook = 10, DmPlayer = 20, DmLine = 1000 };
enum DmLookId { DmVinyl, DmCassette, DmCover };
constexpr struct { const char *id, *icon, *name; } kDmLooks[3] = {{"vinyl", "vinyl-record", "Vinyl"}, {"cassette", "cassette", "Cassette"}, {"cover", "gallery", "Cover"}};

struct DmTones { Color bg, ink, accent, onAccent; };
struct DashMedia {
    int look = -1;
    double spin = 0, speed = 0, wave = 0, phase = 0, arm = 0, grow = 1, bars[kDmBars] = {};  // eased: how fast the record turns, the height of the wave...
    bool moving = false;
    std::chrono::steady_clock::time_point last{}, sent{}, nextPoll{};
    struct Answer { std::string player; std::vector<mediaplayer::Snapshot> players; mediaplayer::Modes modes; };
    std::future<Answer> poll;  // (playerctl can hang: it is asked on a thread)
    mediaplayer::Modes modes;
    bool hasVolume = false;
    std::string track;
    cairo_surface_t *cover = nullptr, *disc = nullptr, *sheen = nullptr;  // the cover in its own size, and the record made of it
    std::string coverKey;
    std::future<cairo_surface_t*> coverJob;
    bool colourful = false;
    double hue = 0, sat = 0;
    std::vector<LyricLine> lines;
    std::vector<double> top, high;  // of each line in the column of lyrics
    std::string lyrics = "idle";
    uint64_t lyricsSeen = ~0ull;
    double line = 0;
};
DashMedia g_dm;

std::string dmFile() { return stateDir() + "/dashboard-media.txt"; }

// Asks the player where it is, at most every `everyMs`, without waiting for the answer.
void dashPlayerPoll(App& app, int everyMs) {
    DashMedia& S = g_dm;
    const auto now = std::chrono::steady_clock::now();
    const std::string track = app.musicPlayer + "\n" + app.musicTitle + "\n" + app.musicArtist;
    if (track != S.track) { S.track = track; S.nextPoll = {}; }
    if (S.poll.valid() && S.poll.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        const DashMedia::Answer a = S.poll.get();
        if (a.player == app.musicPlayer) {
            mediaApply(app, a.players);
            S.modes = a.modes;
            const auto* here = mediaplayer::find(a.players, app.musicPlayer, app.musicTitle);
            S.hasVolume = a.modes.volume && here && here->volume;
            g_dash.dirty = true;
        }
    }
    if (S.poll.valid() || now < S.nextPoll || app.musicPlayer.empty()) return;
    S.nextPoll = now + std::chrono::milliseconds(everyMs);
    S.poll = std::async(std::launch::async, [player = app.musicPlayer, clock = app.musicPlaybackPlayer] {
        DashMedia::Answer a{player, mediaSnapshots(player), mediaplayer::modes(clock.empty() ? player : clock)};
        if (!clock.empty() && clock != player) a.modes.volume = mediaplayer::modes(player).volume;
        return a;
    });
}
void dashPlayPause(App& app) {
    MediaPanel& M = app.media;
    if (app.musicStatus.empty()) return;
    mediaSend(app, {"play-pause"});
    M.position = mediaPositionNow(M);
    M.polledAt = std::chrono::steady_clock::now();
    M.status = M.status == "Playing" ? "Paused" : "Playing";
    g_dm.nextPoll = M.polledAt + std::chrono::milliseconds(400);
}

// The hue most of the colour of a picture has (a grey one has none).
void dmHue(cairo_surface_t* img, double& hue, double& sat) {
    cairo_surface_flush(img);
    const int w = cairo_image_surface_get_width(img), h = cairo_image_surface_get_height(img), stride = cairo_image_surface_get_stride(img);
    const unsigned char* px = cairo_image_surface_get_data(img);
    double x = 0, y = 0, all = 0;
    for (int j = 0; j < h; j += 6)
        for (int i = 0; i < w; i += 6) {
            const uint32_t v = reinterpret_cast<const uint32_t*>(px + j * stride)[i];
            const Hsl c = toHsl({((v >> 16) & 255) / 255.0, ((v >> 8) & 255) / 255.0, (v & 255) / 255.0});
            const double k = c.s * (1 - std::fabs(2 * c.l - 1));
            x += k * std::cos(c.h * 2 * M_PI);
            y += k * std::sin(c.h * 2 * M_PI);
            all += 1;
        }
    hue = std::fmod(std::atan2(y, x) / (2 * M_PI) + 1, 1.0);
    sat = std::clamp(3.5 * std::hypot(x, y) / std::max(1.0, all), 0.0, 1.0);
}
DmTones dmTones(const App& app) {
    const DashMedia& S = g_dm;
    if (S.look != DmCover || !S.cover) return {app.color("primary_container"), app.color("on_primary_container"), app.color("primary"), app.color("on_primary")};
    const auto tone = [&](double s, double l) { return fromHsl({S.hue, S.sat * s, l}); };
    if (app.cfg.colorMode == "light") return {tone(0.7, 0.87), tone(0.6, 0.14), tone(0.65, 0.33), tone(0.5, 0.97)};
    return {tone(0.5, 0.19), tone(0.5, 0.92), tone(0.7, 0.78), tone(0.7, 0.13)};
}

void dmDropCover() {
    DashMedia& S = g_dm;
    for (cairo_surface_t** s : {&S.cover, &S.disc}) if (*s) { cairo_surface_destroy(*s); *s = nullptr; }
}
void dmSyncCover(App& app) {
    DashMedia& S = g_dm;
    if (S.coverJob.valid()) {
        if (S.coverJob.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
        dmDropCover();
        S.cover = S.coverJob.get();
        if (S.cover) dmHue(S.cover, S.hue, S.sat);
        g_dash.dirty = true;
        return;
    }
    const std::string path = app.musicStatus.empty() ? "" : mediaCoverPath(app), key = path + "\n" + (app.musicArt ? "+" : "") + (g_windowArt ? app.musicTitle : "");  // (musicArt: a file that is written after its name was sent)
    if (key == S.coverKey) return;
    S.coverKey = key;
    if (path.empty()) { dmDropCover(); g_dash.dirty = true; return; }
    S.coverJob = std::async(std::launch::async, [path, px = picturePx(static_cast<int>(kDmArt))] { return loadSquare(path, px); });
}

void dmNoCover(const DashCtx& X, double x, double y, double size, const DmTones& T) {  // what stands for a missing cover
    cairo_rectangle(X.cr, x, y, size, size);
    setSource(X.cr, T.accent);
    cairo_fill(X.cr);
    const int px = static_cast<int>(size * 0.4);
    drawIcon(X.cr, "music-notes", x + (size - px) / 2, y + (size - px) / 2, px, T.onAccent, true);
}
// The record is painted once and then only turned; the light on it stands still.
void dmMakeDisc(const DashCtx& X, const DmTones& T) {
    DashMedia& S = g_dm;
    const int px = picturePx(static_cast<int>(kDmArt));
    const double k = px / kDmArt, r = kDmArt / 2;
    S.disc = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, px, px);
    cairo_t* cr = mkcr(S.disc);
    cairo_scale(cr, k, k);
    const auto ring = [&](double rad) { cairo_new_path(cr); cairo_arc(cr, r, r, rad, 0, 2 * M_PI); };
    ring(r - 0.5);
    cairo_set_source_rgb(cr, 0.07, 0.07, 0.08);
    cairo_fill(cr);
    for (double g = r * 0.56; g < r - 5; g += 3) { ring(g); cairo_set_line_width(cr, 0.8); cairo_set_source_rgba(cr, 1, 1, 1, std::fmod(g, 21) < 3 ? 0.03 : 0.09); cairo_stroke(cr); }
    cairo_save(cr);
    ring(r * 0.52);
    cairo_clip(cr);
    DashCtx D{X.app, cr, X.L, 0, 0};
    const double c = r * 1.04;
    if (S.cover) homeCover(D, S.cover, r - c / 2, r - c / 2, c);
    else { dmNoCover(D, r - c / 2, r - c / 2, c, T); }
    cairo_restore(cr);
    ring(r * 0.52); cairo_set_line_width(cr, 3); cairo_set_source_rgb(cr, 0.07, 0.07, 0.08); cairo_stroke(cr);
    ring(9); cairo_set_source_rgb(cr, 0.07, 0.07, 0.08); cairo_fill(cr);
    ring(4); setSource(cr, T.bg); cairo_fill(cr);
    cairo_destroy(cr);
    if (S.sheen) return;
    S.sheen = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, px, px);
    cr = mkcr(S.sheen);
    cairo_scale(cr, k, k);
    cairo_set_antialias(cr, CAIRO_ANTIALIAS_NONE);  // (the edges of the thin wedges would show)
    for (int i = 0; i < 360; i++) {
        const double a = i * M_PI / 180, v = 0.17 * std::pow(std::fabs(std::cos(a - M_PI / 5)), 18);
        if (v < 0.004) continue;
        cairo_new_path(cr);
        cairo_arc(cr, r, r, r - 2, a, a + M_PI / 180);
        cairo_arc_negative(cr, r, r, r * 0.54, a + M_PI / 180, a);
        cairo_close_path(cr);
        cairo_set_source_rgba(cr, 1, 1, 1, v);
        cairo_fill(cr);
    }
    cairo_destroy(cr);
}
void dmVinyl(const DashCtx& X, const DmTones& T) {
    DashMedia& S = g_dm;
    if (!S.disc) dmMakeDisc(X, T);
    const double cx = kDmLeft / 2 - 12, cy = kDmArtY + kDmArt / 2, r = kDmArt / 2;
    cairo_new_path(X.cr);
    cairo_arc(X.cr, cx, cy + 5, r + 1, 0, 2 * M_PI);
    cairo_set_source_rgba(X.cr, 0, 0, 0, 0.16);
    cairo_fill(X.cr);
    cairo_save(X.cr);
    cairo_translate(X.cr, cx, cy);
    cairo_save(X.cr);
    cairo_rotate(X.cr, S.spin);
    homeCover(X, S.disc, -r, -r, kDmArt);
    cairo_restore(X.cr);
    homeCover(X, S.sheen, -r, -r, kDmArt);
    cairo_restore(X.cr);
    // The arm: beside the record while it rests, on it while it plays, further in the further the song is.
    const MediaPanel& M = X.app.media;
    const double done = M.length > 0 ? mediaPositionNow(M) / M.length : 0, ax = kDmLeft - 30, ay = kDmArtY + 14, len = 178;
    const double a = M_PI / 2 + 0.06 + S.arm * (0.16 + 0.27 * done), ex = ax + len * std::cos(a), ey = ay + len * std::sin(a);
    const Color metal = X.app.color("inverse_surface"), head = X.app.color("tertiary");
    cairo_set_line_cap(X.cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_width(X.cr, 6);
    cairo_move_to(X.cr, ax, ay);
    cairo_line_to(X.cr, ex, ey);
    setSource(X.cr, metal);
    cairo_stroke(X.cr);
    cairo_set_line_width(X.cr, 14);
    cairo_move_to(X.cr, ex, ey);
    cairo_line_to(X.cr, ex + 18 * std::cos(a + 0.35), ey + 18 * std::sin(a + 0.35));
    setSource(X.cr, head);
    cairo_stroke(X.cr);
    cairo_new_path(X.cr);
    cairo_arc(X.cr, ax, ay, 15, 0, 2 * M_PI);
    setSource(X.cr, metal);
    cairo_fill(X.cr);
    cairo_new_path(X.cr);
    cairo_arc(X.cr, ax, ay, 6, 0, 2 * M_PI);
    setSource(X.cr, head);
    cairo_fill(X.cr);
}
void dmCassette(const DashCtx& X) {
    const DashMedia& S = g_dm;
    App& app = X.app;
    const MediaPanel& M = app.media;
    const double done = M.length > 0 ? std::clamp(mediaPositionNow(M) / M.length, 0.0, 1.0) : 0;
    const double w = 296, h = 190, x = (kDmLeft - w) / 2, y = kDmArtY + (kDmArt - h) / 2 - 4;
    const Color shell = app.color("primary"), ink = app.color("on_primary"), label = app.color("secondary_container"), onLabel = app.color("on_secondary_container"), tape = mixColor(app.color("tertiary"), Color{0, 0, 0}, 0.38);
    homeFill(X.cr, x, y + 5, w, h, 26, Color{0, 0, 0}, 0.16);
    homeFill(X.cr, x, y, w, h, 26, shell);
    for (const double sx : {x + 15, x + w - 15}) for (const double sy : {y + 15, y + h - 15}) {
        cairo_new_path(X.cr); cairo_arc(X.cr, sx, sy, 4, 0, 2 * M_PI); setSource(X.cr, ink, 0.35); cairo_fill(X.cr);
    }
    // The label, with a stripe in each accent.
    homeFill(X.cr, x + 28, y + 16, w - 56, 122, 16, label);
    cairo_save(X.cr);
    roundedRect(X.cr, x + 28, y + 16, w - 56, 122, 16);
    cairo_clip(X.cr);
    const char* stripes[3] = {"tertiary", "secondary", "primary"};
    for (int i = 0; i < 3; i++) { cairo_rectangle(X.cr, x + 28, y + 114 + i * 8, w - 56, 8); setSource(X.cr, app.color(stripes[i]), i == 2 ? 0.55 : 1); cairo_fill(X.cr); }
    cairo_restore(X.cr);
    homeText(X, app.musicStatus.empty() ? "" : cleanMusicTitle(app.musicTitle), 13, true, x + 42, y + 33, onLabel, 1, w - 84, 1);
    // The window: the tape winds from the left reel to the right one.
    const double wx = x + 58, wy = y + 50, ww = w - 116, wh = 62, cy = wy + wh / 2, lx = wx + 38, rx = wx + ww - 38;
    homeFill(X.cr, wx, wy, ww, wh, wh / 2, app.color("surface_container_highest"));
    const auto wound = [](double part) { return std::sqrt(18.0 * 18 + part * (40.0 * 40 - 18 * 18)); };
    cairo_save(X.cr);
    roundedRect(X.cr, wx, wy, ww, wh, wh / 2);
    cairo_clip(X.cr);
    for (const auto& [cx, r] : {std::pair{lx, wound(1 - done)}, std::pair{rx, wound(done)}}) {
        cairo_new_path(X.cr); cairo_arc(X.cr, cx, cy, r, 0, 2 * M_PI); setSource(X.cr, tape); cairo_fill(X.cr);
        for (double g = 22; g < r - 1; g += 4) { cairo_new_path(X.cr); cairo_arc(X.cr, cx, cy, g, 0, 2 * M_PI); cairo_set_line_width(X.cr, 0.8); cairo_set_source_rgba(X.cr, 1, 1, 1, 0.1); cairo_stroke(X.cr); }
    }
    cairo_restore(X.cr);
    for (const auto& [cx, r] : {std::pair{lx, wound(1 - done)}, std::pair{rx, wound(done)}}) {
        cairo_save(X.cr);
        cairo_translate(X.cr, cx, cy);
        cairo_rotate(X.cr, -S.spin * 30 / r);  // (a full reel turns slower)
        shapePath(X.cr, "Cookie6Sided", -17, -17, 34);
        setSource(X.cr, app.color("primary_container"));
        cairo_fill(X.cr);
        for (int i = 0; i < 6; i++) {
            cairo_rotate(X.cr, M_PI / 3);
            homeFill(X.cr, -1.8, 5.5, 3.6, 6, 1.8, app.color("on_primary_container"));
        }
        cairo_restore(X.cr);
    }
    // The foot with its holes.
    cairo_new_path(X.cr);
    cairo_move_to(X.cr, x + 62, y + h);
    cairo_line_to(X.cr, x + 74, y + h - 38);
    cairo_line_to(X.cr, x + w - 74, y + h - 38);
    cairo_line_to(X.cr, x + w - 62, y + h);
    cairo_close_path(X.cr);
    setSource(X.cr, ink, 0.16);
    cairo_fill(X.cr);
    for (const double hx : {-52.0, -20.0, 20.0, 52.0}) { cairo_new_path(X.cr); cairo_arc(X.cr, x + w / 2 + hx, y + h - (std::fabs(hx) > 30 ? 14 : 20), 5, 0, 2 * M_PI); setSource(X.cr, app.color("primary_container")); cairo_fill(X.cr); }
}
void dmCover(const DashCtx& X, const DmTones& T) {
    const DashMedia& S = g_dm;
    const double d = kDmArt * (0.9 + 0.1 * S.grow), x = (kDmLeft - d) / 2, y = kDmArtY + (kDmArt - d) / 2;
    homeFill(X.cr, x, y + 6, d, d, 36, Color{0, 0, 0}, 0.16);
    cairo_save(X.cr);
    roundedRect(X.cr, x, y, d, d, 36);
    cairo_clip(X.cr);
    if (S.cover) homeCover(X, S.cover, x, y, d); else dmNoCover(X, x, y, d, T);
    cairo_restore(X.cr);
}

// The lyrics: the line that is sung is in the middle and bold; a click on a line goes there.
void dmLyrics(DashCtx& X, double y, double h, const Color& accent) {
    DashMedia& S = g_dm;
    App& app = X.app;
    if (S.lines.empty()) {
        const bool wait = S.lyrics == "loading";
        drawIcon(X.cr, wait ? "music-library" : "soundwave", kDmX, y + h / 2 - 11, 22, app.color("on_surface_variant"));
        homeText(X, i18n::tr(wait ? "Looking for the lyrics…" : "No synced lyrics for this track"), 14, false, kDmX + 34, y + h / 2, app.color("on_surface_variant"), 1, kDmRight - 34);
        return;
    }
    const int n = static_cast<int>(S.lines.size());
    pango_layout_set_wrap(X.L, PANGO_WRAP_WORD_CHAR);
    pango_layout_set_width(X.L, static_cast<int>((kDmRight - 8) * PANGO_SCALE));
    if (S.top.size() != S.lines.size()) {
        S.top.clear(); S.high.clear();
        double at = 0;
        for (const LyricLine& l : S.lines) {
            clkTextWidth(X.L, l.text.empty() ? "♪" : l.text, 18, true);
            int tw = 0, th = 0;
            pango_layout_get_pixel_size(X.L, &tw, &th);
            S.top.push_back(at); S.high.push_back(th);
            at += th + 10;
        }
    }
    const int f0 = std::clamp(static_cast<int>(S.line), 0, n - 1), f1 = std::min(f0 + 1, n - 1);
    const auto mid = [&](int i) { return S.top[static_cast<size_t>(i)] + S.high[static_cast<size_t>(i)] / 2; };
    const double here = mid(f0) + (mid(f1) - mid(f0)) * (S.line - f0), centre = y + h / 2;
    cairo_save(X.cr);
    cairo_rectangle(X.cr, kDmX - 4, y, kDmRight + 4, h);
    cairo_clip(X.cr);
    for (int i = 0; i < n; i++) {
        const double cy = centre + mid(i) - here, th = S.high[static_cast<size_t>(i)];
        if (cy + th / 2 < y) continue;
        if (cy - th / 2 > y + h) break;
        const double near = std::clamp(1 - std::fabs(i - S.line), 0.0, 1.0), edge = std::clamp((h / 2 - std::fabs(cy - centre)) / 30, 0.0, 1.0);
        const int id = DmLine + i;
        const double t0 = std::max(y, cy - th / 2 - 5), t1 = std::min(y + h, cy + th / 2 + 5);
        if (app.media.length > 0) X.hit(id, kDmX, t0, kDmRight, t1 - t0);
        const Color c = mixColor(accent, app.color("on_surface"), near);
        clkText(X.cr, X.L, S.lines[static_cast<size_t>(i)].text.empty() ? "♪" : S.lines[static_cast<size_t>(i)].text, 18, true, kDmX, cy, c, (X.hot(id) ? 0.85 : 0.34 + 0.66 * near) * edge);
    }
    cairo_restore(X.cr);
    pango_layout_set_width(X.L, -1);
}
void dmSeekBar(DashCtx& X, double y, const DmTones& T) {
    const DashMedia& S = g_dm;
    const MediaPanel& M = X.app.media;
    const double pos = mediaPositionNow(M), f = M.length > 0 ? std::clamp(pos / M.length, 0.0, 1.0) : 0, w = kDmRight, hx = kDmX + 3 + f * (w - 6);
    const bool held = g_dash.dragId == DmSeek, hot = held || X.hot(DmSeek);
    setSource(X.cr, T.accent, 0.24);
    if (hx + 10 < kDmX + w) wavyLine(X.cr, hx + 8, kDmX + w, y, 6, 0, 1, w, 0);
    setSource(X.cr, T.accent);
    if (M.length > 0) {
        if (hx - 8 > kDmX + 6) wavyLine(X.cr, kDmX, hx - 8, y, 6, held ? 0 : 0.6 * S.wave, w / 34, w, -S.phase);
        homeFill(X.cr, hx - 2.5, y - (hot ? 14 : 11), 5, hot ? 28 : 22, 2.5, T.accent);
        homeFill(X.cr, kDmX + w - 7, y - 2, 4, 4, 2, T.accent);
        X.hit(DmSeek, kDmX - 4, y - 16, w + 8, 32);
    }
    X.text(friendlyTime(pos), 12, held, kDmX, y + 24, "on_surface_variant");
    if (M.length > 0) X.text(friendlyTime(M.length), 12, false, kDmX, y + 24, "on_surface_variant", 1, w, 2);
}
std::string dmPlayerName(const std::string& instance) {
    std::string s = instance == "plasma-browser-integration" ? "Browser" : instance.substr(0, instance.find('.'));
    if (!s.empty()) s[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(s[0])));
    return s;
}

void dmEmpty(DashCtx& X) {
    App& app = X.app;
    X.card(0, 0, kDmW, kDmH, "surface_container");
    const double cx = kDmW / 2;
    const struct { const char *shape, *role, *icon; double x, y, size; int px; } bits[3] = {
        {"Cookie12Sided", "secondary_container", "cassette", cx - 196, 88, 96, 40}, {"SoftBurst", "tertiary_container", "headphones-round", cx + 100, 96, 96, 40}, {"Cookie9Sided", "primary", "music-notes", cx - 80, 44, 160, 72}};
    for (const auto& b : bits) {
        const std::string role = b.role;
        shapePath(X.cr, b.shape, b.x, b.y, b.size);
        setSource(X.cr, app.color(b.role));
        cairo_fill(X.cr);
        drawIcon(X.cr, b.icon, b.x + (b.size - b.px) / 2, b.y + (b.size - b.px) / 2, b.px, app.color(("on_" + role).c_str()), true);
    }
    X.text(i18n::tr("Nothing playing"), 28, true, 0, 250, "on_surface", 1, kDmW, 1);
    X.text(i18n::tr("Play something and it shows up here"), 15, false, 0, 286, "on_surface_variant", 1, kDmW, 1);
    const std::string label = i18n::tr("Open Player");
    const double w = clkTextWidth(X.L, label, 14, true) + 68;
    homeButton(X, DmPlay, "", cx - w / 2, 316, w, 44, 1, app.color("primary"), app.color("on_primary"));
    drawIcon(X.cr, "play", cx - w / 2 + 20, 328, 20, app.color("on_primary"), true);
    X.text(label, 14, true, cx - w / 2 + 48, 338, "on_primary");
}
void dashMediaPaint(DashCtx& X) {
    App& app = X.app;
    DashMedia& S = g_dm;
    if (app.musicStatus.empty()) { dmEmpty(X); return; }
    const auto now = std::chrono::steady_clock::now();
    const MediaPanel& M = app.media;
    const bool playing = app.musicStatus == "Playing", live = playing && g_animEnabled;
    const double dt = std::min(0.1, std::chrono::duration<double>(now - S.last).count());
    S.last = now;
    S.moving = live;
    const auto glide = [&](double& v, double to, double speed, double close) {
        v += (to - v) * (g_animEnabled ? 1 - std::exp(-dt * speed) : 1);
        if (std::fabs(to - v) < close) v = to; else S.moving = true;
    };
    glide(S.speed, live ? 1 : 0, 3, 0.01);
    glide(S.wave, playing ? 1 : 0, 7, 0.01);
    glide(S.arm, playing ? 1 : 0, 6, 0.004);
    glide(S.grow, playing ? 1 : 0, 9, 0.004);
    S.spin = std::fmod(S.spin + dt * S.speed * 0.9, 60 * M_PI);
    S.phase = std::fmod(S.phase + dt * S.speed * 4, 2 * M_PI);
    const auto& pts = M.points;
    for (int i = 0; i < kDmBars; i++) {
        const double to = !playing || pts.empty() ? 0 : std::clamp(pts[static_cast<size_t>(i) * pts.size() / kDmBars] / 1000.0, 0.0, 1.0);
        glide(S.bars[i], to, to > S.bars[i] ? 26 : 9, 0.01);
    }
    if (!S.lines.empty()) {
        const double at = mediaPositionNow(M) + 0.15;
        int line = 0;
        while (line + 1 < static_cast<int>(S.lines.size()) && S.lines[static_cast<size_t>(line) + 1].time <= at) line++;
        if (std::fabs(line - S.line) > 6) S.line = line;  // (a jump in the song: no ride through all the lines)
        glide(S.line, line, 9, 0.004);
    }

    const DmTones T = dmTones(app);
    homeFill(X.cr, 0, 0, kDmLeft, kDmH, 28, T.bg);
    double x = 12;
    for (int i = 0; i < 3; i++) {  // the three looks: the one in use says its name
        const bool on = S.look == i;
        const std::string name = i18n::tr(kDmLooks[i].name);
        const double w = on ? clkTextWidth(X.L, name, 13, true) + 52 : 44;
        homeButton(X, DmLook + i, "", x, 12, w, 34, 1, on ? T.accent : mixColor(T.bg, T.ink, 0.88), on ? T.onAccent : T.ink, on ? 17 : 11);
        drawIcon(X.cr, kDmLooks[i].icon, x + (on ? 14 : 13), 20, 18, on ? T.onAccent : T.ink, on);
        if (on) clkText(X.cr, X.L, name, 13, true, x + 38, 29, T.onAccent);
        x += w + 4;
    }
    if (S.look == DmVinyl) dmVinyl(X, T); else if (S.look == DmCassette) dmCassette(X); else dmCover(X, T);
    const double bw = (kDmLeft - 48) / kDmBars;
    for (int i = 0; i < kDmBars; i++) {
        const double h = 5 + S.bars[i] * 39;
        homeFill(X.cr, 24 + i * bw + 1.5, kDmH - 14 - h, bw - 3, h, 9, T.accent, 0.35 + 0.65 * S.bars[i]);
    }

    const auto names = app.musicPick.names();
    const std::string clear = i18n::tr("Clear");
    const double cw = clkTextWidth(X.L, clear, 13, true) + 44, cx = kDmX + kDmRight - cw;
    homeButton(X, DmClear, "", cx, 0, cw, 32, 1, homeSoft(app), app.color("on_surface"), 11);
    drawIcon(X.cr, "close", cx + 12, 8, 16, app.color("on_surface_variant"));
    X.text(clear, 13, true, cx + 32, 16, "on_surface");
    x = kDmX;
    const double across = kDmRight - cw - 12, room = names.size() > 1 ? (across - (std::min<size_t>(names.size(), 4) - 1) * 6.0) / std::min<size_t>(names.size(), 4) : across;
    for (size_t i = 0; i < std::min<size_t>(std::max<size_t>(names.size(), 1), 4); i++) {  // (four fit)
        const std::string& id = names.empty() ? app.musicPlayer : names[i];
        const bool on = id == app.musicPlayer;
        const std::string name = dmPlayerName(id);
        const double w = std::min(room, clkTextWidth(X.L, name, 13, true) + 50.0);
        if (names.size() > 1) homeButton(X, DmPlayer + static_cast<int>(i), "", x, 0, w, 32, 1, on ? T.accent : homeSoft(app), on ? T.onAccent : app.color("on_surface"), on ? 16 : 11);
        const Color ink = names.size() < 2 ? app.color("on_surface_variant") : on ? T.onAccent : app.color("on_surface");
        drawIcon(X.cr, id.find("instance") != std::string::npos || id == "plasma-browser-integration" ? "global" : "music-library", x + (names.size() > 1 ? 14 : 0), 7, 18, ink, on);
        homeText(X, name, 13, true, x + (names.size() > 1 ? 38 : 26), 16, ink, 1, w - 46);
        x += w + 6;
    }
    homeText(X, cleanMusicTitle(app.musicTitle), 26, true, kDmX, 58, app.color("on_surface"), 1, kDmRight);
    homeText(X, app.musicArtist, 16, false, kDmX, 88, app.color("on_surface_variant"), 1, kDmRight);
    const double low = S.hasVolume ? 0 : 32;  // (no volume of its own: the rest has that room)
    dmLyrics(X, 112, 120 + low, T.accent);
    dmSeekBar(X, 256 + low, T);

    const bool shuffle = S.modes.shuffle.has_value(), loop = !S.modes.loop.empty();
    const double y = 296 + low, h = 52, side = 48, step = 60, play = 124;
    double tx = kDmX + (kDmRight - (play + 2 * step + 16 + (shuffle ? side + 8 : 0) + (loop ? side + 8 : 0))) / 2;
    const Color soft = homeSoft(app), ink = app.color("on_surface");
    const auto mode = [&](int id, const char* icon, bool on) {
        homeButton(X, id, icon, tx, y + 2, side, side, 22, on ? T.bg : soft, on ? T.ink : app.color("on_surface_variant"), on ? 16 : 24);
        tx += side + 8;
    };
    if (shuffle) mode(DmShuffle, "shuffle", *S.modes.shuffle);
    homeButton(X, DmPrev, "skip-previous", tx, y, step, h, 24, soft, ink);
    homeButton(X, DmPlay, playing ? "pause" : "play", tx + step + 8, y, play, h, 28, T.accent, T.onAccent, playing ? 18 : 26);
    homeButton(X, DmNext, "skip-next", tx + step + play + 16, y, step, h, 24, soft, ink);
    tx += 2 * step + play + 24;
    if (loop) mode(DmLoop, S.modes.loop == "Track" ? "repeat-one" : "repeat", S.modes.loop != "None");
    if (S.hasVolume) {
        const double vy = 360, vx = kDmX + 36, vw = kDmRight - 36 - 48, vh = vx + 2 + M.volume * (vw - 4);
        drawIcon(X.cr, M.volume <= 0 ? "volume-cross" : "volume-loud", kDmX + 2, vy + 5, 20, app.color("on_surface_variant"), true);
        homeFill(X.cr, vx, vy + 7, vh - vx - 5, 16, 8, T.accent);
        homeFill(X.cr, vh + 5, vy + 7, vx + vw - vh - 5, 16, 8, T.accent, 0.24);
        homeFill(X.cr, vh - 2, vy, 4, 30, 2, T.accent);
        X.hit(DmVol, vx - 4, vy - 1, vw + 8, 32);
        X.text(std::to_string(static_cast<int>(std::lround(M.volume * 100))) + "%", 12, true, kDmX, vy + 15, "on_surface_variant", 1, kDmRight, 2);
    }
    const int poll = S.moving ? 33 : 100;
    if (poll < g_dash.pollMs) g_dash.nextAt = {};
    g_dash.pollMs = poll;
}
void dmSend(App& app, const char* verb, double value, bool done) {
    const auto now = std::chrono::steady_clock::now();
    if (!done && now - g_dm.sent < std::chrono::milliseconds(150)) return;
    g_dm.sent = now;
    g_dm.nextPoll = now + std::chrono::milliseconds(500);
    char b[32];
    std::snprintf(b, sizeof b, "%.2f", value);
    mediaSend(app, {verb, b});
}
void dmSeekTo(App& app, double seconds, bool done) {
    app.media.position = std::clamp(seconds, 0.0, app.media.length);
    app.media.polledAt = std::chrono::steady_clock::now();
    dmSend(app, "position", app.media.position, done);
}
void dashMediaClick(App& app, int id, double, double, uint32_t button) {
    DashMedia& S = g_dm;
    if (button != 0x110) return;
    if (app.musicStatus.empty()) { if (id == DmPlay) { retractIslandCard(app); togglePlay3r(""); } return; }
    if (id == DmPrev) mediaSend(app, {"previous"});
    else if (id == DmNext) mediaSend(app, {"next"});
    else if (id == DmPlay) dashPlayPause(app);
    else if (id == DmClear) mediaClear(app);
    else if (id == DmShuffle && S.modes.shuffle) { S.modes.shuffle = !*S.modes.shuffle; mediaSend(app, {"shuffle", *S.modes.shuffle ? "on" : "off"}); }
    else if (id == DmLoop) { S.modes.loop = S.modes.loop == "None" ? "Playlist" : S.modes.loop == "Playlist" ? "Track" : "None"; mediaSend(app, {"loop", S.modes.loop.c_str()}); }
    else if (id >= DmLine) { if (const size_t i = static_cast<size_t>(id - DmLine); i < S.lines.size()) dmSeekTo(app, S.lines[i].time, true); }
    else if (id >= DmPlayer) {
        const auto names = app.musicPick.names();
        if (const size_t i = static_cast<size_t>(id - DmPlayer); i < names.size() && parseMusicLine(app, app.musicPick.choose(names[i], std::chrono::steady_clock::now()))) { syncCava(app); drawAll(app); }
    } else if (id >= DmLook) {
        S.look = id - DmLook;
        std::error_code ec;
        std::filesystem::create_directories(stateDir(), ec);
        std::ofstream(dmFile(), std::ios::trunc) << kDmLooks[S.look].id << '\n';
    }
    if (id >= DmPrev && id <= DmLoop && id != DmPlay) S.nextPoll = std::chrono::steady_clock::now() + std::chrono::milliseconds(400);
}
void dashMediaDrag(App& app, int id, double x, double, bool done) {
    MediaPanel& M = app.media;
    if (id == DmSeek && M.length > 0) {
        M.drag = done ? 0 : 1;
        dmSeekTo(app, std::clamp((x - kDmX - 3) / (kDmRight - 6), 0.0, 1.0) * M.length, done);
    } else if (id == DmVol) {
        M.drag = done ? 0 : 2;
        M.volume = std::clamp((x - kDmX - 38) / (kDmRight - 88), 0.0, 1.0);
        dmSend(app, "volume", M.volume, done);
    }
}
bool dashMediaScroll(App& app, int id, int dir) {
    if (id != DmVol) return false;
    app.media.volume = std::clamp(app.media.volume - dir * 0.05, 0.0, 1.0);
    dmSend(app, "volume", app.media.volume, true);
    return true;
}
bool dashMediaKey(App& app, uint32_t key) {
    if (key != KEY_SPACE || app.musicStatus.empty()) return false;
    dashPlayPause(app);
    return true;
}
bool dashMediaTick(App& app) {
    DashMedia& S = g_dm;
    if (app.musicStatus.empty()) { g_dash.pollMs = 100; return false; }
    dashPlayerPoll(app, 1000);
    dmSyncCover(app);
    if (S.disc && S.coverJob.valid() == false && S.look != DmVinyl) { cairo_surface_destroy(S.disc); S.disc = nullptr; }
    if (!app.media.status.empty() && !app.musicTitle.empty()) lyricsSvcEnsure(app.musicTitle, app.musicArtist, app.media.length, app.cfg.lyricsProvider);  // (after the first answer: it has the length)
    if (lyricsSvcVersion() != S.lyricsSeen) {
        lyricsSvcGet(S.lines, S.lyrics, &S.lyricsSeen);
        S.top.clear();
        S.line = 0;
        g_dash.dirty = true;
    }
    return S.moving;
}
void dashMediaShow(App& app, bool on) {
    DashMedia& S = g_dm;
    syncCava(app);  // (it runs while this tab shows and something plays: vizWanted)
    app.media.drag = 0;
    if (!on) {
        dmDropCover();
        if (S.sheen) { cairo_surface_destroy(S.sheen); S.sheen = nullptr; }
        S.coverKey.clear();
        return;
    }
    S.nextPoll = {};
    if (S.look >= 0) return;
    S.look = DmVinyl;
    std::string saved;
    std::ifstream(dmFile()) >> saved;
    for (int i = 0; i < 3; i++) if (saved == kDmLooks[i].id) S.look = i;
}
const DashTab kDashMedia{"media", "music-note", "Media", kDmW, kDmH, dashMediaPaint, dashMediaClick, dashMediaDrag, dashMediaScroll, dashMediaKey, dashMediaTick, dashMediaShow};
