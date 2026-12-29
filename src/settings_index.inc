// The "Index" look of Settings (settingsLook = index), after the settings of skwd-wall by liixini (MIT, see THIRD_PARTY.md): an index with a
// ruler and a sliding diamond, square corners, and every section of a page as a line of its own that says how it is set. The underlined values
// can be changed right there; Options folds the section open. The rows, their clicks and the search are those of the normal look.
bool g_folded = true;    // only the lines of the sections: none is open
double g_foldT = 1;      // 0..1: how far the open one has unfolded
double g_foldFrom = 0, g_foldTo = 0;  // the scroll position meanwhile
Clock::time_point g_foldStart;
bool g_link = false;     // the open menu belongs to a value in a line, not to a row
Rect g_linkAt;           // (page coordinates)

constexpr double kIxTop = 112, kIxDescW = 0.27, kIxBtnW = 104;
constexpr int kIxRow = -5, kIxGoto = 1000;  // Hit::row of a line; Hit::opt from here on: open the section of that row and show it
constexpr int kIxLink = -4;                 // Hit::opt of a value that opens a menu

double foldEase() { return 1 - std::pow(1 - g_foldT, 3); }

void diamondPath(cairo_t* cr, double cx, double cy, double r, double angle = 0) {
    cairo_new_sub_path(cr);
    for (int k = 0; k < 4; k++) cairo_line_to(cr, cx + r * std::cos(angle + k * M_PI / 2), cy + r * std::sin(angle + k * M_PI / 2));
    cairo_close_path(cr);
}

struct IxPiece { std::string text; int row = -1; double x = 0, y = 0, w = 0, h = 0; };  // row >= 0: a value that can be clicked
struct IxLine { std::string name, desc; std::vector<IxPiece> pieces; double y = 0, h = 0, descH = 0, titleH = 0, textH = 0; };

bool ixListed(const Row& r) {  // kinds with a value that fits in a menu
    return (r.kind == Choice || r.kind == Split || r.kind == StyleCards) && r.key != "lockScreens" && r.key != "hotCornerScreen" && r.key != "wallpaperPrimaryMonitor" && !r.opts.empty();
}
std::string ixValue(const Row& r) {
    if (r.kind == Toggle) return i18n::tr(valInt(r) ? "on" : "off");
    if (r.kind == Slider) return std::to_string(valInt(r)) + (r.unit.empty() ? "" : r.unit == "%" ? "%" : " " + r.unit);
    const std::string v = valStr(r);
    for (const auto& o : r.opts) if (o.first == v) return i18n::tr(o.second.c_str());
    return v.empty() ? "-" : v;
}
std::string ixLower(std::string s) {  // for the middle of a sentence; names and abbreviations stay as they are
    if (s.size() > 1 && std::none_of(s.begin() + 1, s.end(), [](unsigned char c) { return std::isupper(c); })) s[0] = static_cast<char>(std::tolower(static_cast<unsigned char>(s[0])));
    return s;
}

double ixTextX() { return kPadX + std::floor((cardW() - 2 * kPadX) * kIxDescW) + 28; }
IxLine ixLine(int pi, const std::string& name, bool open) {
    const Page& pg = g.pages[pi];
    IxLine L;
    L.name = name;
    int shown = 0, others = 0;
    for (size_t i = 0; i < pg.rows.size(); i++) {
        const Row& r = pg.rows[i];
        if (r.section != name || !rowAvailable(r)) continue;
        if (shown < 3 && (r.kind == Toggle || r.kind == Slider || (ixListed(r) && (r.key == "fontFamily" || ixValue(r) != "-")))) {
            const std::string title = i18n::tr(r.title.c_str());
            L.pieces.push_back({shown ? ixLower(title) : title});
            L.pieces.push_back({ixValue(r), static_cast<int>(i)});
            shown++;
        } else if (!r.title.empty() && others++ < 3) L.desc += (L.desc.empty() ? "" : ", ") + (L.desc.empty() ? std::string(i18n::tr(r.title.c_str())) : ixLower(i18n::tr(r.title.c_str())));
    }
    if (others > 3) L.desc += " +" + std::to_string(others - 3);
    const double x0 = ixTextX(), right = cardW() - kPadX - kIxBtnW - 24;
    double x = x0, y = 0, lineH = 0, w = 0;
    for (IxPiece& p : L.pieces) measure(p.text, 15, p.row >= 0, right - x0, p.w, p.h);
    for (size_t k = 0; k < L.pieces.size(); k++) {
        IxPiece& p = L.pieces[k];
        lineH = std::max(lineH, p.h);
        const double need = p.w + (p.row >= 0 ? 14 : 0);
        const double pair = p.row < 0 && need + 7 + L.pieces[k + 1].w + 14 <= right - x0 ? need + 7 + L.pieces[k + 1].w + 14 : need;  // (a name and its value stay together)
        if (x > x0 && x + pair > right) { x = x0; y += lineH + 8; }
        p.x = x;
        p.y = y;
        x += need + (p.row >= 0 ? 16 : 7);
    }
    L.textH = L.pieces.empty() ? 0 : y + lineH;
    measure(name, 17, true, x0 - kPadX - 28, w, L.titleH);
    if (!L.desc.empty() && !open) measure(L.desc, 12, false, x0 - kPadX - 28, w, L.descH);
    L.h = std::max({L.titleH + (L.descH > 0 ? 3 + L.descH : 0), L.textH, 36.0}) + 30;
    return L;
}

