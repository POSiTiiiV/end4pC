// The Presets section of Settings > Appearance: the small drawing of a preset (its bar, frame, dock, windows and colors) and the community list.
struct PresetMock {
    Color surface, container, text, primary, secondary, tertiary, frame, bar;
    std::string style, pos, ws, group;
    int frameW = 0, opacity = 100, islandR = 50, notchW = 85, winR = 18, gap = 5, border = 1;
    bool light = false, dock = false, dockHug = false, island = false, barBg = true;
    Color active;
    std::vector<std::string> lanes[3];
};
std::string jsonObjectSlice(const std::string& text, const char* key) {
    const size_t k = text.find(std::string("\"") + key + "\"");
    const size_t a = k == std::string::npos ? k : text.find('{', k);
    if (a == std::string::npos) return {};
    int depth = 0;
    bool inStr = false;
    for (size_t i = a; i < text.size(); i++) {
        const char c = text[i];
        if (inStr) {
            if (c == '\\' && i + 1 < text.size()) i++;
            else if (c == '"') inStr = false;
        } else if (c == '"') inStr = true;
        else if (c == '{') depth++;
        else if (c == '}' && --depth == 0) return text.substr(a, i - a + 1);
    }
    return text.substr(a);
}
std::vector<std::string> presetLane(const std::string& obj, const char* lane) {
    std::vector<std::string> out;
    const size_t k = obj.find(std::string("\"") + lane + "\""), a = k == std::string::npos ? k : obj.find('[', k), b = a == std::string::npos ? a : obj.find(']', a);
    if (b == std::string::npos) return out;
    for (size_t q = obj.find('"', a); q < b; q = obj.find('"', q + 1)) {
        const size_t e = obj.find('"', q + 1);
        if (e == std::string::npos || e > b) break;
        out.push_back(obj.substr(q + 1, e - q - 1));
        q = e;
    }
    return out;
}
// What a preset leaves out is drawn as it is now, because it stays as it is when the preset is applied.
PresetMock presetMock(const std::string& t) {
    PresetMock m;
    auto str = [&](const char* key) { std::string v; if (!jsonValue(t, key, v)) v = g.val[key]; return v; };
    auto num = [&](const char* key) { return std::atoi(str(key).c_str()); };
    m.light = str("colorMode") == "light";
    const std::string theme = str("theme"), ui = str("uiBackground");
    std::string scheme;
    if (!theme.empty() && theme.find('/') == std::string::npos) {
        scheme = readFile(themesDir() + "/" + theme + ".json");
        if (scheme.empty()) scheme = readFile(projectDir() + "/schemes/" + theme + ".json");
    }
    if (const size_t at = scheme.find(m.light ? "\"light\"" : "\"dark\""); at != std::string::npos) {
        const std::string part = scheme.substr(at);
        auto accent = [&](const char* key, const char* slot) {
            std::string name = str(key);
            if (part.find("\"" + name + "\"") == std::string::npos || name.empty()) name = jsonString(scheme, slot, "");
            return hexColor(jsonString(part, name, "#808080"));
        };
        m.primary = accent("themePrimary", "primary"); m.secondary = accent("themeSecondary", "secondary"); m.tertiary = accent("themeTertiary", "tertiary");
        m.surface = hexColor(jsonString(part, "surface", "#202020")); m.container = hexColor(jsonString(part, "surface_container_high", "#303030")); m.text = hexColor(jsonString(part, "on_surface", "#ffffff"));
    } else {  // from the wallpaper: the colors of now, moved the way the scheme moves them
        const std::string kind = str("colorScheme");
        double h, s, v, r, gr, b;
        const Color p = g.color("primary");
        rgb2hsv(p.r, p.g, p.b, h, s, v);
        s = kind == "scheme-monochrome" ? 0 : kind == "scheme-neutral" ? 0.15 : kind == "scheme-vibrant" || kind == "scheme-rainbow" ? 0.62 : kind == "scheme-expressive" ? 0.5 : 0.38;
        auto tone = [&](double turn, double sat, double val) { hsv2rgb(std::fmod(h + turn, 360), sat, val, r, gr, b); return Color{r, gr, b}; };
        const double t1 = kind == "scheme-expressive" ? 200 : kind == "scheme-vibrant" ? 25 : 0, t2 = kind == "scheme-expressive" ? 320 : 60, up = m.light ? 1.35 : 1, val = m.light ? 0.55 : 0.95;
        m.primary = tone(0, std::min(1.0, s * up), val); m.secondary = tone(t1, s * 0.6, m.light ? 0.5 : 0.85); m.tertiary = tone(t2, s * 0.9, m.light ? 0.52 : 0.92);
        m.surface = m.light ? tone(0, s * 0.06, 0.98) : tone(0, s * 0.3, 0.09); m.container = m.light ? tone(0, s * 0.14, 0.91) : tone(0, s * 0.3, 0.18); m.text = m.light ? tone(0, s * 0.3, 0.12) : tone(0, s * 0.05, 0.92);
    }
    if (ui == "oled" && !m.light) { m.surface = {0, 0, 0}; m.container = mix(m.container, {0, 0, 0}, 0.6); }
    if (ui == "white" && m.light) m.surface = {1, 1, 1};
    const std::string fc = str("frameColor");
    m.frame = fc == "black" || fc.empty() ? Color{0, 0, 0} : fc == "surface" ? m.surface : fc == "surface_container" ? mix(m.surface, m.container, 0.5) : fc == "primary" ? m.primary
            : fc == "secondary" ? m.secondary : fc == "tertiary" ? m.tertiary : mix(fc[0] == 't' ? m.tertiary : fc[0] == 's' ? m.secondary : m.primary, m.surface, 0.35);
    m.style = str("barStyle"); m.pos = str("barPosition"); m.group = str("groupStyle"); m.ws = str("workspaceStyle");
    m.frameW = num("frame"); m.opacity = num("barOpacity"); m.islandR = num("islandRounding"); m.notchW = num("notchWidth");
    m.barBg = str("barBackground") != "0";
    m.bar = m.frameW && num("barFollowsFrame") ? m.frame : m.surface;
    if (m.frameW && num("barFollowsFrame")) m.opacity = 100;
    m.dock = num("dock"); m.dockHug = num("dockHug");
    m.island = num("dynamicIsland") && (m.style == "island" || m.style == "split");
    const bool side = m.pos == "left" || m.pos == "right";
    const std::string lay = jsonObjectSlice(t, side ? "sideLayout" : "layout");
    for (int k = 0; k < 3; k++) if (!lay.empty()) m.lanes[k] = presetLane(lay, k == 0 ? "left" : k == 1 ? "center" : "right");
    if (lay.empty()) { m.lanes[0] = {"workspaces"}; m.lanes[2] = {"network", "clock"}; }
    if (m.island) m.lanes[1].clear();
    m.active = mix(m.primary, m.surface, 0.6);
    if (const std::string part = jsonObjectSlice(t, "_hypr"); !part.empty()) {
        std::string v;
        if (jsonValue(part, "rounding", v)) m.winR = std::atoi(v.c_str());
        if (jsonValue(part, "gapsOut", v)) m.gap = std::atoi(v.c_str());
        if (jsonValue(part, "border", v)) m.border = std::atoi(v.c_str());
        if (jsonValue(part, "active", v) && v.size() >= 7) m.active = hexColor(v.substr(0, 7));
    }
    return m;
}

