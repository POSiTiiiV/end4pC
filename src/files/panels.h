// The panels of Files around the files: the information panel (F11), the tree of folders in the sidebar (F7) and the terminal (F4).
// Included once by fil3s.cpp, after sheets.h. The keys and clicks go through window.h.
#pragma once

// ---- the information panel -------------------------------------------------------------------------------------------------------------------
constexpr double kInfoW = 280;
void drawInfo(cairo_t* cr, const Rect& card) {
    src(cr, color("surface_container"));
    rrect(cr, card.x, card.y, card.w, card.h, kRadius);
    cairo_fill(cr);
    hot(card, None);
    const int index = g.hitPane;
    g.hitPane = g.activePane;
    const Pane& p = pane();
    // What it is about: the one that is selected, the one under the pointer, or the folder itself.
    static Entry folder;
    const Entry* e = nullptr;
    const size_t chosen = p.selected.size();
    if (chosen == 1) { for (int i : p.view) if (p.selected.count(p.entries[static_cast<size_t>(i)].path)) e = &p.entries[static_cast<size_t>(i)]; }
    else if (chosen == 0 && g.hoverId == Item && g.hoverArg >= 0 && g.hoverArg < static_cast<int>(p.view.size()) && (g.hoverPane < 0 || g.hoverPane == g.activePane)) e = &entryAt(g.hoverArg);
    if (!e && chosen == 0) {
        if (folder.path != p.cwd) { folder = {}; readEntry(p.cwd, folder); folder.name = tabLabel(p.cwd); }
        e = &folder;
    }
    const double x = card.x + 20, w = card.w - 40;
    double y = card.y + 20;
    if (!e) {
        icon(cr, "documents", card.x + card.w / 2 - 48, y + 40, 96, color("on_surface_variant"), 0.5);
        y += 190;
        text(cr, std::to_string(chosen) + " " + i18n::tr("items"), x, y, 17, true, color("on_surface"), 1, w, 1);
        y += 28;
        text(cr, formatSize(p.selectionBytes) + (p.sizePending ? "…" : ""), x, y, 13, false, color("on_surface_variant"), 1, w, 1);
    } else {
        const double size = std::min(w, card.h * 0.4);
        const auto thumb = canThumbnail(*e) ? g.thumbs.get(e->path) : nullptr;
        if (thumb) {  // whole, not cut to a square
            const double tw = cairo_image_surface_get_width(thumb.get()), th = cairo_image_surface_get_height(thumb.get()), k = std::min(w / tw, size / th);
            cairo_save(cr);
            rrect(cr, card.x + (card.w - tw * k) / 2, y + (size - th * k) / 2, tw * k, th * k, 14);
            cairo_clip(cr);
            cairo_translate(cr, card.x + (card.w - tw * k) / 2, y + (size - th * k) / 2);
            cairo_scale(cr, k, k);
            cairo_set_source_surface(cr, thumb.get(), 0, 0);
            cairo_paint(cr);
            cairo_restore(cr);
        } else drawTile(cr, *e, card.x + (card.w - 128) / 2, y + (size - 128) / 2, 128, 34, false);
        y += size + 16;
        text(cr, e->name, x, y, 16, true, color("on_surface"), 1, w, 1, true, 3);
        y += std::min(66.0, textHeight(e->name, 16, true, w)) + 14;
        static std::string sizedPath, dimensions;  // (the header of a picture is read once)
        if (sizedPath != e->path) {
            sizedPath = e->path;
            int iw = 0, ih = 0;
            dimensions = e->kind == Kind::Image && e->regular && e->path.rfind(gvfsRoot(), 0) != 0 && gdk_pixbuf_get_file_info(e->path.c_str(), &iw, &ih) ? std::to_string(iw) + " × " + std::to_string(ih) : "";
        }
        const auto row = [&](const char* label, const std::string& value) {
            if (value.empty() || y + 40 > card.y + card.h) return;
            text(cr, i18n::tr(label), x, y, 12, false, color("on_surface_variant"), 1, w);
            text(cr, value, x, y + 16, 14, false, color("on_surface"), 1, w);
            y += 42;
        };
        row("Type", entryType(*e));
        if (!e->dir) row("Size", formatSize(e->size));
        else if (e == &folder) row("Contents", statusCounts(p.visibleFolders, p.view.size() - p.visibleFolders));
        else if (chosen == 1) row("Size", formatSize(p.selectionBytes) + (p.sizePending ? "…" : ""));
        row("Dimensions", dimensions);
        row("Modified", formatDate(e->mtime, g.clock24));
        if (e->created) row("Created", formatDate(e->created->tv_sec, g.clock24));
        if (!e->where.empty()) row("Location", e->where);
    }
    g.hitPane = index;
}