// The lines of a page. The rows of the open one come after line `open`; their height is added by layoutPage.
std::vector<IxLine> ixLines(int pi, int& open) {
    const auto names = sectionNames(g.pages[pi]);
    open = g_folded || pi != g.page ? -1 : chipIndex(pi);
    std::vector<IxLine> out;
    double y = kIxTop;
    for (size_t k = 0; k < names.size(); k++) {
        out.push_back(ixLine(pi, names[k], static_cast<int>(k) == open));
        out.back().y = y;
        y += out.back().h;
    }
    return out;
}

void drawIndexLines(cairo_t* cr, int pi, const Layout& L, double oy, bool live) {
    const Color onSurface = g.color("on_surface"), variant = g.color("on_surface_variant"), primary = g.color("primary"), outline = g.color("outline");
    const double w = cardW(), x0 = ixTextX();
    for (size_t k = 0; k < L.lines.size(); k++) {
        const IxLine& n = L.lines[k];
        const bool open = static_cast<int>(k) == L.open;
        const double y = n.y + oy, below = k + 1 < L.lines.size() ? L.lines[k + 1].y : L.contentH - 12;
        bool hot = false;
        if (live) {
            g.hits.push_back({{kPadX - 12, n.y, w - 2 * kPadX + 24, n.h}, kIxRow, static_cast<int>(k), Chip});
            hot = g.hoverHit == static_cast<int>(g.hits.size()) - 1;
        }
        if (open || hot) {
            cairo_rectangle(cr, kPadX - 12, y, w - 2 * kPadX + 24, open ? below - n.y : n.h);
            src(cr, mix(primary, g.color("surface_container_low"), open ? 0.09 : 0.05));
            cairo_fill(cr);
        }
        src(cr, outline, 0.45);
        cairo_rectangle(cr, kPadX - 12, y, w - 2 * kPadX + 24, 1);
        if (k + 1 == L.lines.size()) cairo_rectangle(cr, kPadX - 12, below + oy, w - 2 * kPadX + 24, 1);
        cairo_fill(cr);
        const double block = n.titleH + (n.descH > 0 ? 3 + n.descH : 0), ty = y + (n.h - block) / 2, tw = x0 - kPadX - 28;
        text(cr, n.name, kPadX, ty, 17, true, open ? primary : onSurface, tw);
        if (n.descH > 0) text(cr, n.desc, kPadX, ty + n.titleH + 3, 12, false, variant, tw, 0.8);
        const double sy = n.y + (n.h - n.textH) / 2;
        for (const IxPiece& p : n.pieces) {
            const double px = x0 + p.x - x0, py = sy + p.y;
            if (p.row < 0) { text(cr, p.text, px, py + oy, 15, false, onSurface, 0, 0.9); continue; }
            const Row& r = g.pages[pi].rows[p.row];
            const bool menu = ixListed(r);
            bool on = false;
            if (live) {
                g.hits.push_back({{px - 4, py - 4, p.w + 20, p.h + 8}, r.kind == Slider ? kIxRow : p.row, r.kind == Slider ? kIxGoto + p.row : menu ? kIxLink : -1, r.kind == Slider ? Chip : menu ? Split : Toggle});
                on = g.hoverHit == static_cast<int>(g.hits.size()) - 1;
            }
            if (on) { cairo_rectangle(cr, px - 4, py + oy - 3, p.w + 18, p.h + 6); src(cr, primary, 0.16); cairo_fill(cr); }
            text(cr, p.text, px, py + oy, 15, true, primary, x0 + (w - kPadX - kIxBtnW - 24 - x0) - px);
            const double ax = px + p.w + 7, ay = py + oy + p.h / 2 + 1;  // what a click does: a menu, or (a number) its slider
            if (menu) { cairo_move_to(cr, ax - 3, ay - 2); cairo_line_to(cr, ax + 3, ay - 2); cairo_line_to(cr, ax, ay + 2.5); cairo_close_path(cr); }
            else diamondPath(cr, ax, ay, 2.8);
            src(cr, primary, 0.8);
            cairo_fill(cr);
            const double dash[2] = {1.5, 1.5};
            cairo_set_dash(cr, dash, 2, 0);
            cairo_move_to(cr, px, py + oy + p.h + 1.5);
            cairo_line_to(cr, px + p.w + 10, py + oy + p.h + 1.5);
            src(cr, primary, 0.8);
            cairo_set_line_width(cr, 1);
            cairo_stroke(cr);
            cairo_set_dash(cr, nullptr, 0, 0);
        }
        const Rect b = {w - kPadX - kIxBtnW, y + (n.h - 34) / 2, kIxBtnW, 34};
        rrect(cr, b.x + 0.5, b.y + 0.5, b.w - 1, b.h - 1, 0);
        src(cr, open ? mix(primary, g.color("surface_container_low"), 0.2) : g.color("surface_container"));
        cairo_fill_preserve(cr);
        src(cr, open || hot ? primary : outline, open || hot ? 1 : 0.6);
        cairo_set_line_width(cr, open ? 2 : 1);
        cairo_stroke(cr);
        double lw = 0, lh = 0;
        measure("Options", 13, true, 0, lw, lh);
        text(cr, "Options", b.x + (b.w - lw - 14) / 2, b.y + (b.h - lh) / 2, 13, true, onSurface);
        cairo_save(cr);
        cairo_translate(cr, b.x + (b.w + lw + 6) / 2, b.y + b.h / 2);
        cairo_rotate(cr, open ? foldEase() * M_PI / 2 : 0);
        cairo_move_to(cr, -2.5, -3.5);
        cairo_line_to(cr, 3, 0);
        cairo_line_to(cr, -2.5, 3.5);
        cairo_close_path(cr);
        src(cr, primary);
        cairo_fill(cr);
        cairo_restore(cr);
    }
}

