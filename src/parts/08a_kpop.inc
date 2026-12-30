// The Kpopping and YouTube sources of the wallpaper selector, and the choices of Shuffle (its right-click panel). scripts/kpop.py and
// scripts/wallpaper_random.py decide everything; here their chips and tiles are drawn, clicks are sent to them and their answers carried out.

std::string scriptPath(const char* name) { return assetsDir() + "/../scripts/" + name; }

void kpSpawn(const char* script, std::vector<std::string> args, const std::string& provider, const std::string& id, int gen, bool append) {
    args.insert(args.begin(), {"python3", "-I", scriptPath(script)});
    std::thread([=] {
        const std::string all = captureArgv(args, "", [&](const std::string& line) { if (line.rfind("progress\t", 0) == 0) onlinePost({"kpop", provider, line, id, gen, append}); });
        onlinePost({"kpop", provider, all, id, gen, append});
    }).detach();
}
void kpRun(const std::vector<std::string>& args, const std::string& provider, int gen, bool append) { kpSpawn("kpop.py", args, provider, "", gen, append); }
void randomRun(const std::vector<std::string>& args) { kpSpawn("wallpaper_random.py", args, "", "", 0, false); }

// The desktop widgets for the wallpaper shown now (scripts/widget_places.py): "sync" after a change, "rearrange" for new spots.
void widgetPlacesRun(App& app, const std::string& verb, const std::string& old) {
    std::vector<std::string> args = {"python3", "-I", scriptPath("widget_places.py"), verb};
    if (verb == "sync") args.push_back(old);
    args.push_back(std::to_string(std::max(1, app.cfg.widgetPlaces)));
    args.push_back(app.cfg.widgetAlways);
    std::thread([args] { captureArgv(args); }).detach();
}

// A click, key or button on a tile.
void kpDo(App& app, const std::string& verb, const std::string& id) {
    Selector& sel = app.sel;
    if (sel.onlineProvider == "kpopping" && (verb == "shift" || verb == "download") && !sel.downloading.insert("kpopping:" + id).second) return;
    kpSpawn("kpop.py", {"do", sel.onlineProvider, verb, id, sel.onlineQuery}, sel.onlineProvider, id, 0, false);
}

// The YouTube wallpaper (scripts/kpopping_bridge.py yt-player) outlives the shell: its process id file says whether it plays.
bool youtubeUp() {
    std::ifstream f(runtimeDir() + "/kpopping-yt.pid");
    int pid = 0;
    if (!(f >> pid) || pid <= 0) return false;
    std::ifstream c("/proc/" + std::to_string(pid) + "/cmdline");
    const std::string cmd{std::istreambuf_iterator<char>(c), {}};
    return cmd.find("yt-player") != std::string::npos;
}
void stopYoutube() {
    if (youtubeUp()) runDetached({"python3", "-I", scriptPath("kpop.py").c_str(), "do", "youtube", "stop"});
}

std::vector<Rect> kpLayoutChips(const Selector& sel, const Rect& hero) {
    constexpr double kH = 28, kGap = 6;
    const int kRows = sel.multi ? 6 : 4;  // (less wide beside the small screen)
    const double left = hero.x + 28, right = hero.x + hero.w - 28 - 46 - 16;  // (the pipette is at the right)
    std::vector<Rect> rects;
    double x = left;
    int row = 0;
    for (const KpChip& c : sel.chips) {
        if (c.type == "sep") { rects.push_back({}); x += 12; continue; }
        const auto letters = std::count_if(c.label.begin(), c.label.end(), [](char ch) { return (static_cast<unsigned char>(ch) & 0xC0) != 0x80; });
        const double w = std::min(260.0, 26 + 7.2 * letters);
        if (x + w > right) { x = left; row++; }
        rects.push_back(row < kRows ? Rect{x, row * (kH + kGap), w, kH} : Rect{});
        x += w + kGap;
    }
    const int rows = std::min(row + 1, kRows);
    const double top = hero.y + hero.h - 20 - rows * (kH + kGap) + kGap;
    for (Rect& r : rects) r.y += top;
    return rects;
}

