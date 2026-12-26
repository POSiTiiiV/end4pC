// The key bind cheatsheet (Super+/): every bind in use, by section, in columns; typing filters them. scripts/cheatsheet.py gives the lines.
struct CheatRow { std::string text; std::vector<std::string> keys; };
struct CheatSection { std::string name; std::vector<CheatRow> rows; };
struct Cheatsheet {
    wl_surface* surface = nullptr;
    hidpi::SurfaceScale scale;
    zwlr_layer_surface_v1* layer = nullptr;
    bool configured = false, over = false;
    int w = 0, h = 0;
    double scroll = 0, maxScroll = 0;
    Rect card;
    std::string query;
    std::vector<CheatSection> sections;
};
Cheatsheet g_cheat;

std::vector<std::string> cheatSplit(const std::string& s, const std::string& by) {
    std::vector<std::string> out;
    size_t from = 0, at;
    while ((at = s.find(by, from)) != std::string::npos) { out.push_back(s.substr(from, at - from)); from = at + by.size(); }
    out.push_back(s.substr(from));
    return out;
}

void cheatLoad() {
    g_cheat.sections.clear();
    std::istringstream in(captureArgv({"python3", "-I", scriptPath("cheatsheet.py")}));
    for (std::string line; std::getline(in, line);) {
        const std::vector<std::string> f = cheatSplit(line, "\t");
        if (f[0] == "section" && f.size() == 2) g_cheat.sections.push_back({f[1], {}});
        else if (f[0] == "bind" && f.size() == 3 && !g_cheat.sections.empty()) g_cheat.sections.back().rows.push_back({f[2], cheatSplit(f[1], " or ")});
    }
}

