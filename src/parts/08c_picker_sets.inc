// Multiple wallpapers in the wallpaper picker: the sets used before and the layouts, both shown as cards of the grid ("set:PRIMARY:TREE" and
// "layout:N" among its files, in the list of recent wallpapers and in the strip of the desktop menu), and the small screen in the banner.

std::string setKey(const CollageSpec& set) { return "set:" + std::to_string(set.primary) + ":" + collageTreeText(*collageTreeToDraw(set.tree)); }
CollageSpec setOf(const App& app, const std::string& key) {
    CollageSpec set = collageConfig(app.cfg);
    set.on = true;
    const size_t colon = key.find(':', 4);
    if (colon == std::string::npos) return set;
    set.primary = std::max(1, std::atoi(key.c_str() + 4));
    set.tree = collageTreeText(*collageTreeToDraw(key.substr(colon + 1)));
    return set;
}
std::vector<CollageNode*> tilesOf(CollageNode& root) {
    std::vector<const CollageNode*> leaves;
    collectCollageLeaves(root, leaves);
    std::vector<CollageNode*> out;
    for (const CollageNode* leaf : leaves) out.push_back(const_cast<CollageNode*>(leaf));
    return out;
}
// With the wallpaper in the tiles that have no picture of their own: it may be another one when the set is used again.
CollageSpec wholeSet(CollageSpec set, const std::string& wallpaper) {
    const auto root = collageTreeToDraw(set.tree);
    for (CollageNode* n : tilesOf(*root)) if (n->img.empty()) n->img = wallpaper;
    set.tree = collageTreeText(*root);
    return set;
}
// The same pictures in the same tiles, wherever they were moved to.
bool sameSet(const CollageSpec& a, const CollageSpec& b) { return collageTreeText(*collageTreeToDraw(a.tree), false) == collageTreeText(*collageTreeToDraw(b.tree), false); }
// One tile has another picture, chosen and not a random one.
bool oneTileApart(const CollageSpec& a, const CollageSpec& b) {
    const auto x = collageTreeToDraw(a.tree), y = collageTreeToDraw(b.tree);
    const auto p = tilesOf(*x), q = tilesOf(*y);
    if (p.size() != q.size()) return false;
    int changed = 0;
    for (size_t i = 0; i < p.size(); i++) {
        if (p[i]->img != q[i]->img) changed += q[i]->random ? 2 : 1;
        p[i]->img.clear();
        q[i]->img.clear();
    }
    return changed == 1 && collageTreeText(*x, false) == collageTreeText(*y, false);
}

// The set shown now goes first in the recent wallpapers. While its tiles are being chosen one by one, only the last state of it is kept.
void putSet(const App& app, std::vector<std::string>& recents, const CollageSpec& set, bool choosing) {
    if (choosing && !recents.empty() && isSetTile(recents[0]) && oneTileApart(setOf(app, recents[0]), set)) recents.erase(recents.begin());
    std::erase_if(recents, [&](const std::string& r) { return isSetTile(r) && sameSet(setOf(app, r), set); });
    recents.insert(recents.begin(), setKey(set));
    if (recents.size() > kMaxRecents) recents.resize(kMaxRecents);
}
void rememberSet(App& app, const CollageSpec& now) {
    if (!now.on || collageImagePaths(now).empty()) return;
    const CollageSpec set = wholeSet(now, app.wallpaper);
    static std::chrono::steady_clock::time_point last{};
    const auto time = std::chrono::steady_clock::now();
    std::vector<std::string> recents = readPathList(wpListFile("wallpaper-recent.txt"));
    const std::vector<std::string> old = recents;
    const bool isNew = recents.empty() || !isSetTile(recents[0]) || !sameSet(setOf(app, recents[0]), set);
    putSet(app, recents, set, last.time_since_epoch().count() && time - last < std::chrono::seconds(60));
    if (isNew) last = time;
    if (recents == old) return;
    writePathList(wpListFile("wallpaper-recent.txt"), recents);
    if (app.sel.open()) app.sel.recents = recents;
}