bool kpChipOn(const Selector& sel, const std::string& type) {
    return std::any_of(sel.chips.begin(), sel.chips.end(), [&](const KpChip& c) { return c.on && c.type == type; });
}

std::vector<KpButton> kpButtons(const Selector& sel, const OnlineItem& it, const Rect& t) {
    const auto flag = [&](char c) { return it.flags.find(c) != std::string::npos; };
    std::vector<KpButton> top, bottom;
    if (sel.onlineProvider == "kpopping") {
        if (sel.onlineQuery.find("/kpics/") == std::string::npos) top.push_back({"post", "gallery-wide", "Show only this post", {}});
        top.push_back({"web", "global", "Open the post in the browser", {}});
        if (flag('s')) top.push_back({"folder", "folder-open", "Show in the file manager", {}});
        bottom.push_back(flag('s') ? KpButton{"open", "eye", "Open the saved photo", {}} : KpButton{"download", "download-minimalistic", "Save to your wallpapers", {}});
        if (!flag('s')) bottom.push_back({"shift", "gallery-check", "Save and use, without a preview (Shift+click)", {}});
        else if (it.file != sel.shownNow) bottom.push_back({"shift", "gallery-check", sel.multi ? "Use in this tile (click)" : "Use as wallpaper (click)", {}});
    } else {
        const bool queueView = kpChipOn(sel, "yt:queue");
        if (queueView) top = {{"up", "alt-arrow-left", "Play earlier (Ctrl+Up)", {}}, {"down", "alt-arrow-right", "Play later (Ctrl+Down)", {}}, {"remove", "close-circle", "Remove from Up next (Delete)", {}}};
        bottom.push_back({"playlist", "playlist-minimalistic-3", flag('p') ? "Remove from My playlist" : "Add to My playlist (Shift+click)", {}});
        if (!queueView || flag('c')) bottom.push_back({"ctrl", "list-arrow-up-minimalistic", flag('q') ? "Remove from Up next" : "Play next (Ctrl+click)", {}});
    }
    for (size_t i = 0; i < top.size(); i++) top[i].rect = {t.x + t.w - 4 - std::min(32.0, (t.w - 8) / top.size()) * (top.size() - i), t.y + 8, 28, 28};
    for (size_t i = 0; i < bottom.size(); i++) bottom[i].rect = tileDlBtn(t, static_cast<int>(i + 2 - bottom.size()));
    top.insert(top.end(), bottom.begin(), bottom.end());
    return top;
}

// ---- the preview: the photo is on the desktop (scripts/kpop.py moved to an empty workspace), the selector is a strip at the top --------------
constexpr int kStripW = 860, kStripH = 52;
const Rect kStripButtons[3] = {{kStripW - 326.0, 8, 88, 36}, {kStripW - 230.0, 8, 128, 36}, {kStripW - 94.0, 8, 86, 36}};  // Fit, Keep, Back

void kpResize(App& app, bool strip) {
    Selector& sel = app.sel;
    zwlr_layer_surface_v1_set_anchor(sel.layer, strip ? ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP : 0);
    zwlr_layer_surface_v1_set_margin(sel.layer, strip ? 4 : 0, 0, 0, 0);
    zwlr_layer_surface_v1_set_size(sel.layer, strip ? kStripW : kSelW, strip ? kStripH : kSelH);
    // (the empty workspace has no window to give the keyboard back to the strip: it asks for it)
    zwlr_layer_surface_v1_set_keyboard_interactivity(sel.layer, strip ? ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE : ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_ON_DEMAND);
    sel.hoverTile = sel.hoverBtn = sel.hoverNav = sel.hoverMode = -1;
    wl_surface_commit(sel.surface);
}

void kpStartPreview(App& app, const OnlineItem& item) {
    Selector& sel = app.sel;
    if (sel.previewing || !sel.previewOld.empty()) return;  // (the last one is still being kept)
    sel.previewing = true;
    sel.previewReady = false;
    sel.previewOld = app.wallpaper;
    sel.previewLabel = item.title;
    sel.previewId = item.id;
    sel.previewTile = sel.tile;
    for (const CollageTile& t : collageTiles(collageNow(app), 100, 100)) if (t.id == sel.tile) sel.previewFit = t.fit;
    stopYoutube();  // a video would cover the photo
    kpResize(app, true);
    kpDo(app, "click", item.id);
}