// A desktop of 640 x 360 drawn at any size: one unit of it is about three pixels of a real screen.
void drawPresetMock(cairo_t* cr, const PresetMock& m, double px, double py, double pw, double ph) {
    constexpr double W = 640, H = 360;
    cairo_save(cr);
    cairo_translate(cr, px, py);
    cairo_scale(cr, pw / W, ph / H);
    cairo_pattern_t* sky = cairo_pattern_create_linear(0, 0, W, H);
    const Color a = mix(m.primary, m.light ? Color{1, 1, 1} : m.surface, m.light ? 0.45 : 0.5), b = mix(m.tertiary, m.light ? Color{1, 1, 1} : m.surface, m.light ? 0.3 : 0.28);
    cairo_pattern_add_color_stop_rgb(sky, 0, a.r, a.g, a.b);
    cairo_pattern_add_color_stop_rgb(sky, 1, b.r, b.g, b.b);
    cairo_rectangle(cr, 0, 0, W, H);
    cairo_set_source(cr, sky);
    cairo_fill(cr);
    cairo_pattern_destroy(sky);

    const bool side = m.pos == "left" || m.pos == "right", airy = m.style == "float" || m.style == "island";
    const double th = 34, fr = m.frameW * 1.1, bar = th + fr + (airy ? 6 : 0), gap = 4 + m.gap * 0.8;
    {  // two windows beside each other
        const double x0 = (m.pos == "left" ? bar : fr) + gap, x1 = W - (m.pos == "right" ? bar : fr) - gap, y0 = (m.pos == "top" || m.pos.empty() ? bar : fr) + gap, y1 = H - (m.pos == "bottom" ? bar : fr) - gap - (m.dock ? 52 : 0);
        const double split = x0 + (x1 - x0) * 0.56, wr = std::min(40.0, m.winR * 1.1);
        for (int k = 0; k < 2; k++) {
            const double x = k ? split + gap / 2 : x0, w = (k ? x1 : split - gap / 2) - x, h = y1 - y0;
            rrect(cr, x, y0, w, h, wr);
            src(cr, m.surface, 0.94);
            cairo_fill(cr);
            if (m.border > 0) {
                rrect(cr, x + 1, y0 + 1, w - 2, h - 2, wr);
                src(cr, k ? m.container : m.active);
                cairo_set_line_width(cr, 1.5 + m.border);
                cairo_stroke(cr);
            }
            for (int l = 0; l < 4; l++) {
                rrect(cr, x + 26, y0 + 30 + l * 26, (w - 52) * (l == 0 ? 0.45 : l == 3 ? 0.6 : 0.9), 11, 5.5);
                src(cr, l == 0 ? (k ? m.tertiary : m.primary) : m.text, l == 0 ? 1 : 0.24);
                cairo_fill(cr);
            }
        }
    }
    if (m.frameW > 0) {
        cairo_new_path(cr);
        cairo_rectangle(cr, 0, 0, W, H);
        cairo_new_sub_path(cr);
        rrect(cr, fr, fr, W - 2 * fr, H - 2 * fr, 18);
        cairo_set_fill_rule(cr, CAIRO_FILL_RULE_EVEN_ODD);
        src(cr, m.frame);
        cairo_fill(cr);
        cairo_set_fill_rule(cr, CAIRO_FILL_RULE_WINDING);
    }
    // The bar is drawn as if it were on top; the matrix turns it to its edge.
    const double L = side ? H : W;
    cairo_save(cr);
    cairo_matrix_t turn;
    if (m.pos == "left") cairo_matrix_init(&turn, 0, 1, 1, 0, 0, 0);
    else if (m.pos == "right") cairo_matrix_init(&turn, 0, 1, -1, 0, W, 0);
    else if (m.pos == "bottom") cairo_matrix_init(&turn, 1, 0, 0, -1, 0, H);
    else cairo_matrix_init_identity(&turn);
    cairo_transform(cr, &turn);
    const double top = fr + (airy ? 6 : 0), midY = top + th / 2, alpha = std::max(0.25, m.opacity / 100.0);
    auto wide = [&](const std::string& id) { return id == "workspaces" ? 78.0 : id == "media" ? 74.0 : id == "clock" ? 40.0 : id == "resources" ? 46.0 : id == "activewindow" ? 60.0 : id == "divider" ? 4.0 : id == "visualizer" ? 34.0 : 16.0; };
    auto laneW = [&](int k) { double w = 0; for (const auto& id : m.lanes[k]) w += wide(id) + 10; return std::max(0.0, w - 10); };
    double at[3] = {top + 14, (L - laneW(1)) / 2, L - top - 14 - laneW(2)};
    const bool notch = m.style == "notch" && !side;
    const double nw = notch ? std::max(L * m.notchW / 100, laneW(0) + laneW(1) + laneW(2) + 80) : L;
    if (notch) { at[0] = (L - nw) / 2 + 22; at[2] = (L + nw) / 2 - 22 - laneW(2); }
    if (m.barBg) {
        src(cr, m.bar, alpha);
        auto hang = [&](double x, double w, bool earL, bool earR) {  // a piece that hangs from the edge, with an ear where it does not touch the side
            const double r = 15, y1 = top + th;
            cairo_new_path(cr);
            cairo_move_to(cr, x - (earL ? r : 0), fr);
            if (earL) cairo_curve_to(cr, x - r / 2, fr, x, fr + r / 2, x, fr + r);
            if (earL) { cairo_line_to(cr, x, y1 - r); cairo_curve_to(cr, x, y1 - r / 2, x + r / 2, y1, x + r, y1); }
            else cairo_line_to(cr, x, y1);
            if (earR) { cairo_line_to(cr, x + w - r, y1); cairo_curve_to(cr, x + w - r / 2, y1, x + w, y1 - r / 2, x + w, y1 - r); cairo_line_to(cr, x + w, fr + r); cairo_curve_to(cr, x + w, fr + r / 2, x + w + r / 2, fr, x + w + r, fr); }
            else { cairo_line_to(cr, x + w, y1); cairo_line_to(cr, x + w, fr); }
            cairo_close_path(cr);
            cairo_fill(cr);
        };
        if (m.style == "float") { rrect(cr, fr + 8, top, L - 2 * fr - 16, th, 15); cairo_fill(cr); }
        else if (m.style == "island" && !side) {
            for (int k = 0; k < 3; k++) if (laneW(k) > 0) { rrect(cr, at[k] - 10, top, laneW(k) + 20, th, th * m.islandR / 100); cairo_fill(cr); }
        }
        else if (notch) hang((L - nw) / 2, nw, true, true);
        else if (m.style == "split" && !side) { hang(fr, at[0] - fr + laneW(0) + 16, false, true); hang(at[2] - 16, L - fr - at[2] + 16, true, false); if (!m.island && laneW(1) > 0) hang(at[1] - 16, laneW(1) + 32, true, true); }
        else {
            cairo_rectangle(cr, fr, fr, L - 2 * fr, th);
            cairo_fill(cr);
            if (m.style == "hug") for (int k = 0; k < 2; k++) {
                const double x = k ? L - fr : fr, s = k ? -1 : 1, y = fr + th;
                cairo_move_to(cr, x, y); cairo_line_to(cr, x + s * 18, y); cairo_curve_to(cr, x + s * 8, y, x, y + 8, x, y + 18); cairo_close_path(cr); cairo_fill(cr);
            }
        }
    }
    if (m.island) {
        const double y = m.style == "split" ? fr : top;
        rrect(cr, L / 2 - 48, y, 96, th, th / 2);
        src(cr, m.bar, alpha); cairo_fill(cr);
        cairo_arc(cr, L / 2 - 32, y + th / 2, 9, 0, 2 * M_PI); src(cr, m.tertiary); cairo_fill(cr);
        for (int k = 0; k < 6; k++) { const double h = 6 + 5 * ((k * 5) % 4); rrect(cr, L / 2 - 12 + k * 9, y + (th - h) / 2, 5, h, 2.5); src(cr, m.primary); cairo_fill(cr); }
    }
    for (int k = 0; k < 3; k++) {
        double x = at[k];
        const bool cells = m.group == "pills" || m.group == "separated";
        if (m.group == "pills" && laneW(k) > 0) { rrect(cr, x - 7, midY - 13, laneW(k) + 14, 26, 13); src(cr, m.container); cairo_fill(cr); }
        for (size_t n = 0; n < m.lanes[k].size(); n++) {
            const std::string& id = m.lanes[k][n];
            const double w = wide(id);
            if (m.group == "separated" && id != "divider") { rrect(cr, x - 4, midY - 13, w + 8, 26, 13); src(cr, m.container); cairo_fill(cr); }
            if (id == "workspaces") {
                const double dot = m.ws == "gnome" || m.ws == "bar" ? 9 : 16, dh = m.ws == "bar" ? 5 : dot, r = m.ws == "default" ? 4 : dh / 2;
                rrect(cr, x, midY - dh / 2, 30, dh, r); src(cr, m.primary); cairo_fill(cr);
                for (int d = 0; d < (dot > 10 ? 2 : 3); d++) { rrect(cr, x + 36 + d * (dot + 5), midY - dh / 2, dot, dh, r); src(cr, m.text, 0.35); cairo_fill(cr); }
            } else if (id == "clock") {
                rrect(cr, x, midY - 6, w, 12, 5); src(cr, m.text, 0.9); cairo_fill(cr);
            } else if (id == "media") {
                rrect(cr, x, midY - 9, 18, 18, 9); src(cr, m.tertiary); cairo_fill(cr);
                rrect(cr, x + 24, midY - 4, w - 24, 8, 4); src(cr, m.text, 0.55); cairo_fill(cr);
            } else if (id == "resources") {
                for (int d = 0; d < 3; d++) { cairo_new_sub_path(cr); cairo_arc(cr, x + 7 + d * 16, midY, 5.5, 0, 2 * M_PI); src(cr, d == 0 ? m.primary : d == 1 ? m.secondary : m.tertiary); cairo_set_line_width(cr, 3); cairo_stroke(cr); }
            } else if (id == "divider") {
                cairo_arc(cr, x + 2, midY, 2, 0, 2 * M_PI); src(cr, m.text, 0.4); cairo_fill(cr);
            } else if (id == "visualizer") {
                for (int d = 0; d < 5; d++) { const double h = 5 + 4 * ((d * 3) % 4); rrect(cr, x + d * 7, midY - h / 2, 4, h, 2); src(cr, m.secondary); cairo_fill(cr); }
            } else {
                rrect(cr, x, midY - 6, w, 12, id == "activewindow" ? 5 : 6); src(cr, n == 0 && k == 0 && !cells ? m.primary : m.text, n == 0 && k == 0 && !cells ? 1 : 0.6); cairo_fill(cr);
            }
            x += w + 10;
        }
    }
    cairo_restore(cr);
    if (m.dock) {
        const double w = 250, h = 44, y = H - fr - h - (m.dockHug ? 0 : 7), x = (W - w) / 2;
        rrect(cr, x, y, w, h + (m.dockHug ? 20 : 0), 16);
        src(cr, m.bar, alpha); cairo_fill(cr);
        const Color tint[6] = {m.primary, m.secondary, m.tertiary, m.container, m.primary, m.secondary};
        for (int k = 0; k < 6; k++) { rrect(cr, x + 12 + k * 39, y + 7, 30, 30, 10); src(cr, tint[k]); cairo_fill(cr); }
    }
    cairo_restore(cr);
}

