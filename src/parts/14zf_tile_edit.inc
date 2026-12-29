// Editing the tiles of the collage on the desktop itself (desktop menu > Wallpaper & style > Edit tiles, or `end4pC "collage edit"`): a clear
// surface over the wallpaper, under the windows, with buttons on every tile. A picture is moved by dragging it and zoomed with the wheel; what is
// moved is drawn here and only sent when it is let go. The desktop widgets are away meanwhile (deskHidden).
constexpr double kTeBtn = 36, kTeGap = 6, kTePad = 6, kTeBarH = 44;
enum TeButton { TeBody = 0, TePicture, TeRandom, TeAgain, TeStar, TeReset, TeFit };  // of tile i: i * 10 + one of these
constexpr int kTeShuffle = 10000000, kTeLayouts = kTeShuffle + 1, kTeDone = kTeShuffle + 2, kTeNothing = kTeShuffle + 3;  // (tile ids go up to 999999)

Bar* tileEditBar(App& app) {
    for (auto& b : app.bars) if (b->connector == g_te.connector) return b.get();
    return nullptr;
}
std::vector<CollageTile> tileEditTiles(App& app, Bar& bar) {
    std::vector<CollageTile> tiles = collageTiles(withBarInsets(collageForOutput(app, bar.connector), bar, app), g_te.w, g_te.h);
    for (CollageTile& t : tiles) if (t.id == g_te.moving) { t.fx = g_te.fx; t.fy = g_te.fy; t.zoom = g_te.zoom; }
    return tiles;
}
CollageImage tileEditImage(App& app, Bar& bar, const CollageTile& t) {
    const double ds = std::max(1.0, bar.wpScale.factor());  // (the size paintCollage has it in)
    const int pw = hidpi::bufferExtent(static_cast<int>(bar.wpW), ds), ph = hidpi::bufferExtent(static_cast<int>(bar.wpH), ds);
    const CollageImage own = lookupCollageImage(t.img, pw, ph, false).image;
    return own ? own : lookupCollageImage(wallpaperForOutput(app, bar.connector), pw, ph, false).image;
}

void drawTileEdit(App& app);
void onTileEditFrame(void* d, wl_callback* cb, uint32_t) {
    wl_callback_destroy(cb);
    g_te.frame = nullptr;
    if (g_te.dirty) drawTileEdit(*static_cast<App*>(d));
}
const wl_callback_listener kTileEditFrame = {onTileEditFrame};
void tileEditTouch(App& app) {
    g_te.dirty = true;
    if (!g_te.frame) drawTileEdit(app);
}