// The window behind everything: one square sheet with a line between the index and the page, and a faint drawing on the page.
void drawIndexSheet(cairo_t* cr, int W, int H) {
    const Color outline = g.color("outline");
    const double split = kMargin + kSideW + kGap / 2;
    cairo_rectangle(cr, 0, 0, W, H);
    src(cr, g.color("surface_container_low"));
    cairo_fill(cr);
    cairo_rectangle(cr, 0, 0, split, H);
    src(cr, g.color("surface_container_lowest"));
    cairo_fill(cr);
    cairo_set_line_width(cr, 1);
    src(cr, outline, 0.13);
    const double cx = split + (W - split) * 0.72, cy = H * 0.56, r = std::min<double>(W - split, H) * 0.36;
    for (const double k : {1.0, 0.66}) { cairo_new_sub_path(cr); cairo_arc(cr, cx, cy, r * k, 0, 2 * M_PI); cairo_stroke(cr); }
    cairo_move_to(cr, cx, 0); cairo_line_to(cr, cx, H);
    cairo_move_to(cr, split, cy); cairo_line_to(cr, W, cy);
    cairo_stroke(cr);
    src(cr, outline, 0.7);
    cairo_move_to(cr, split, 0); cairo_line_to(cr, split, H);
    cairo_stroke(cr);
    cairo_rectangle(cr, 0.5, 0.5, W - 1, H - 1);
    cairo_stroke(cr);
}