void kpRestoreWallpaper(App& app) {
    Selector& sel = app.sel;
    if (sel.previewOld.empty()) return;
    if (!sel.previewPath.empty()) { sel.previewPath.clear(); collageSync(app); }
    if (app.wallpaper != sel.previewOld) {
        changeWallpaper(app, sel.previewOld);
        runPalette(app, sel.previewOld);
        if (videoWallpaperOn()) std::getline(std::ifstream(videoRememberedPath()), app.videoNext);
    }
    sel.previewOld.clear();
}

// Keep: scripts/kpop.py saves the photo and answers "wallpaper PATH" (or an error: then the old wallpaper comes back, see kpEvent).
void kpEndPreview(App& app, bool keep) {
    Selector& sel = app.sel;
    if (!sel.previewing || (keep && !sel.previewReady)) return;
    sel.previewing = false;
    kpDo(app, keep ? "keep" : "back", "");
    if (keep) { closeSelector(app); return; }
    kpRestoreWallpaper(app);
    kpResize(app, false);
}

void drawPreviewStrip(App& app) {
    Selector& sel = app.sel;
    hidpi::PopupBuffer frame;
    if (!frame.begin(&sel.rendering, app.cfg.renderOptimizations, app.shm, kStripW, kStripH, sel.scale.factor(), "end4pC-selector")) return;
    cairo_t* cr = mkcr(frame.pixels().surface);
    roundedRect(cr, 0, 0, kStripW, kStripH, kStripH / 2.0);
    setSource(cr, app.color("surface"), 0.97);
    cairo_fill(cr);
    PangoLayout* layout = pango_cairo_create_layout(cr);
    const auto text = [&](const std::string& t, const char* font, double x, double w, bool centre, const Color& c) {
        PangoFontDescription* d = pango_font_description_from_string(font);
        pango_layout_set_font_description(layout, d);
        pango_layout_set_width(layout, static_cast<int>(w * PANGO_SCALE));
        pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END);
        pango_layout_set_alignment(layout, centre ? PANGO_ALIGN_CENTER : PANGO_ALIGN_LEFT);
        pango_layout_set_text(layout, t.c_str(), -1);
        int h = 0;
        pango_layout_get_pixel_size(layout, nullptr, &h);
        setSource(cr, c);
        cairo_move_to(cr, x, (kStripH - h) / 2.0);
        pango_cairo_show_layout(cr, layout);
        pango_font_description_free(d);
    };
    drawIcon(cr, sel.previewReady ? "eye" : "download-minimalistic", 20, 16, 20, app.color("primary"));
    text((sel.previewReady ? "Preview: " : "Loading: ") + sel.previewLabel, "Sans 10", 52, kStripButtons[0].x - 64, false, app.color("on_surface"));
    const char* labels[3] = {"Fit (F)", "Keep (Enter)", "Back (Esc)"};
    for (int i = 0; i < 3; i++) {
        const Rect& r = kStripButtons[i];
        const bool off = i < 2 && !sel.previewReady, main = i == 1 && !off, hot = sel.hoverBtn == i && !off;
        roundedRect(cr, r.x, r.y, r.w, r.h, r.h / 2);
        setSource(cr, app.color(main ? hot ? "primary_fixed_dim" : "primary" : hot ? "secondary_container" : "surface_container_high"));
        cairo_fill(cr);
        text(labels[i], "Sans Bold 9", r.x, r.w, true, app.color(main ? "on_primary" : off ? "outline" : hot ? "on_secondary_container" : "on_surface"));
    }
    g_object_unref(layout);
    cairo_destroy(cr);
    wl_buffer* buffer = frame.finish(app.shm, &kBufferListener);
    if (!buffer) return;
    updateBlurRegion(app, sel.surface, sel.blur, kStripW, kStripH, [&](cairo_t* m) { roundedRect(m, 0, 0, kStripW, kStripH, kStripH / 2.0); cairo_fill(m); });
    frame.present(&sel.rendering, sel.surface, buffer, sel.scale);
}