void drawTileEdit(App& app) {
    TileEdit& S = g_te;
    Bar* bar = tileEditBar(app);
    if (!S.surface || !S.configured || !bar) return;
    S.dirty = false;
    hidpi::Frame hf;
    if (!hidpi::begin(hf, S.w, S.h, S.scale.factor(), "end4pC-tiles")) return;
    cairo_t* cr = mkcr(hf.surface);
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    cairo_set_source_rgba(cr, 0, 0, 0, 0);
    cairo_paint(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
    PangoLayout* L = pango_cairo_create_layout(cr);
    const CollageSpec spec = collageForOutput(app, S.connector);
    const std::vector<CollageTile> tiles = tileEditTiles(app, *bar);
    const bool shared = collageShared(app, S.connector);
    const Color primary = app.color("primary"), onPrimary = app.color("on_primary"), ink = app.color("on_surface"), back = app.color("surface_container_high");
    const char* tip = nullptr;
    Rect tipAt;
    S.hits.clear();
    const bool primaryKnown = std::any_of(tiles.begin(), tiles.end(), [&](const CollageTile& t) { return t.id == spec.primary; });
    for (size_t i = 0; i < tiles.size(); i++) {
        const CollageTile& t = tiles[i];
        const CollageRect& r = t.rect;
        const int base = t.id * 10;
        if (t.id == S.moving) if (const CollageImage img = tileEditImage(app, *bar, t)) paintCollageTile(cr, t, spec.radius, img.get());
        S.hits.push_back({base + TeBody, Rect{r.x, r.y, r.w, r.h}});
        const bool hot = S.hover / 10 == t.id && S.hover < kTeShuffle;
        collageRoundRectPath(cr, {r.x + 1.5, r.y + 1.5, r.w - 3, r.h - 3}, std::min({double(spec.radius), r.w / 2, r.h / 2}));
        setSource(cr, primary, hot ? 1.0 : 0.45);
        cairo_set_line_width(cr, 3);
        cairo_stroke(cr);

        struct B { int id; const char* icon; const char* tip; bool on, off = false; };  // (off: nothing to do now, but it keeps its place so the others do not move)
        std::vector<B> row = {{TePicture, "gallery-edit", "Choose the picture", false}};
        row.push_back({TeFit, "minimize-square-minimalistic", t.fit ? "The whole picture is shown: click to fill the tile" : "The picture fills the tile: click to show all of it", t.fit});
        if (shared) {
            row.push_back({TeRandom, "shuffle", t.random ? "Random at every shuffle: on" : "Random at every shuffle: off", t.random});
            row.push_back({TeAgain, "refresh", "Another random picture now", false, !t.random});
        }
        const bool star = t.id == spec.primary || (!primaryKnown && i == 0);
        row.push_back({TeStar, "star", star ? "Its picture is the blurred backdrop" : "Use as the blurred backdrop", star});
        row.push_back({TeReset, "close-circle", "Back to the main wallpaper", false, t.img.empty()});
        const double n = static_cast<double>(row.size());
        const double b = std::clamp((r.w - 16 - 2 * kTePad + kTeGap) / n - kTeGap, 20.0, kTeBtn), w = n * (b + kTeGap) - kTeGap + 2 * kTePad;
        double x = r.x + (r.w - w) / 2;
        const double y = r.y + std::min(12.0, std::max(2.0, (r.h - b - 2 * kTePad) / 2));
        roundedRect(cr, x, y, w, b + 2 * kTePad, b / 2 + kTePad);
        setSource(cr, back, 0.92);
        cairo_fill(cr);
        x += kTePad;
        for (const B& k : row) {
            const Rect box{x, y + kTePad, b, b};
            const bool over = S.hover == base + k.id && !k.off;
            S.hits.push_back({k.off ? kTeNothing : base + k.id, box});
            if (k.on || over) {
                roundedRect(cr, box.x, box.y, b, b, b / 2);
                setSource(cr, k.on ? primary : ink, k.on ? 1.0 : 0.1);
                cairo_fill(cr);
            }
            const double is = b * 0.55;
            drawIcon(cr, k.icon, box.x + (b - is) / 2, box.y + (b - is) / 2, is, k.off ? app.color("outline_variant") : k.on ? onPrimary : ink, k.on);
            if (over) { tip = k.tip; tipAt = box; }
            x += b + kTeGap;
        }
    }
    {   // the bar at the bottom
        struct B { int id; const char* text; bool filled, off = false; };
        std::vector<B> row;
        if (shared) row.push_back({kTeShuffle, "Shuffle", false});
        row.push_back({kTeLayouts, "Layouts", false});
        row.push_back({kTeDone, "Done", true});
        const char* hint = "Drag a picture to move it, scroll to zoom";
        const double hw = clkTextWidth(L, i18n::tr(hint), 14, false);
        double w = hw + 40;
        for (const B& k : row) w += clkTextWidth(L, i18n::tr(k.text), 14, true) + 32 + kTeGap;
        double x = (S.w - w) / 2;
        const double y = S.h - kTeBarH - 56;
        roundedRect(cr, x, y, w, kTeBarH, kTeBarH / 2);
        setSource(cr, back, 0.96);
        cairo_fill(cr);
        clkText(cr, L, i18n::tr(hint), 14, false, x + 20, y + kTeBarH / 2, app.color("on_surface_variant"));
        x += hw + 34;
        for (const B& k : row) {
            const double tw = clkTextWidth(L, i18n::tr(k.text), 14, true);
            const Rect box{x, y + 5, tw + 32, kTeBarH - 10};
            S.hits.push_back({k.off ? kTeNothing : k.id, box});
            roundedRect(cr, box.x, box.y, box.w, box.h, box.h / 2);
            if (k.filled) setSource(cr, primary, S.hover == k.id ? 1.0 : 0.92);
            else setSource(cr, ink, S.hover == k.id ? 0.16 : 0.08);
            cairo_fill(cr);
            clkText(cr, L, i18n::tr(k.text), 14, true, box.x + 16, y + kTeBarH / 2, k.off ? app.color("outline") : k.filled ? onPrimary : ink);
            x += box.w + kTeGap;
        }
    }
    g_object_unref(L);
    if (tip) bubbleShow(S.bubble, std::to_string(S.hover), i18n::tr(tip), tipAt.x, tipAt.y, tipAt.w, tipAt.h, S.w, S.h);
    else bubbleHide(S.bubble);
    const Color tb = app.color("inverse_surface"), tf = app.color("inverse_on_surface");
    S.dirty = bubbleDraw(cr, S.bubble, {tb.r, tb.g, tb.b}, {tf.r, tf.g, tf.b});
    cairo_destroy(cr);
    wl_buffer* buffer = hidpi::buffer(hf, app.shm);
    if (!buffer) return;
    wl_buffer_add_listener(buffer, &kConfirmBuffer, nullptr);
    if (!S.frame) {
        S.frame = wl_surface_frame(S.surface);
        wl_callback_add_listener(S.frame, &kTileEditFrame, &app);
    }
    hidpi::present(S.surface, buffer, hf, S.scale);
}

// Sends the moved or zoomed picture; the wallpaper is drawn with it at once (collageOnlyMoved), so the copy drawn here can go.
void tileEditSend(App& app) {
    if (!g_te.moving || g_te.drag) return;
    const int id = g_te.moving;
    const double fx = g_te.fx, fy = g_te.fy, zoom = g_te.zoom;
    g_te.zoomAt = {};
    editCollageTile(app, g_te.connector, id, [&](CollageNode& n) { n.fx = fx; n.fy = fy; n.zoom = zoom; });
    g_te.moving = 0;
    if (g_te.surface) tileEditTouch(app);
}
void tileEditTick(App& app, std::chrono::steady_clock::time_point now, int& timeoutMs) {
    if (!g_te.surface || !g_te.zoomAt.time_since_epoch().count()) return;
    const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(g_te.zoomAt + std::chrono::milliseconds(400) - now).count();
    if (left <= 0) tileEditSend(app);
    else timeoutMs = std::min(timeoutMs < 0 ? static_cast<int>(left) : timeoutMs, static_cast<int>(left));
}

void closeTileEdit(App& app) {
    TileEdit& S = g_te;
    if (!S.surface) return;
    S.drag = false;
    tileEditSend(app);
    if (S.frame) wl_callback_destroy(S.frame);
    if (S.layer) zwlr_layer_surface_v1_destroy(S.layer);
    hidpi::detach(S.scale);
    wl_surface_destroy(S.surface);
    S = TileEdit{};
    deskSync(app);  // (the widgets come back)
    updateCursor(app);
}
// The collage changed (a shuffle, Settings): the buttons follow it.
void tileEditChanged(App& app) {
    if (!g_te.surface) return;
    if (!collageForOutput(app, g_te.connector).on || !tileEditBar(app)) closeTileEdit(app);
    else tileEditTouch(app);
}

void onTileEditConfigure(void* d, zwlr_layer_surface_v1* layer, uint32_t serial, uint32_t w, uint32_t h) {
    zwlr_layer_surface_v1_ack_configure(layer, serial);
    g_te.w = static_cast<int>(w);
    g_te.h = static_cast<int>(h);
    g_te.configured = true;
    drawTileEdit(*static_cast<App*>(d));
}
void onTileEditClosed(void* d, zwlr_layer_surface_v1*) { closeTileEdit(*static_cast<App*>(d)); }
const zwlr_layer_surface_v1_listener kTileEditListener = {onTileEditConfigure, onTileEditClosed};

void openTileEdit(App& app, const std::string& connector) {
    TileEdit& S = g_te;
    if (S.surface || !app.compositor || !app.layerShell || !app.shm) return;
    Bar* bar = nullptr;
    for (auto& b : app.bars) if (b->connector == connector) bar = b.get();
    if (!bar) bar = mainBar(app);
    if (!bar) return;
    if (!collageForOutput(app, bar->connector).on) {
        if (!collageShared(app, bar->connector)) monitorCollageCommand(app, bar->connector + " collage 1");
        else collageCommand(app, "on");
    }
    S.connector = bar->connector;
    S.surface = wl_compositor_create_surface(app.compositor);
    deskSync(app);  // (the widgets go)
    attachScale(app, S.scale, S.surface, [&app] { drawTileEdit(app); });
    S.layer = zwlr_layer_shell_v1_get_layer_surface(app.layerShell, S.surface, bar->output, ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM, "end4pC-tiles");
    zwlr_layer_surface_v1_set_anchor(S.layer, ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP | ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM | ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT | ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
    zwlr_layer_surface_v1_set_exclusive_zone(S.layer, -1);
    zwlr_layer_surface_v1_set_keyboard_interactivity(S.layer, ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_ON_DEMAND);
    zwlr_layer_surface_v1_add_listener(S.layer, &kTileEditListener, &app);
    wl_surface_commit(S.surface);
}

// The tile starts to move or zoom from where it is now.
bool tileEditGrab(App& app, int id) {
    TileEdit& S = g_te;
    if (S.moving == id) return true;
    tileEditSend(app);
    Bar* bar = tileEditBar(app);
    if (!bar) return false;
    for (const CollageTile& t : tileEditTiles(app, *bar)) {
        if (t.id != id) continue;
        S.moving = id;
        S.fx = t.fx; S.fy = t.fy; S.zoom = t.zoom;
        return true;
    }
    return false;
}

void tileEditMotion(App& app) {
    TileEdit& S = g_te;
    if (S.drag) {
        Bar* bar = tileEditBar(app);
        if (bar) for (const CollageTile& t : tileEditTiles(app, *bar)) {
            const CollageImage img = t.id == S.moving ? tileEditImage(app, *bar, t) : nullptr;
            if (!img) continue;
            const double iw = cairo_image_surface_get_width(img.get()), ih = cairo_image_surface_get_height(img.get()), kx = t.rect.w / iw, ky = t.rect.h / ih;
            const double k = (t.fit ? std::min(kx, ky) : std::max(kx, ky)) * S.zoom;
            const double overX = iw * k - t.rect.w, overY = ih * k - t.rect.h;
            if (std::fabs(overX) > 1) S.fx = std::clamp(S.fx - (app.pointerX - S.lastX) / overX, 0.0, 1.0);
            if (std::fabs(overY) > 1) S.fy = std::clamp(S.fy - (app.pointerY - S.lastY) / overY, 0.0, 1.0);
        }
        S.lastX = app.pointerX;
        S.lastY = app.pointerY;
        tileEditTouch(app);
        return;
    }
    int hover = -1;
    for (const auto& [id, r] : S.hits) if (r.contains(app.pointerX, app.pointerY)) hover = id;  // (the buttons come after the tile they are on)
    if (hover == S.hover) return;
    S.hover = hover;
    updateCursor(app);
    tileEditTouch(app);
}

void tileEditButton(App& app, uint32_t button, bool pressed) {
    TileEdit& S = g_te;
    if (button != 0x110 || app.sel.previewing) return;
    if (!pressed) {
        if (!S.drag) return;
        S.drag = false;
        tileEditSend(app);
        updateCursor(app);
        tileEditMotion(app);
        return;
    }
    const int hit = S.hover;
    if (hit < 0 || hit == kTeNothing) return;
    if (hit < kTeShuffle && hit % 10 == TeBody) {
        if (!tileEditGrab(app, hit / 10)) return;
        S.drag = true;
        S.zoomAt = {};
        S.lastX = app.pointerX;
        S.lastY = app.pointerY;
        updateCursor(app);
        return;
    }
    tileEditSend(app);
    const std::string connector = S.connector;
    if (hit == kTeDone) { closeTileEdit(app); return; }
    if (hit == kTeShuffle) { randomRun({"tiles"}); return; }
    if (hit == kTeLayouts) { toggleSettings("collageLayout"); return; }
    const int id = hit / 10;
    switch (hit % 10) {
        case TePicture:
            g_pickerGrid = true;
            openSelector(app, app.cfg.perMonitorWallpapers ? connector : "");
            app.sel.tile = id;
            drawSelector(app);
            break;
        case TeRandom: {
            bool on = false;
            editCollageTile(app, connector, id, [&](CollageNode& n) { on = n.random = !n.random; });
            if (on) randomRun({"tile", std::to_string(id)});
            break;
        }
        case TeFit: editCollageTile(app, connector, id, [](CollageNode& n) { n.fit = !n.fit; n.fx = n.fy = 0.5; n.zoom = 1; }); break;
        case TeAgain: randomRun({"tile", std::to_string(id)}); break;
        case TeStar:
            if (!collageShared(app, connector)) monitorCollageCommand(app, connector + " collagePrimary " + std::to_string(id));
            else if (setConfig(app, "collagePrimary", std::to_string(id)).empty()) applyConfig(app);
            break;
        case TeReset: editCollageTile(app, connector, id, [](CollageNode& n) { setTilePicture(n, ""); }); break;
    }
    tileEditChanged(app);
}

void tileEditScroll(App& app, int dir) {
    TileEdit& S = g_te;
    if (S.hover < 0 || S.hover >= kTeShuffle || !tileEditGrab(app, S.hover / 10)) return;
    S.zoom = std::clamp(S.zoom * (dir > 0 ? 1 / 1.1 : 1.1), 1.0, 4.0);
    if (S.zoom < 1.005) S.zoom = 1;
    S.zoomAt = std::chrono::steady_clock::now();
    tileEditTouch(app);
}