void applySet(App& app, const std::string& connector, const CollageSpec& set) {
    if (!collageShared(app, connector)) {
        for (const std::string& c : {std::string("collage 1"), "collagePrimary " + std::to_string(set.primary), "collageTree " + set.tree}) monitorCollageCommand(app, connector + " " + c);
        return;
    }
    setConfig(app, "collage", "1");
    setConfig(app, "collagePrimary", std::to_string(set.primary));
    setConfig(app, "collageTree", set.tree);
    applyConfig(app);
}

void layoutNode(const char*& p, CollageNode& n) {
    if (*p == 'L') { p++; return; }
    n.leaf = false;
    n.vertical = *p++ == 'v';
    char* end = nullptr;
    n.ratio = std::strtol(p, &end, 10) / 1000.0;
    p = end + 1;
    n.a = std::make_unique<CollageNode>();
    n.b = std::make_unique<CollageNode>();
    layoutNode(p, *n.a);
    p++;
    layoutNode(p, *n.b);
    p++;
}
// Layout `index` with the pictures of `now`, the starred one first. The tiles there is no picture for are random ones, still empty.
CollageSpec layoutSet(const CollageSpec& now, size_t index) {
    const auto old = collageTreeToDraw(now.tree);
    std::vector<CollageNode*> have = tilesOf(*old);
    std::erase_if(have, [&](const CollageNode* n) { return n->img.empty() && n->id != now.primary; });
    std::stable_partition(have.begin(), have.end(), [&](const CollageNode* n) { return n->id == now.primary; });
    CollageNode root;
    const char* p = kCollagePresets[std::min(index, kCollagePresets.size() - 1)].c_str();
    layoutNode(p, root);
    const std::vector<CollageNode*> tiles = tilesOf(root);
    int id = 0;
    for (size_t i = 0; i < tiles.size(); i++) {
        CollageNode& t = *tiles[i];
        if (i < have.size()) { t.img = have[i]->img; t.random = have[i]->random; t.fit = have[i]->fit; }
        else t.random = true;
        t.id = i == 0 ? now.primary : (++id == now.primary ? ++id : id);  // (the star stays with its picture)
    }
    CollageSpec set = now;
    set.on = true;
    set.tree = collageTreeText(root);
    return set;
}
void applyLayout(App& app, const std::string& connector, size_t index) {
    const CollageSpec set = layoutSet(collageForOutput(app, connector), index);
    const auto tiles = collageTiles(set, 100, 100);
    if (std::none_of(tiles.begin(), tiles.end(), [](const CollageTile& t) { return t.random && t.img.empty(); }) || !collageShared(app, connector)) { applySet(app, connector, set); return; }
    setConfig(app, "collage", "1");
    randomRun({"layout", set.tree});  // (it sets the layout and the missing pictures at once)
}

void setMulti(App& app, const std::string& connector, bool on) {
    if (connector.empty()) collageCommand(app, on ? "on" : "off");
    else monitorCollageCommand(app, connector + (on ? " collage 1" : " collage 0"));
}