int kpStripHit(const App& app) {
    for (int i = 0; i < 3; i++) if (kStripButtons[i].contains(app.pointerX, app.pointerY)) return i;
    return -1;
}
void kpStripMotion(App& app) {
    const int hit = kpStripHit(app);
    if (hit == app.sel.hoverBtn) return;
    app.sel.hoverBtn = hit;
    drawSelector(app);
    updateCursor(app);
}
void kpFit(App& app) {
    if (!app.sel.previewReady) return;
    if (!app.sel.previewTile) { runDetached({"python3", "-I", scriptPath("wallpaper_fit.py").c_str(), "next"}); return; }
    app.sel.previewFit = !app.sel.previewFit;
    collageSync(app);
}
void kpStripClick(App& app) {
    const int hit = kpStripHit(app);
    if (hit == 0) kpFit(app);
    else if (hit > 0) kpEndPreview(app, hit == 1);
}

// ---- clicks and keys -------------------------------------------------------------------------------------------------------------------------
std::string kpModifiers(const App& app) {
    const auto held = [&](const char* mod) { return app.xkbState && xkb_state_mod_name_is_active(app.xkbState, mod, XKB_STATE_MODS_EFFECTIVE) > 0; };
    return held(XKB_MOD_NAME_CTRL) ? "ctrl" : held(XKB_MOD_NAME_SHIFT) ? "shift" : "click";
}

void kpActivate(App& app, int tile, std::string verb) {
    Selector& sel = app.sel;
    if (tile < 0 || tile >= static_cast<int>(sel.files.size())) return;
    const OnlineItem* item = onlineItemFor(sel, sel.files[tile]);
    if (!item) return;
    if (sel.onlineProvider == "kpopping" && (verb == "ctrl" || verb == "click")) verb = item->flags.find('s') != std::string::npos ? "shift" : "click";  // (a saved photo needs no preview)
    selectorTileSync(app);
    // shortcut: a tile of a monitor's own layout is not previewed, it gets the photo at once; put previewPath into monitorCollages when somebody needs it
    if (sel.onlineProvider == "kpopping" && verb == "click" && sel.tile && !collageShared(app, sel.wallpaperTarget)) verb = "shift";
    if (sel.onlineProvider == "kpopping" && verb == "click") kpStartPreview(app, *item);
    else kpDo(app, verb, item->id);
}

void kpClick(App& app) {
    Selector& sel = app.sel;
    if (sel.hoverBtn >= kKpButton) {
        const OnlineItem* item = sel.hoverTile >= 0 && sel.hoverTile < static_cast<int>(sel.files.size()) ? onlineItemFor(sel, sel.files[sel.hoverTile]) : nullptr;
        if (!item) return;
        const auto buttons = kpButtons(sel, *item, {});
        if (const size_t b = static_cast<size_t>(sel.hoverBtn - kKpButton); b < buttons.size()) kpDo(app, buttons[b].verb, item->id);
    } else if (sel.hoverBtn >= kKpChip) {
        const size_t c = static_cast<size_t>(sel.hoverBtn - kKpChip);
        if (c >= sel.chips.size()) return;
        const std::string type = sel.chips[c].type;
        if (!sel.onlineProvider.empty()) kpSpawn("kpop.py", {"do", sel.onlineProvider, "chip", type, sel.query}, sel.onlineProvider, "", 0, false);
        else if (type == "pick") selectorShuffle(app);
        else if (type == "done") { sel.randomPanel = false; sel.hoverBtn = -1; }
        else randomRun({"chip", type, sel.browse});
    } else {
        kpActivate(app, sel.hoverTile, kpModifiers(app));
    }
    drawSelector(app);
}

// Right-click on Shuffle: which folders and file types it picks from.
void pickerRightClick(App& app);
void selectorRightClick(App& app) {
    if (app.sel.full) { pickerRightClick(app); return; }
    Selector& sel = app.sel;
    if (sel.anim.phase != kPopOpen || sel.previewing || sel.hoverBtn != 0) return;
    sel.randomPanel = true;
    sel.hoverBtn = -1;
    sel.chips.clear();
    sel.kpStatus.clear();
    randomRun({"chips", sel.browse});
    drawSelector(app);
}