void drawIndexSide(cairo_t* cr, const std::vector<Rect>& sr) {
    const Color onSurface = g.color("on_surface"), variant = g.color("on_surface_variant"), primary = g.color("primary"), outline = g.color("outline");
    text(cr, "Settings index", kMargin + 14, kMargin + 6, 22, true, onSurface);
    std::string about;
    for (const auto& n : sectionNames(g.pages[g.page])) about += (about.empty() ? "" : ", ") + (about.empty() ? std::string(i18n::tr(n.c_str())) : ixLower(i18n::tr(n.c_str())));
    textFit(cr, about, kMargin + 14, kMargin + 38, kSideW - 28, 12, false, variant, 0.8);
    std::vector<double> mids;
    for (size_t i = 0; i < g.pages.size(); i++) {
        if (g.pages[i].hidden) continue;
        const Rect& s = sr[i];
        const bool on = static_cast<int>(i) == g.page, hot = static_cast<int>(i) == g.hoverSide;
        mids.push_back(s.y + s.h / 2);
        if (on || hot) { cairo_rectangle(cr, s.x, s.y + 4, s.w - 30, s.h - 8); src(cr, g.color("secondary_container"), on ? 1 : 0.4); cairo_fill(cr); }
        cairo_save(cr);
        cairo_translate(cr, s.x + 16, s.y + s.h / 2);
        if (on) cairo_rotate(cr, M_PI / 2);
        cairo_move_to(cr, -2.5, -3.5); cairo_line_to(cr, 3, 0); cairo_line_to(cr, -2.5, 3.5); cairo_close_path(cr);
        src(cr, on ? primary : variant);
        cairo_fill(cr);
        cairo_restore(cr);
        double tw = 0, th = 0;
        measure(g.pages[i].name, 16, true, 0, tw, th);
        text(cr, g.pages[i].name, s.x + 34, s.y + (s.h - th) / 2, 16, true, on ? g.color("on_secondary_container") : onSurface);
    }
    if (mids.empty()) return;
    const double x = std::floor(kMargin + kSideW - 20) + 0.5;
    cairo_set_line_width(cr, 1);
    src(cr, outline);
    cairo_move_to(cr, x, mids.front()); cairo_line_to(cr, x, mids.back());
    for (const double m : mids) { cairo_move_to(cr, x - 3, std::floor(m) + 0.5); cairo_line_to(cr, x + 3, std::floor(m) + 0.5); }
    cairo_stroke(cr);
    if (g.pages[g.page].hidden) return;
    const double pos = std::clamp(g.sideAnim.pos, 0.0, static_cast<double>(mids.size() - 1));
    const size_t i0 = static_cast<size_t>(pos), i1 = std::min(i0 + 1, mids.size() - 1);
    diamondPath(cr, x, mids[i0] + (mids[i1] - mids[i0]) * (pos - static_cast<double>(i0)), 7);
    src(cr, g.color("surface_container_lowest"));
    cairo_fill_preserve(cr);
    src(cr, primary);
    cairo_set_line_width(cr, 2);
    cairo_stroke(cr);
}

void drawIndexHeader(cairo_t* cr, int pi, double scroll) {
    const Page& pg = g.pages[pi];
    const Color primary = g.color("primary"), base = g.color("surface_container_low");
    const double w = cardW(), cx = kPadX + 28, cy = 50;
    if (scroll > 0.5) {  // (what scrolls under it is hidden; the rest of the time the drawing behind shows through)
        cairo_rectangle(cr, 0, 0, w, kIxTop - 14);
        src(cr, base);
        cairo_fill(cr);
    }
    const double turn = pi == g.page && g.animT < 1 ? std::pow(1 - g.animT, 3) * M_PI / 2 : 0;
    cairo_set_line_width(cr, 1.5);
    diamondPath(cr, cx, cy, 30, turn);
    src(cr, primary);
    cairo_stroke(cr);
    diamondPath(cr, cx, cy, 25, -turn);
    src(cr, primary, 0.45);
    cairo_stroke(cr);
    icon(cr, pg.icon, cx - 10, cy - 10, 20, primary);
    double tw = 0, th = 0;
    measure(pg.name, 42, true, 0, tw, th);
    text(cr, pg.name, kPadX + 74, cy - th / 2, 42, true, g.color("on_surface"));
    cairo_rectangle(cr, kPadX - 12, kIxTop - 15, w - 2 * kPadX + 24, 1);
    src(cr, g.color("outline"), 0.8);
    cairo_fill(cr);
}