// ---- the tree of folders ----------------------------------------------------------------------------------------------------------------------
struct TreeRow { std::string path, label; int depth; bool open; const char* icon; };
struct FolderTree {
    std::set<std::string> open;
    std::map<std::string, std::vector<std::string>> kids;  // the names of the folders in a folder
    std::vector<TreeRow> rows;                             // what was drawn
    std::string shown;                                     // the folder it was last opened up to
    double scroll = 0, rowsY = 0;
    std::mutex mutex;
    std::vector<std::pair<std::string, std::vector<std::string>>> arrived;
    std::set<std::string> asked;

    void load(const std::string& path) {
        { std::lock_guard<std::mutex> lock(mutex); if (!asked.insert(path).second) return; }
        std::thread([this, path] {
            std::vector<std::string> names;
            std::error_code ec, e2;
            for (fs::directory_iterator it(path, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) if (it->is_directory(e2)) names.push_back(it->path().filename().string());
            std::sort(names.begin(), names.end(), [](const auto& a, const auto& b) { return lowerCase(a) < lowerCase(b); });
            { std::lock_guard<std::mutex> lock(mutex); arrived.emplace_back(path, std::move(names)); asked.erase(path); }
            const char c = 1;
            if (g_wakeFd >= 0 && write(g_wakeFd, &c, 1) < 0) {}
        }).detach();
    }
    void take() {
        std::lock_guard<std::mutex> lock(mutex);
        for (auto& [path, names] : arrived) kids[path] = std::move(names);
        arrived.clear();
    }
    void toggle(const std::string& path) { if (!open.erase(path)) { open.insert(path); load(path); } }
} g_tree;

void addBranch(const std::string& path, const std::string& label, int depth, const char* ic) {
    const bool open = g_tree.open.count(path) > 0;
    g_tree.rows.push_back({path, label, depth, open, ic});
    if (!open || depth > 40) return;
    const auto it = g_tree.kids.find(path);
    if (it == g_tree.kids.end()) { g_tree.load(path); return; }
    for (const std::string& name : it->second) if (pane().showHidden || name[0] != '.') addBranch(path == "/" ? "/" + name : path + "/" + name, name, depth + 1, "folder");
}
void drawTree(cairo_t* cr, const Rect& area) {
    constexpr double rowH = 30;
    g_tree.take();
    const std::string home = homeDir(), cwd = pane().cwd;
    const bool reveal = g_tree.shown != cwd;
    if (reveal) {  // the way to the folder on screen opens
        g_tree.shown = cwd;
        const std::string root = cwd == home || cwd.rfind(home + "/", 0) == 0 ? home : "/";
        for (fs::path p = cwd; p.string() != root && p.has_parent_path() && p != p.parent_path(); p = p.parent_path()) if (g_tree.open.insert(p.parent_path().string()).second) g_tree.load(p.parent_path().string());
    }
    g_tree.rows.clear();
    addBranch(home, i18n::tr("Home"), 0, "home-smile");
    addBranch("/", i18n::tr("Computer"), 0, "server-minimalistic");
    for (const Place& drive : g.drives) if (!drive.path.empty()) addBranch(drive.path, drive.label, 0, "usb");
    const double most = std::max(0.0, static_cast<double>(g_tree.rows.size()) * rowH - area.h);
    static bool pending = false;  // (the folders on the way may still be read: it scrolls there when the row exists)
    pending |= reveal;
    if (pending) for (size_t i = 0; i < g_tree.rows.size(); i++) if (g_tree.rows[i].path == cwd) {
        const double at = static_cast<double>(i) * rowH;
        if (at < g_tree.scroll || at + rowH > g_tree.scroll + area.h) g_tree.scroll = at - area.h / 2;
        pending = false;
        break;
    }
    g_tree.scroll = std::clamp(g_tree.scroll, 0.0, most);
    cairo_save(cr);
    cairo_rectangle(cr, area.x, area.y, area.w, area.h);
    cairo_clip(cr);
    for (size_t i = static_cast<size_t>(g_tree.scroll / rowH); i < g_tree.rows.size(); i++) {
        const TreeRow& t = g_tree.rows[i];
        const Rect r{area.x, area.y + static_cast<double>(i) * rowH - g_tree.scroll, area.w, rowH};
        if (r.y > area.y + area.h) break;
        const double x = r.x + 6 + std::min(t.depth, 9) * 12;
        const bool current = t.path == cwd, hov = hotIn(r, area, TreeItem, static_cast<int>(i));
        const bool arrow = hotIn({x - 4, r.y, 24, rowH}, area, TreeArrow, static_cast<int>(i));
        const Color ink = color(current ? "on_secondary_container" : "on_surface");
        if (current || hov || arrow) { src(cr, current ? color("secondary_container") : mix(color("on_surface"), color("surface_container"), 0.08)); rrect(cr, r.x, r.y + 1, r.w, rowH - 2, 14); cairo_fill(cr); }
        if (g.dndActive && g.dndOk && g.dndTree == static_cast<int>(i)) dndRing(cr, {r.x, r.y + 1, r.w, rowH - 2}, 14);
        const auto known = g_tree.kids.find(t.path);
        if (known == g_tree.kids.end() || !known->second.empty()) icon(cr, t.open ? "alt-arrow-down" : "alt-arrow-right", x, r.y + 7, 16, ink, arrow ? 1 : 0.6);
        icon(cr, t.icon, x + 20, r.y + 6, 18, ink);
        text(cr, t.label, x + 44, r.y + (rowH - textHeight(t.label, 13, current)) / 2, 13, current, ink, 1, r.x + r.w - x - 52);
    }
    cairo_restore(cr);
}

// ---- the terminal -----------------------------------------------------------------------------------------------------------------------------------
#ifdef FIL3S_TERMINAL
struct TermPanel {
    std::unique_ptr<t3r::Session> session;
    Rect box, inner;
    double charW = 8, lineH = 18;
    int back = 0;                      // lines scrolled back
    bool ready = false;                // the shell has written something, so it is in its folder
    std::string folder, shown;         // the folder of the shell, and the one of the pane the last time
    Clock::time_point lookedAt{};
    bool selecting = false;
    int l0 = -1, c0 = 0, l1 = 0, c1 = 0;  // the selected text
    Color bg, cursor;
    t3r::Palette palette;
} g_shell;

// The colours the shell writes for its terminals; without that file, the ones of the window.
void termColors() {
    const auto rgb = [](const Color& c) { const auto byte = [](double v) { return static_cast<uint8_t>(std::lround(std::clamp(v, 0.0, 1.0) * 255)); }; return t3r::Rgb{false, byte(c.r), byte(c.g), byte(c.b)}; };
    t3r::Palette& p = g_shell.palette;
    g_shell.bg = color("surface_container_lowest");
    g_shell.cursor = color("primary");
    p.fg = rgb(color("on_surface"));
    p.bg = rgb(g_shell.bg);
    const char* names[] = {"surface_container_highest", "error", "primary", "tertiary", "primary", "tertiary", "secondary", "on_surface_variant"};
    for (size_t i = 0; i < 16; i++) p.ansi[i] = rgb(color(names[i % 8]));
    std::ifstream f(envDir("XDG_STATE_HOME", homeDir() + "/.local/state") + "/quickshell/user/generated/terminal/kitty-theme.conf");
    for (std::string line; std::getline(f, line);) {
        std::istringstream in(line);
        std::string key, hex;
        if (!(in >> key >> hex) || hex.size() != 7 || hex[0] != '#') continue;
        const unsigned v = static_cast<unsigned>(std::strtoul(hex.c_str() + 1, nullptr, 16));
        const t3r::Rgb c{false, static_cast<uint8_t>(v >> 16), static_cast<uint8_t>(v >> 8), static_cast<uint8_t>(v)};
        const Color as{c.r / 255.0, c.g / 255.0, c.b / 255.0};
        if (key == "background") { p.bg = c; g_shell.bg = as; }
        else if (key == "foreground") p.fg = c;
        else if (key == "cursor") g_shell.cursor = as;
        else if (key.rfind("color", 0) == 0 && std::isdigit(static_cast<unsigned char>(key[5]))) {
            const int n = std::atoi(key.c_str() + 5);
            if (n < 16) p.ansi[static_cast<size_t>(n)] = c; else if (n < 256) p.extra[n] = c;
        }
    }
}
bool termSelected(int line, int col) {
    if (g_shell.l0 < 0) return false;
    auto a = std::pair(g_shell.l0, g_shell.c0), b = std::pair(g_shell.l1, g_shell.c1);
    if (b < a) std::swap(a, b);
    const auto at = std::pair(line, col);
    return a != b && at >= a && at <= b;
}
void drawTerminal(cairo_t* cr, const Rect& box) {
    g_shell.box = box;
    g_shell.inner = {box.x + 14, box.y + 12, box.w - 28, box.h - 24};
    src(cr, g_shell.bg);
    rrect(cr, box.x, box.y, box.w, box.h, 20);
    cairo_fill(cr);
    if (g.focus == 5) { src(cr, color("primary"), 0.55); cairo_set_line_width(cr, 1.5); rrect(cr, box.x + 0.75, box.y + 0.75, box.w - 1.5, box.h - 1.5, 19); cairo_stroke(cr); }
    hot(box, TermArea);
    hot({box.x, box.y - 10, box.w, 12}, TermEdge);
    PangoLayout* layout = pango_cairo_create_layout(cr);
    PangoFontDescription* fonts[2];
    for (int i = 0; i < 2; i++) {
        fonts[i] = pango_font_description_from_string("JetBrainsMono Nerd Font Mono,JetBrains Mono,Hack,DejaVu Sans Mono,Monospace");
        pango_font_description_set_absolute_size(fonts[i], 14 * PANGO_SCALE);
        if (i) pango_font_description_set_weight(fonts[i], PANGO_WEIGHT_BOLD);
    }
    pango_layout_set_font_description(layout, fonts[0]);
    pango_layout_set_text(layout, "MMMMMMMMMMMMMMMMMMMM", -1);
    PangoRectangle logical;
    pango_layout_get_extents(layout, nullptr, &logical);
    g_shell.charW = logical.width / 20.0 / PANGO_SCALE;
    g_shell.lineH = std::ceil(logical.height / static_cast<double>(PANGO_SCALE));
    const int rows = std::max(2, static_cast<int>(g_shell.inner.h / g_shell.lineH)), cols = std::max(20, static_cast<int>(g_shell.inner.w / g_shell.charW));
    if (!g_shell.session) {
        termColors();
        g_shell.folder = g_shell.shown = pane().cwd;
        g_shell.ready = false;
        g_shell.session = std::make_unique<t3r::Session>(rows, cols, haveTool("fish") ? std::vector<std::string>{"fish"} : std::vector<std::string>{}, pane().cwd, g_shell.palette);
    }
    t3r::Session& s = *g_shell.session;
    if (s.rows() != rows || s.cols() != cols) s.resize(rows, cols);
    g_shell.back = std::clamp(g_shell.back, 0, s.scrollback());
    const int base = s.totalLines() - rows - g_shell.back;
    const t3r::Cursor cur = s.cursor();
    const auto rgb = [](const t3r::Rgb& c, const Color& fallback) { return c.isDefault ? fallback : Color{c.r / 255.0, c.g / 255.0, c.b / 255.0}; };
    const Color ink = rgb(g_shell.palette.fg, color("on_surface"));
    for (int r = 0; r < rows; r++) {
        const double y = g_shell.inner.y + r * g_shell.lineH;
        std::string run;
        double runX = 0;
        Color runInk;
        bool runBold = false;
        const auto flush = [&] {
            if (run.empty()) return;
            pango_layout_set_font_description(layout, fonts[runBold]);
            pango_layout_set_text(layout, run.c_str(), -1);
            src(cr, runInk);
            cairo_move_to(cr, runX, y);
            pango_cairo_show_layout(cr, layout);
            run.clear();
        };
        for (int c = 0; c < cols; c++) {
            const t3r::Cell cell = s.cell(base + r, c);
            if (cell.ch == t3r::kNoGlyph) continue;
            Color fg = rgb(cell.fg, ink), bg = rgb(cell.bg, g_shell.bg);
            const bool cursor = g_shell.back == 0 && cur.visible && r == cur.row && c == cur.col, selected = termSelected(base + r, c);
            if (cell.flags & t3r::Reverse) std::swap(fg, bg);
            if (selected) { bg = color("secondary_container"); fg = color("on_secondary_container"); }
            if (cursor && g.focus == 5 && g.caretOn) { bg = g_shell.cursor; fg = g_shell.bg; }
            const double x = g_shell.inner.x + c * g_shell.charW, w = cell.width * g_shell.charW;
            if (!cell.bg.isDefault || (cell.flags & t3r::Reverse) || selected || (cursor && g.focus == 5 && g.caretOn)) { src(cr, bg); cairo_rectangle(cr, x, y, w, g_shell.lineH); cairo_fill(cr); }
            if (cursor && g.focus != 5) { src(cr, g_shell.cursor); cairo_set_line_width(cr, 1); cairo_rectangle(cr, x + 0.5, y + 0.5, w - 1, g_shell.lineH - 1); cairo_stroke(cr); }
            if ((cell.ch == ' ' && !cell.combining) || (cell.flags & t3r::Conceal)) { flush(); continue; }
            const bool bold = cell.flags & t3r::Bold, plain = cell.ch < 0x80 && !cell.combining;
            if (!run.empty() && (!plain || bold != runBold || fg.r != runInk.r || fg.g != runInk.g || fg.b != runInk.b)) flush();
            if (run.empty()) { runX = x; runInk = fg; runBold = bold; }
            t3r::appendUtf8(run, cell.ch);
            if (cell.combining) t3r::appendUtf8(run, cell.combining);
            if (!plain) flush();  // (only plain letters are sure to be one cell wide in this font)
            if (cell.flags & t3r::Underline) { src(cr, fg); cairo_rectangle(cr, x, y + g_shell.lineH - 2, w, 1); cairo_fill(cr); }
        }
        flush();
    }
    for (auto* font : fonts) pango_font_description_free(font);
    g_object_unref(layout);
}
#endif