bool kpKey(App& app, uint32_t key) {
    constexpr uint32_t kEnter = 28, kPad = 96, kUp = 103, kDown = 108;
    Selector& sel = app.sel;
    if (sel.previewing) {
        if (key == kEnter || key == kPad) kpEndPreview(app, true);
        else if (key == 33) kpFit(app);  // F
        return true;
    }
    if (!isKpop(sel.onlineProvider) || sel.query != sel.onlineQuery || sel.files.empty()) return false;
    const int tile = !sel.kbFocus && sel.hoverTile >= 0 ? sel.hoverTile : sel.focusIdx;
    const std::string mods = kpModifiers(app);
    const bool queue = kpChipOn(sel, "yt:queue");
    if (key == kEnter || key == kPad) kpActivate(app, tile, mods);
    else if (mods == "ctrl" && key == 25 && sel.onlineProvider == "youtube") kpActivate(app, tile, "ctrl");  // P
    else if (queue && key == 111) kpActivate(app, tile, "remove");
    else if (queue && mods == "ctrl" && (key == kUp || key == kDown)) {
        kpActivate(app, tile, key == kUp ? "up" : "down");
        sel.focusIdx = std::clamp(tile + (key == kUp ? -1 : 1), 0, static_cast<int>(sel.files.size()) - 1);
        sel.kbFocus = true;
    } else return false;
    drawSelector(app);
    return true;
}