// A set drawn as a small screen of w x h; screenH: how many pixels high that screen is.
void paintSet(cairo_t* cr, double w, double h, double screenH, const CollageSpec& set, const std::string& wallpaper, const std::function<cairo_surface_t*(const std::string&)>& picture, const Color& blank) {
    const double k = h / screenH;
    cairo_save(cr);
    cairo_scale(cr, k, k);
    const int W = static_cast<int>(std::ceil(w / k)), H = static_cast<int>(screenH);
    cairo_rectangle(cr, 0, 0, W, H);
    cairo_clip(cr);
    const std::string primary = collagePrimaryImage(set);
    if (cairo_surface_t* img = picture(primary.empty() ? wallpaper : primary)) paintCollageBackdrop(cr, W, H, img, std::max(20, set.blur));
    for (const CollageTile& t : collageTiles(set, W, H)) {
        cairo_surface_t* img = t.img.empty() && t.random ? nullptr : picture(t.img.empty() ? wallpaper : t.img);
        if (img) { paintCollageTile(cr, t, set.radius, img); continue; }
        collageRoundRectPath(cr, t.rect, std::min({double(set.radius), t.rect.w / 2, t.rect.h / 2}));
        setSource(cr, blank);
        cairo_fill(cr);
        if (!t.img.empty() && access(t.img.c_str(), R_OK) != 0) {  // moved or deleted
            const int size = static_cast<int>(std::min({30 / k, t.rect.w * 0.6, t.rect.h * 0.6}));
            drawIcon(cr, "gallery-remove", t.rect.x + (t.rect.w - size) / 2, t.rect.y + (t.rect.h - size) / 2, size, Color{1, 1, 1});
        }
    }
    cairo_restore(cr);
}

// A whole picture for the small screens: its thumbnail as it is on disk, asked for when there is none yet (then `missing`).
cairo_surface_t* miniPicture(App& app, const std::string& path, bool& missing) {
    Selector& sel = app.sel;
    if (path.empty()) return nullptr;
    if (const auto it = sel.minis.find(path); it != sel.minis.end()) return it->second;
    const std::string file = thumbCachePath(path);
    if (access(file.c_str(), R_OK) == 0) return sel.minis[path] = loadPicture(file);
    if (access(path.c_str(), R_OK) != 0) return nullptr;
    thumbFor(app, path);
    missing = true;
    return nullptr;
}

// The card of a set or a layout.
cairo_surface_t* setCard(App& app, const std::string& key) {
    Selector& sel = app.sel;
    const CollageSpec now = collageForOutput(app, sel.wallpaperTarget);
    static std::string cardsOf;
    if (now.tree != cardsOf) {  // (the layouts show the pictures used now)
        cardsOf = now.tree;
        std::erase_if(sel.thumbs, [](const auto& t) { if (!isLayoutTile(t.first)) return false; if (t.second) cairo_surface_destroy(t.second); return true; });
    }
    if (const auto it = sel.thumbs.find(key); it != sel.thumbs.end()) return it->second;
    bool missing = false;
    const CollageSpec set = isSetTile(key) ? setOf(app, key) : layoutSet(now, static_cast<size_t>(std::atoi(key.c_str() + 7)));
    const int h = 208, w = static_cast<int>(h * sel.screenAspect);
    cairo_surface_t* card = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
    cairo_t* cr = mkcr(card);
    setSource(cr, app.color("surface_container_highest"));
    cairo_paint(cr);
    paintSet(cr, w, h, 1080, set, wallpaperForOutput(app, sel.wallpaperTarget), [&](const std::string& p) { return miniPicture(app, p, missing); }, app.color("outline"));
    cairo_destroy(cr);
    if (!missing) { sel.thumbs[key] = card; return card; }
    static cairo_surface_t* partial = nullptr;  // (drawn again when its pictures are there)
    if (partial) cairo_surface_destroy(partial);
    return partial = card;
}

// Which tile gets what is picked: the one chosen in the banner, else the starred one.
void selectorTileSync(App& app) {
    Selector& sel = app.sel;
    const CollageSpec now = collageForOutput(app, sel.wallpaperTarget);
    sel.multi = now.on;
    if (!now.on) { sel.tile = 0; return; }
    const auto root = collageTreeToDraw(now.tree);
    const auto tiles = tilesOf(*root);
    const auto has = [&](int id) { return std::any_of(tiles.begin(), tiles.end(), [&](const CollageNode* n) { return n->id == id; }); };
    if (!has(sel.tile)) sel.tile = has(now.primary) ? now.primary : tiles.front()->id;
}