// ------------------------------------------------------------------ the community list
constexpr double kCommTextH = 56, kCommGap = 10, kCommMinW = 250;
std::vector<std::pair<std::string, std::string>> g_community;  // name, author
std::future<std::string> g_communityJob;
std::string g_communityAdding;  // the one being downloaded

std::string presetsCmd(const std::string& args) { return "python3 -I " + shq(scriptPath("presets.py")) + " " + args + " 2>&1"; }
void communityRun(const std::string& name) {  // "": the list
    if (g_communityJob.valid()) return;
    g_communityAdding = name;
    g_communityNote = i18n::tr(name.empty() ? "Loading the list..." : "Downloading...");
    g_communityJob = std::async(std::launch::async, [name] { return runCapture(presetsCmd(name.empty() ? "--community" : "--import " + shq(name))); });
    g.dirty = true;
}
void communityPicsPoll();
void communityPoll() {
    communityPicsPoll();
    if (!g_communityJob.valid() || g_communityJob.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    const auto lines = linesOf(g_communityJob.get());
    g_communityNote.clear();
    const bool failed = lines.empty() || lines[0].compare(0, 13, "not imported:") == 0 || lines[0].compare(0, 8, "no list:") == 0;
    if (failed) g_communityNote = lines.empty() ? i18n::tr("It did not work.") : lines[0];
    else if (g_communityAdding.empty()) {
        g_community.clear();
        g_communityReady = true;
        for (const auto& l : lines) if (const auto f = splitOn(l, '\t'); f.size() > 1) g_community.push_back({f[0], f[1]});
    } else {
        g_communityNote = std::string(i18n::tr("Added to your presets:")) + " " + lines[0] + ".";
        if (lines.size() > 1) g_communityNote += std::string(" ") + i18n::tr("Not carried over:");
        for (size_t k = 1; k < lines.size(); k++) g_communityNote += (k > 1 ? "; " : " ") + lines[k];
        loadPresets();
    }
    g_communityAdding.clear();
    g.dirty = true;
}
// The preview of a preset: downloaded when its card comes on screen, a few at a time, and kept small (the originals are 1 to 4 MB).
using CommunityPic = std::shared_ptr<cairo_surface_t>;
constexpr int kPreviewW = 480, kPreviewH = 270;
std::map<std::string, CommunityPic> g_communityPics;  // (nullptr: it did not work, not tried again until the window opens again)
std::map<std::string, std::future<CommunityPic>> g_communityPicJobs;
bool communityPicsLoading() { return !g_communityPicJobs.empty(); }
CommunityPic communityPic(const std::string& name) {  // (on a thread of its own)
    // shortcut: a preview replaced later by its author stays the old one here, compare the "updated" of the list if that matters
    const std::string small = cachePath() + "/community-previews/" + name + ".png";
    if (access(small.c_str(), F_OK) != 0) {
        std::string full = runCapture("python3 -I " + shq(scriptPath("presets.py")) + " --preview " + shq(name) + " 2>/dev/null");
        while (!full.empty() && full.back() == '\n') full.pop_back();
        if (full.empty()) return nullptr;
        int w = 0, h = 0;
        const bool sane = gdk_pixbuf_get_file_info(full.c_str(), &w, &h) && w <= 8192 && h <= 8192;
        cairo_surface_t* pic = sane ? coverSurface(full, kPreviewW, kPreviewH) : nullptr;
        unlink(full.c_str());
        if (!pic) return nullptr;
        if (cairo_surface_write_to_png(pic, (small + ".part").c_str()) == CAIRO_STATUS_SUCCESS) std::rename((small + ".part").c_str(), small.c_str());
        return CommunityPic(pic, cairo_surface_destroy);
    }
    cairo_surface_t* pic = coverSurface(small, kPreviewW, kPreviewH);
    return pic ? CommunityPic(pic, cairo_surface_destroy) : nullptr;
}
void communityPicWant(const std::string& name) {
    if (g_communityPicJobs.size() >= 4 || g_communityPicJobs.count(name)) return;
    std::packaged_task<CommunityPic()> job([name] { return communityPic(name); });
    g_communityPicJobs[name] = job.get_future();
    std::thread(std::move(job)).detach();  // (closing the window does not wait for a download)
}
void communityPicsPoll() {
    std::erase_if(g_communityPicJobs, [](auto& j) {
        if (j.second.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return false;
        g_communityPics[j.first] = j.second.get();
        g.dirty = true;
        return true;
    });
}
std::vector<std::pair<std::string, std::string>> communityShown() {
    const bool typing = g.focusRow >= 0 && g.pages[g.page].rows[g.focusRow].key == "communitySearch";
    std::string q = typing ? g.edit : g.val["communitySearch"];
    auto low = [](std::string s) { for (char& c : s) c = c == '_' ? ' ' : static_cast<char>(std::tolower(static_cast<unsigned char>(c))); return s; };
    q = low(q);
    auto out = g_community;
    std::erase_if(out, [&](const auto& p) { return low(p.first + " " + p.second).find(q) == std::string::npos; });
    return out;
}
int communityCols(double w) { return std::max(1, static_cast<int>((w + kCommGap) / (kCommMinW + kCommGap))); }
double communityPicH(double w) { const int cols = communityCols(w); return std::round((w - (cols - 1) * kCommGap) / cols * kPreviewH / kPreviewW); }
double communityHeight(RowLayout& rl, const Row& r, double w) {
    double tw = 0, dh = 0;
    measure(g_communityNote.empty() ? descOf(r) : g_communityNote, 12.5, false, w, tw, dh);
    rl.textH = dh;
    const int cols = communityCols(w), n = static_cast<int>(communityShown().size());
    return 22 + dh + 16 + (n ? (n + cols - 1) / cols * (communityPicH(w) + kCommTextH + kCommGap) - kCommGap : 40) + 22;
}
void drawCommunity(cairo_t* cr, const RowLayout& rl, const Row& r, int row, double oy, bool live) {
    const double w = cardW() - 2 * kPadX;
    const Color variant = g.color("on_surface_variant"), onSurface = g.color("on_surface"), primary = g.color("primary"), chip = g.color("surface_container_highest");
    text(cr, g_communityNote.empty() ? descOf(r) : g_communityNote, kPadX, rl.y + oy + 22, 12.5, false, g_communityNote.empty() ? variant : primary, w);
    const double gy = rl.y + 22 + rl.textH + 16;
    const auto shown = communityShown();
    if (shown.empty()) { text(cr, i18n::tr("Nothing found."), kPadX, gy + oy + 8, 14, false, variant, w); return; }
    const int cols = communityCols(w);
    const double cw = (w - (cols - 1) * kCommGap) / cols, picH = communityPicH(w), ch = picH + kCommTextH;
    for (int k = 0; k < static_cast<int>(shown.size()); k++) {
        const double x = kPadX + (k % cols) * (cw + kCommGap), y0 = gy + (k / cols) * (ch + kCommGap), y = y0 + oy;
        if (y > cardH() || y + ch < 0) { if (live) g.hits.push_back({{x, y0, cw, ch}, row, k, CommunityList}); continue; }
        bool hot = false;
        if (live) { hot = g.hoverHit == static_cast<int>(g.hits.size()); g.hits.push_back({{x, y0, cw, ch}, row, k, CommunityList}); }
        const bool have = std::any_of(g_presets.begin(), g_presets.end(), [&](const PresetInfo& p) { return p.imported == shown[k].first; });
        rrect(cr, x, y, cw, ch, 18);
        src(cr, hot ? mix(primary, chip, 0.12) : chip);
        cairo_fill(cr);
        const auto pic = g_communityPics.find(shown[k].first);
        if (pic == g_communityPics.end()) communityPicWant(shown[k].first);
        if (pic != g_communityPics.end() && pic->second) {
            cairo_save(cr);
            rrect(cr, x, y, cw, ch, 18);
            cairo_clip(cr);
            cairo_rectangle(cr, x, y, cw, picH);
            cairo_translate(cr, x, y);
            cairo_scale(cr, cw / kPreviewW, picH / kPreviewH);
            cairo_set_source_surface(cr, pic->second.get(), 0, 0);
            cairo_pattern_set_extend(cairo_get_source(cr), CAIRO_EXTEND_PAD);  // (no see-through line along the edges when it is scaled)
            cairo_fill(cr);
            cairo_restore(cr);
        } else icon(cr, pic == g_communityPics.end() ? "gallery-minimalistic" : "gallery-remove", x + cw / 2 - 16, y + picH / 2 - 16, 32, variant);
        std::string name = shown[k].first;
        for (char& c : name) if (c == '_') c = ' ';
        textFit(cr, name, x + 16, y + picH + 9, cw - 62, 14, true, onSurface, 1);
        textFit(cr, shown[k].second, x + 16, y + picH + 30, cw - 62, 11.5, false, variant, 1);
        icon(cr, g_communityAdding == shown[k].first ? "hourglass" : have ? "check-circle" : "download-minimalistic", x + cw - 38, y + picH + (kCommTextH - 22) / 2, 22, have || hot ? primary : variant, have);
    }
}