// The controls that look different; true: drawn.
bool drawIndexControl(cairo_t* cr, const Row& r, int i, const RowLayout& rl, double oy, bool live, bool hot, bool dragged, double opacity) {
    const Color onSurface = g.color("on_surface"), primary = g.color("primary"), outline = g.color("outline");
    const double right = rl.ctrlX + rl.ctrlW;
    if (r.kind == Toggle) {
        const bool on = valInt(r) != 0;
        const double p = std::clamp(springValue("sw:" + r.key, on ? 1.0 : 0.0), 0.0, 1.0);
        const Rect b = {right - 90, rl.ctrl.y + rl.ctrl.h / 2 - 16, 90, 32};
        cairo_rectangle(cr, b.x + 0.5, b.y + oy + 0.5, b.w - 1, b.h - 1);
        src(cr, mix(primary, g.color("surface_container"), p));
        cairo_fill_preserve(cr);
        src(cr, on || hot ? primary : outline, on || hot ? 1 : 0.7);
        cairo_set_line_width(cr, 1);
        cairo_stroke(cr);
        double tw = 0, th = 0;
        const char* label = on ? "On" : "Off";
        measure(label, 13, true, 0, tw, th);
        text(cr, label, b.x + (b.w - tw) / 2, b.y + oy + (b.h - th) / 2, 13, true, mix(g.color("on_primary"), onSurface, p));
        if (live) g.hits.push_back({b, i, -1, Toggle});
        return true;
    }
    if (r.kind == Slider) {
        const Rect tr = sliderTrack(rl);
        const double f = std::clamp(double(valInt(r) - r.min) / std::max(1, r.max - r.min), 0.0, 1.0);
        const double mid = std::floor(rl.ctrl.y + oy + 14), hx = tr.x + 4 + f * (tr.w - 8);
        src(cr, outline, 0.7 * opacity);
        cairo_rectangle(cr, tr.x, mid, tr.w, 1);
        for (int k = 0; k <= 4; k++) cairo_rectangle(cr, tr.x + std::floor((tr.w - 1) * k / 4), mid - 3, 1, 7);
        cairo_fill(cr);
        src(cr, primary, opacity);
        cairo_rectangle(cr, tr.x, mid - 1, std::max(0.0, hx - tr.x - 8), 3);
        cairo_fill(cr);
        diamondPath(cr, hx, mid + 0.5, hot || dragged ? 10 : 8);
        src(cr, dragged ? primary : g.color("surface_container_low"));
        cairo_fill_preserve(cr);
        src(cr, primary, opacity);
        cairo_set_line_width(cr, 2);
        cairo_stroke(cr);
        const std::string label = ixValue(r);
        double lw = 0, lh = 0;
        measure(label, 14, true, 0, lw, lh);
        text(cr, label, right - lw, mid - lh / 2, 14, true, primary, 0, opacity);
        return false;  // (the normal code adds the place to drag)
    }
    if (r.kind == Choice) {
        const std::string cur = valStr(r);
        const auto many = r.key == "lockScreens" ? splitOn(cur, ',') : std::vector<std::string>{};
        for (size_t o = 0; o < r.opts.size(); o++) {
            const Rect c = rl.chips[o];
            const bool on = r.opts[o].first == cur || std::find(many.begin(), many.end(), r.opts[o].first) != many.end();
            bool over = false;
            if (live) {
                g.hits.push_back({c, i, static_cast<int>(o), Choice});
                over = g.hoverHit == static_cast<int>(g.hits.size()) - 1;
            }
            const double p = std::clamp(springValue("ch:" + r.key + ":" + r.opts[o].first, on ? 1.0 : 0.0), 0.0, 1.0);
            cairo_rectangle(cr, c.x + 0.5, c.y + oy + 3.5, c.w - 1, c.h - 7);
            src(cr, mix(primary, g.color("surface_container"), p));
            cairo_fill_preserve(cr);
            src(cr, on || over ? primary : outline, on || over ? 1 : 0.6);
            cairo_set_line_width(cr, 1);
            cairo_stroke(cr);
            double tw = 0, th = 0;
            g_face = faceOf(r.key, r.opts[o].first);
            measure(r.opts[o].second, 14, false, 0, tw, th);
            text(cr, r.opts[o].second, c.x + (c.w - tw) / 2, c.y + oy + (c.h - th) / 2, 14, false, mix(g.color("on_primary"), onSurface, p));
            g_face.clear();
        }
        return true;
    }
    if (r.kind == Split) {
        const Rect c = rl.chips[0];
        const bool open = g_splitOpen == r.key && !g_link;
        if (live) g.hits.push_back({c, i, -1, Split});
        cairo_rectangle(cr, c.x + 0.5, c.y + oy + 2.5, c.w - 1, c.h - 5);
        src(cr, g.color("surface_container"));
        cairo_fill_preserve(cr);
        src(cr, open || hot ? primary : outline, open || hot ? 1 : 0.6);
        cairo_set_line_width(cr, 1);
        cairo_stroke(cr);
        std::string shown = ixValue(r);
        if (r.key == "sys:chargeLimit" && valStr(r) == "inactive") shown = i18n::tr("Choose a preset");
        double tw = 0, th = 0;
        measure(shown, 14, true, 0, tw, th);
        textFit(cr, shown, c.x + 14, c.y + oy + (c.h - th) / 2, c.w - 48, 14, true, primary, 1);
        const double ax = c.x + c.w - 18, ay = c.y + oy + c.h / 2, d = open ? -1 : 1;
        cairo_move_to(cr, ax - 4, ay - 2.5 * d); cairo_line_to(cr, ax + 4, ay - 2.5 * d); cairo_line_to(cr, ax, ay + 3 * d); cairo_close_path(cr);
        src(cr, primary);
        cairo_fill(cr);
        return true;
    }
    return false;
}