void drawCheatsheet(App& app) {
    Cheatsheet& S = g_cheat;
    if (!S.surface || !S.configured || S.w <= 0 || S.h <= 0) return;
    hidpi::Frame hf;
    if (!hidpi::begin(hf, S.w, S.h, S.scale.factor(), "end4pC-cheatsheet")) return;
    cairo_t* cr = mkcr(hf.surface);
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    cairo_set_source_rgba(cr, 0, 0, 0, 0.35);
    cairo_paint(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
    PangoLayout* L = pango_cairo_create_layout(cr);
    constexpr double kPad = 28, kHead = 84, kRow = 30, kGap = 32, kKey = 24;
    const Color ink = app.color("on_surface"), soft = app.color("on_surface_variant");
    S.card = {std::round((S.w - std::min(S.w * 0.9, 1560.0)) / 2), std::round((S.h - std::min(S.h * 0.86, 1000.0)) / 2), std::min(S.w * 0.9, 1560.0), std::min(S.h * 0.86, 1000.0)};
    roundedRect(cr, S.card.x, S.card.y, S.card.w, S.card.h, 32);
    setSource(cr, app.color("surface_container"), 0.98);
    cairo_fill(cr);
    clkText(cr, L, "Keybinds", 24, true, S.card.x + kPad, S.card.y + kHead / 2, ink, 1);
    const Rect box{S.card.x + S.card.w - kPad - 340, S.card.y + (kHead - 44) / 2, 340, 44};
    roundedRect(cr, box.x, box.y, box.w, box.h, 22);
    setSource(cr, app.color("surface_container_highest"));
    cairo_fill(cr);
    drawIcon(cr, "magnifer", box.x + 14, box.y + 12, 20, soft);
    clkText(cr, L, S.query.empty() ? "Type to filter" : S.query, 14, false, box.x + 44, box.y + 22, S.query.empty() ? soft : ink, 1, box.w - 60);

    const int columns = std::max(1, static_cast<int>((S.card.w - 2 * kPad + kGap) / 460));
    const double cw = (S.card.w - 2 * kPad + kGap) / columns - kGap, top = S.card.y + kHead, bottom = S.card.y + S.card.h - 16;
    cairo_save(cr);
    cairo_rectangle(cr, S.card.x, top, S.card.w, bottom - top);
    cairo_clip(cr);
    std::vector<double> filled(columns, 0);
    const std::string q = lowerCopy(S.query);
    for (const CheatSection& section : S.sections) {
        std::vector<const CheatRow*> rows;
        double height = 40 + kGap / 2;
        for (const CheatRow& r : section.rows) {
            std::string hay = section.name + " " + r.text;
            for (const std::string& k : r.keys) hay += " " + k;
            if (!q.empty() && lowerCopy(hay).find(q) == std::string::npos) continue;
            rows.push_back(&r);
            height += kRow * r.keys.size();
        }
        if (rows.empty()) continue;
        const int col = static_cast<int>(std::min_element(filled.begin(), filled.end()) - filled.begin());
        const double x = S.card.x + kPad + col * (cw + kGap);
        double y = top + filled[col] - S.scroll;
        filled[col] += height;
        if (y > bottom || y + height < top) continue;
        clkText(cr, L, section.name, 17, true, x, y + 18, app.color("primary"), 1);
        y += 40;
        for (const CheatRow* r : rows) {
            double widest = 0;
            for (size_t i = 0; i < r->keys.size(); i++) {
                double right = x + cw;
                const std::vector<std::string> caps = cheatSplit(r->keys[i], " + ");
                for (auto cap = caps.rbegin(); cap != caps.rend(); ++cap) {
                    const double w = std::max(kKey, clkTextWidth(L, *cap, 12, true) + 14.0);
                    right -= w;
                    roundedRect(cr, right, y + i * kRow + (kRow - kKey) / 2, w, kKey, 7);
                    setSource(cr, app.color("secondary_container"));
                    cairo_fill(cr);
                    clkText(cr, L, *cap, 12, true, right + (w - clkTextWidth(L, *cap, 12, true)) / 2, y + i * kRow + kRow / 2, app.color("on_secondary_container"), 1);
                    right -= 4;
                }
                if (i == 0) widest = x + cw - right;
            }
            clkText(cr, L, r->text, 13, false, x, y + kRow / 2, ink, 1, std::max(40.0, cw - widest - 10));
            y += kRow * r->keys.size();
        }
    }
    cairo_restore(cr);
    const double tallest = *std::max_element(filled.begin(), filled.end());
    if (tallest == 0) clkText(cr, L, S.sections.empty() ? "Hyprland gave no key binds" : "No key bind matches", 15, false, S.card.x + kPad, top + 20, soft, 1);
    S.maxScroll = std::max(0.0, tallest - (bottom - top));
    g_object_unref(L);
    cairo_destroy(cr);
    wl_buffer* buffer = hidpi::buffer(hf, app.shm);
    if (!buffer) return;
    wl_buffer_add_listener(buffer, &kConfirmBuffer, nullptr);
    hidpi::present(S.surface, buffer, hf, S.scale);
}

void closeCheatsheet() {
    Cheatsheet& S = g_cheat;
    if (!S.surface) return;
    if (S.layer) zwlr_layer_surface_v1_destroy(S.layer);
    hidpi::detach(S.scale);
    wl_surface_destroy(S.surface);
    S.surface = nullptr;
    S.layer = nullptr;
    S.configured = S.over = false;
}

void onCheatConfigure(void* d, zwlr_layer_surface_v1* layer, uint32_t serial, uint32_t w, uint32_t h) {
    zwlr_layer_surface_v1_ack_configure(layer, serial);
    g_cheat.w = static_cast<int>(w);
    g_cheat.h = static_cast<int>(h);
    g_cheat.configured = true;
    drawCheatsheet(*static_cast<App*>(d));
}
void onCheatClosed(void*, zwlr_layer_surface_v1*) { closeCheatsheet(); }
const zwlr_layer_surface_v1_listener kCheatListener = {onCheatConfigure, onCheatClosed};

void openCheatsheet(App& app) {
    Cheatsheet& S = g_cheat;
    if (S.surface || !app.compositor || !app.layerShell || !app.shm) return;
    cheatLoad();
    S.query.clear();
    S.scroll = 0;
    S.surface = wl_compositor_create_surface(app.compositor);
    attachScale(app, S.scale, S.surface, [&app] { drawCheatsheet(app); });
    S.layer = zwlr_layer_shell_v1_get_layer_surface(app.layerShell, S.surface, nullptr, ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY, "end4pC-cheatsheet");  // (no output: the screen in use)
    zwlr_layer_surface_v1_set_anchor(S.layer, ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP | ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM | ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT | ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
    zwlr_layer_surface_v1_set_exclusive_zone(S.layer, -1);
    zwlr_layer_surface_v1_set_keyboard_interactivity(S.layer, ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE);
    zwlr_layer_surface_v1_add_listener(S.layer, &kCheatListener, &app);
    wl_surface_commit(S.surface);
}

void cheatScroll(App& app, double by) {
    g_cheat.scroll = std::clamp(g_cheat.scroll + by, 0.0, g_cheat.maxScroll);
    drawCheatsheet(app);
}

void cheatKey(App& app, uint32_t key) {
    Cheatsheet& S = g_cheat;
    if (key == kKeyEsc) {
        if (S.query.empty()) { closeCheatsheet(); return; }
        S.query.clear();
    } else if (key == kKeyUp || key == kKeyDown) { cheatScroll(app, key == kKeyDown ? 90 : -90); return; }
    else if (key == KEY_PAGEUP || key == KEY_PAGEDOWN) { cheatScroll(app, (key == KEY_PAGEDOWN ? 0.8 : -0.8) * S.card.h); return; }
    else if (key == KEY_BACKSPACE) {
        while (!S.query.empty() && (static_cast<unsigned char>(S.query.back()) & 0xC0) == 0x80) S.query.pop_back();
        if (!S.query.empty()) S.query.pop_back();
    } else {
        char buf[16];
        const int n = app.xkbState ? xkb_state_key_get_utf8(app.xkbState, key + 8, buf, sizeof buf) : 0;
        if (n <= 0 || static_cast<unsigned char>(buf[0]) < 0x20 || buf[0] == 0x7f || S.query.size() > 60) return;
        S.query.append(buf, static_cast<size_t>(n));
    }
    S.scroll = 0;
    drawCheatsheet(app);
}