// ---- what the scripts answer (the lines are described in scripts/kpop.py) ---------------------------------------------------------------------
void kpEvent(App& app, const OnlineEvent& ev) {
    Selector& sel = app.sel;
    if (!ev.id.empty()) sel.downloading.erase(ev.provider + ":" + ev.id);
    const bool here = sel.open() && ev.provider == sel.onlineProvider && (ev.gen == 0 || ev.gen == sel.onlineGen);
    std::vector<std::vector<std::string>> lines;
    std::istringstream in(ev.text);
    for (std::string line; std::getline(in, line);) if (!line.empty()) lines.push_back(splitTabs(line));
    bool chips = false, results = false, again = false, keep = false, playing = false;
    std::vector<OnlineItem> items;
    int pages = 0;
    for (const auto& f : lines) {
        const std::string& what = f[0];
        const std::string arg = f.size() > 1 ? f[1] : "";
        if (what == "wallpaper") {  // (also when the selector is closed by now)
            sel.previewOld.clear();
            const bool tried = !sel.previewPath.empty();
            sel.previewPath.clear();
            if (sel.open() && std::find(sel.allFiles.begin(), sel.allFiles.end(), arg) == sel.allFiles.end()) sel.allFiles.insert(sel.allFiles.begin(), arg);
            WallpaperDestination to;
            if ((sel.open() || dashShows("wallpapers")) && app.cfg.perMonitorWallpapers && !isVideoPath(arg)) to.connector = sel.wallpaperTarget;
            selectorTileSync(app);
            if (sel.tile) to = {sel.wallpaperTarget, tried ? sel.previewTile : sel.tile, tried ? sel.previewFit : -1};
            applyWallpaperDestination(app, arg, to);
            if (sel.tile && g_te.surface && sel.open()) { retractSelector(app); return; }
            continue;
        }
        if (what == "error" && !sel.previewOld.empty() && ev.gen == 0) {  // the photo could not be loaded or saved
            if (sel.previewing) kpEndPreview(app, false);
            else kpRestoreWallpaper(app);
            if (!sel.open()) runDetached({"notify-send", "-a", "Wallpaper", "The photo could not be saved", arg.c_str()});
        }
        if (what == "preview" && sel.previewing) {
            sel.previewReady = true;
            if (sel.previewTile) { sel.previewPath = arg; collageSync(app); continue; }
            if (videoWallpaperOn()) videoLeave(app, false);  // (it would cover the photo)
            changeWallpaper(app, arg);
            runPalette(app, arg);
            continue;
        }
        if (!here) continue;
        if (what == "chip" && f.size() > 3) {
            if (!chips) sel.chips.clear();
            chips = true;
            sel.chips.push_back({arg, f[2], f[3] == "1"});
        } else if (what == "status") sel.kpStatus = arg;
        else if (what == "progress") sel.kpProgress = arg;
        else if (what == "playing") { sel.kpPlaying = arg; playing = true; }
        else if (what == "note") sel.onlineNote = arg;
        else if (what == "pages") { results = true; pages = std::atoi(arg.c_str()); }
        else if (what == "item" && f.size() > 5) {
            OnlineItem it;
            it.id = arg; it.thumb = f[2]; it.title = f[3]; it.badges = f[4]; it.flags = f[5];
            if (f.size() > 6) it.file = f[6];
            items.push_back(std::move(it));
        } else if (what == "badge" && f.size() > 3) {
            for (OnlineItem& it : sel.onlineItems) if (it.id == arg) { it.badges = f[2]; it.flags = f[3]; it.file = f.size() > 4 ? f[4] : ""; }
        } else if (what == "gone") {
            sel.onlineItems.erase(std::remove_if(sel.onlineItems.begin(), sel.onlineItems.end(), [&](const OnlineItem& it) { return it.id == arg; }), sel.onlineItems.end());
            onlineRebuildFiles(sel);
            sel.hoverTile = -1;
            sel.scrollRow = std::clamp(sel.scrollRow, 0, maxScrollRow(sel));
        } else if (what == "error") {
            sel.onlineError = arg;
            if (ev.gen) sel.onlineState = 2;
        } else if (what == "query") {
            sel.query = arg;
            sel.qCur = sel.qAnc = arg.size();
            again = true;
        } else if (what == "search") again = true;
        else if (what == "reload") again = keep = true;
        else if (what == "close") { videoPauseSync(app, false); retractSelector(app); return; }
    }
    if (!sel.open()) return;
    if (sel.previewing && !sel.previewReady && ev.id == sel.previewId && (lines.empty() || lines[0][0] != "progress")) {  // the script ended without a photo
        sel.onlineError = "The preview could not be loaded.";
        kpEndPreview(app, false);
    }
    if (here && chips && !playing) sel.kpPlaying.clear();
    if (here && ev.gen && lines.empty()) { sel.onlineState = 2; sel.onlineError = "The helper did not answer. Is python3 installed?"; }
    if (results) {
        sel.kpProgress.clear();
        sel.onlineState = 0;
        sel.onlinePages = pages;
        sel.onlinePage = ev.append ? sel.onlinePage + 1 : 1;
        if (!ev.append) sel.onlineItems.clear();
        sel.onlineItems.insert(sel.onlineItems.end(), items.begin(), items.end());
        onlineRebuildFiles(sel);
        if (!ev.append) {
            sel.scrollRow = sel.kpKeepScroll ? std::clamp(sel.scrollRow, 0, maxScrollRow(sel)) : 0;
            sel.focusIdx = sel.kpKeepScroll ? std::clamp(sel.focusIdx, 0, std::max(0, static_cast<int>(sel.files.size()) - 1)) : 0;
            sel.kpKeepScroll = false;
        }
        sel.hoverTile = -1;
        if (!sel.kbFocus && !sel.previewing) selectorMotion(app);
        if (maxScrollRow(sel) == 0 && sel.onlinePage < 4) onlineMaybeMore(app);  // a strict filter: fill the screen
    }
    if (again && !sel.previewing) {
        sel.kpKeepScroll = keep;
        if (keep) onlineFetch(app, 1, false);
        else onlineSearch(app);
    }
}

// `end4pC "selector kpopping"`: opens the selector there; again closes it.
void kpOpen(App& app, const std::string& provider) {
    Selector& sel = app.sel;
    if (sel.open() && !popIsOut(sel.anim) && sel.onlineProvider == provider) { retractSelector(app); return; }
    if (sel.full) closeSelector(app);
    g_kpWant = "online:" + provider;
    if (!sel.open()) { openSelector(app); return; }
    if (popIsOut(sel.anim)) popReverse(sel.anim, std::chrono::steady_clock::now());
    kpOpenCategory(app);
    drawSelector(app);
}
