// The "Cards" look of Settings (settingsLook = index): every section of a page is a card with a sentence that says how it is set. The values in
// it change right there, and the card folds open to show all its rows. The idea is of skwd-wall by liixini (MIT, see THIRD_PARTY.md); the side,
// the rows, their clicks and the search are those of the classic look.
bool g_folded = true;    // only the cards: none is open
bool g_link = false;     // the open menu belongs to a value in a sentence, not to a row
Rect g_linkAt;           // (page coordinates)

constexpr double kIxX = kPadX - 20, kIxGap = 4, kIxChipH = 28, kIxPicture = 40;
constexpr int kIxRow = -5;   // Hit::row of a card
constexpr int kIxLink = -4;  // Hit::opt of a value that opens a menu or a slider

// How far a card is open, 0..1 (a little over while the spring swings).
std::string foldKey(int pi, const std::string& section) { return "fold:" + g.pages[pi].name + ":" + section; }
void foldSnap() { std::erase_if(g_springs, [](const auto& s) { return s.first.compare(0, 5, "fold:") == 0; }); }  // (a new spring starts where it should end)

struct IxPiece { std::string text; int row = -1; double x = 0, y = 0, w = 0, h = 0; };  // row >= 0: a value that can be clicked; w: with its chip
struct IxLine { std::string name, desc; std::vector<IxPiece> pieces; double x0 = 0, y = 0, h = 0, descH = 0, titleH = 0, textH = 0, fold = 0, below = 0; };  // below: the height it is unfolded by

// The card that is closing: its rows are a picture meanwhile. And where the clicked card goes on the screen.
struct Fold {
    int card = -1;
    double at = 0, to = 0, from = 0;  // screen position before and after; from: how far the spring was
    std::string closing;
    double closingH = 0, pictureY = 0;
    cairo_surface_t* picture = nullptr;
    void end() { card = -1; closing.clear(); if (picture) cairo_surface_destroy(picture); picture = nullptr; }
} g_fold;

const char* sectionIcon(const std::string& page, const std::string& name) {
    static const std::map<std::string, const char*> icons = {
        {"Colors", "palette"}, {"Font & Icons", "text-field"}, {"Themes", "pipette"}, {"Presets", "magic-stick-3"}, {"Templates", "code-square"},
        {"Position & Style", "tuning-2"}, {"Widgets", "widget"}, {"Widget looks", "star"}, {"Workspaces", "layers"}, {"Network", "wi-fi-router"}, {"Dynamic island", "music-notes"}, {"Player widget", "music-note"},
        {"Notifications", "bell"}, {"Privacy", "shield-keyhole"}, {"Quick actions", "bolt"}, {"Tray", "archive-down"}, {"Battery", "battery-half"}, {"Resources", "cpu"}, {"AI usage", "stars"},
        {"Animations", "playback-speed"}, {"Rendering", "monitor"}, {"Hot Corners", "maximize-square-2"}, {"Control center", "widget-2"}, {"Lock screen", "lock"}, {"Login screen", "login"}, {"Dock", "smartphone-2"}, {"OSD", "volume-loud"},
        {"Overview", "eye"}, {"Window switcher", "copy"}, {"Accessibility", "eye-scan"},
        {"Wallpaper", "gallery"}, {"Wallpaper selector", "gallery-check"}, {"Centered wallpaper", "video-frame"}, {"Multiple wallpapers", "layers-minimalistic"}, {"Cookie clock", "clock-circle"}, {"Visualizer", "soundwave"}, {"Text", "text-field"},
        {"Displays", "monitor"}, {"Layout", "widget-4"}, {"Keyboard", "keyboard"}, {"Mouse", "mouse"}, {"Touchpad", "target"}, {"Idle", "moon-sleep"}, {"Look", "eye"}, {"Borders", "crop"}, {"Windows", "copy"}, {"Misc", "menu-dots"}, {"Rules", "checklist"},
        {"Behavior", "tuning-2"}, {"Input", "keyboard"}, {"Reset", "restart"}, {"Cursor", "cursor"}, {"Icons", "smile-circle"}, {"Fonts", "text-field"}, {"Default Apps", "widget-4"}, {"Capture", "camera"}, {"Devices", "headphones-round"},
        {"Language", "global"}, {"Apps", "widget-4"}, {"Time", "clock-circle"}, {"Audio", "volume-loud"}, {"Weather", "cloud-sun"}, {"Updates", "refresh-circle"}, {"Lyrics", "music-notes"}, {"Webapps", "global"}, {"Search", "magnifer"}, {"Score", "cup-first"}};
    const auto it = icons.find(name);
    return it != icons.end() ? it->second : page.c_str();
}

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

IxLine ixLine(int pi, const std::string& name) {
    const Page& pg = g.pages[pi];
    IxLine L;
    L.name = name;
    int shown = 0, others = 0;
    for (size_t i = 0; i < pg.rows.size(); i++) {
        const Row& r = pg.rows[i];
        if (r.section != name || !rowAvailable(r) || r.kind == WallPreview) continue;
        if (shown < 3 && (r.kind == Toggle || r.kind == Slider || (ixListed(r) && (r.key == "fontFamily" || ixValue(r) != "-")))) {
            const std::string title = i18n::tr(r.title.c_str());
            L.pieces.push_back({r.title == name ? "" : shown ? ixLower(title) : title});  // (the name of the card is not said twice)
            L.pieces.push_back({ixValue(r), static_cast<int>(i)});
            shown++;
        } else if (!r.title.empty() && r.title != name && others++ < 2) L.desc += (L.desc.empty() ? "" : ", ") + (L.desc.empty() ? std::string(i18n::tr(r.title.c_str())) : ixLower(i18n::tr(r.title.c_str())));
    }
    if (others > 2) L.desc += " +" + std::to_string(others - 2);
    const bool wide = cardW() > 900;  // the sentence beside the title, or under it
    const double tx = kPadX + kIxPicture + 16, right = cardW() - kPadX - 52;
    L.x0 = wide ? tx + std::floor((cardW() - 2 * kPadX) * 0.23) : tx;
    double x = L.x0, y = 0, w = 0;
    for (IxPiece& p : L.pieces) {
        measure(p.text, 14, p.row >= 0, right - L.x0 - 40, p.w, p.h);
        if (p.row >= 0) p.w += pg.rows[p.row].kind == Toggle ? 20 : 34;  // (the others have an arrow)
    }
    for (size_t k = 0; k + 1 < L.pieces.size(); k += 2) {  // a name and its value stay together if they can
        IxPiece &a = L.pieces[k], &b = L.pieces[k + 1];
        if (x > L.x0 && x + a.w + 8 + b.w > right) { x = L.x0; y += kIxChipH + 6; }
        a.x = x;
        a.y = y;
        x += a.text.empty() ? 0 : a.w + 8;
        if (x + b.w > right) { x = L.x0; y += kIxChipH + 6; }
        b.x = x;
        b.y = y;
        x += b.w + 18;
    }
    L.textH = L.pieces.empty() ? 0 : y + kIxChipH;
    const double titleW = wide ? L.x0 - tx - 24 : right - tx;
    measure(name, 16, true, titleW, w, L.titleH);
    if (!L.desc.empty() && (wide || L.pieces.empty())) measure(L.desc, 12.5, false, 0, w, L.descH);  // (one line)
    const double title = L.titleH + (L.descH > 0 ? 2 + L.descH : 0);
    L.h = std::max(wide ? std::max(title, L.textH) : title + (L.textH > 0 ? 6 + L.textH : 0), kIxPicture) + 28;
    return L;
}

double ixGap(double a, double b) { return kIxGap + 8 * std::clamp(std::max(a, b), 0.0, 1.0); }  // an open card stands a little apart

// The cards of a page. The rows of the open one come after card `open`; layoutPage adds their height.
std::vector<IxLine> ixLines(int pi, int& open) {
    const auto names = sectionNames(g.pages[pi]);
    open = g_folded || pi != g.page ? -1 : chipIndex(pi);
    std::vector<IxLine> out;
    double y = pageTop(pi) - 8;
    for (size_t k = 0; k < names.size(); k++) {
        IxLine n = ixLine(pi, names[k]);
        n.fold = std::max(0.0, springValue(foldKey(pi, names[k]), static_cast<int>(k) == open ? 1.0 : 0.0));
        if (names[k] == g_fold.closing) n.below = g_fold.closingH * n.fold;
        if (k) y += ixGap(out.back().fold, n.fold);
        n.y = y;
        y += n.h + n.below;
        out.push_back(std::move(n));
    }
    return out;
}
// The open card gets the height of its rows, and those after it move down.
void ixUnfold(Layout& L, double rowsH) {
    IxLine& open = L.lines[L.open];
    open.below = rowsH * open.fold;
    for (size_t k = L.open + 1; k < L.lines.size(); k++) L.lines[k].y += open.below;
}

void drawIndexCards(cairo_t* cr, int pi, const Layout& L, double oy, bool live) {
    const Color onSurface = g.color("on_surface"), variant = g.color("on_surface_variant"), primary = g.color("primary"), card = g.color("surface_container");
    const bool light = g.val["colorMode"] == "light";
    const double w = cardW() - 2 * kIxX;
    for (size_t k = 0; k < L.lines.size(); k++) {
        const IxLine& n = L.lines[k];
        const double y = n.y + oy, fold = std::min(n.fold, 1.0);
        bool hot = false;
        if (live) {
            g.hits.push_back({{kIxX, n.y, w, n.h}, kIxRow, static_cast<int>(k), Chip});
            hot = g.hoverHit == static_cast<int>(g.hits.size()) - 1;
        }
        // One group: round at its two ends, and round all over where a card is open.
        const auto corner = [&](bool end, const IxLine* beside) { return end ? 24.0 : 6 + 18 * std::min(1.0, std::max(fold, beside->fold)); };
        const double top = corner(k == 0, k ? &L.lines[k - 1] : nullptr), bottom = corner(k + 1 == L.lines.size(), k + 1 < L.lines.size() ? &L.lines[k + 1] : nullptr);
        roundedRectCornersS(cr, kIxX, y, w, n.h + n.below, top, top, bottom, bottom);
        // Light: brighter than the page, or the pale chips and slider tracks would vanish on it.
        src(cr, light ? mix(g.color("surface_container_lowest"), card, 0.6 + 0.4 * fold) : mix(primary, card, 0.045 + 0.04 * fold));
        cairo_fill(cr);
        if (hot) {
            roundedRectCornersS(cr, kIxX, y, w, n.h, top, top, n.below > 0 ? 6 : bottom, n.below > 0 ? 6 : bottom);
            src(cr, onSurface, 0.05);
            cairo_fill(cr);
        }
        if (n.name == g_fold.closing && g_fold.picture && n.below > 0) {
            cairo_save(cr);
            roundedRectCornersS(cr, kIxX, y, w, n.h + n.below, top, top, bottom, bottom);
            cairo_clip(cr);
            cairo_set_source_surface(cr, g_fold.picture, 0, y + n.h + g_fold.pictureY);
            cairo_paint_with_alpha(cr, fold);
            cairo_restore(cr);
        }
        const double cx = kPadX + kIxPicture / 2, cy = y + n.h / 2, tx = kPadX + kIxPicture + 16;
        cairo_save(cr);
        cairo_translate(cr, cx, cy);
        cairo_rotate(cr, fold * M_PI / 6);
        shapePath(cr, "Cookie12Sided", -kIxPicture / 2, -kIxPicture / 2, kIxPicture);
        src(cr, mix(primary, g.color("primary_container"), fold));
        cairo_fill(cr);
        cairo_restore(cr);
        icon(cr, sectionIcon(g.pages[pi].icon, n.name), cx - 10, cy - 10, 20, mix(g.color("on_primary"), g.color("on_primary_container"), fold), true);

        const bool wide = n.x0 > tx;
        const double title = n.titleH + (n.descH > 0 ? 2 + n.descH : 0), titleW = wide ? n.x0 - tx - 24 : kIxX + w - 72 - tx;
        const double ty = wide ? y + (n.h - title) / 2 : y + (n.h - title - (n.textH > 0 ? 6 + n.textH : 0)) / 2;
        text(cr, n.name, tx, ty, 16, true, onSurface, titleW);
        if (n.descH > 0) textFit(cr, n.desc, tx, ty + n.titleH + 2, titleW, 12.5, false, variant, 1);
        const double sy = (wide ? y + (n.h - n.textH) / 2 : ty + title + 6) - oy;
        for (const IxPiece& p : n.pieces) {
            const double py = sy + p.y;
            if (p.row < 0) { text(cr, p.text, p.x, py + oy + (kIxChipH - p.h) / 2, 14, false, variant, p.w + 1); continue; }
            const Row& r = g.pages[pi].rows[p.row];
            const bool toggle = r.kind == Toggle, off = toggle && !valInt(r), open = g_link && g_splitOpen == r.key;
            const Rect c = {p.x, py, p.w, kIxChipH};
            bool over = false;
            if (live) {
                g.hits.push_back({c, p.row, toggle ? -1 : kIxLink, toggle ? Toggle : Split});
                over = g.hoverHit == static_cast<int>(g.hits.size()) - 1;
            }
            const Color ink = off ? variant : g.color("on_secondary_container");
            if (off) {
                rrect(cr, c.x + 0.5, c.y + oy + 0.5, c.w - 1, c.h - 1, 7.5);
                src(cr, g.color("outline"), 0.7);
                cairo_set_line_width(cr, 1);
                cairo_stroke(cr);
            } else { rrect(cr, c.x, c.y + oy, c.w, c.h, open ? c.h / 2 : 8); src(cr, g.color("secondary_container")); cairo_fill(cr); }
            if (over || open) { rrect(cr, c.x, c.y + oy, c.w, c.h, open ? c.h / 2 : 8); src(cr, ink, 0.1); cairo_fill(cr); }
            text(cr, p.text, c.x + 10, c.y + oy + (c.h - p.h) / 2, 14, true, ink, c.w - (toggle ? 19 : 33));
            if (!toggle) icon(cr, "alt-arrow-down", c.x + c.w - 22, c.y + oy + (c.h - 14) / 2, 14, ink);
        }
        cairo_save(cr);
        cairo_translate(cr, kIxX + w - 40, cy);
        cairo_rotate(cr, n.fold * M_PI);
        cairo_move_to(cr, -6, -3);  // (lines, not the icon: that one is cut while it turns)
        cairo_line_to(cr, 0, 3);
        cairo_line_to(cr, 6, -3);
        cairo_set_line_width(cr, 2);
        cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
        cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
        src(cr, hot || fold > 0.5 ? onSurface : variant);
        cairo_stroke(cr);
        cairo_restore(cr);
    }
}

// The slider that opens under a number in a sentence.
void drawLinkSlider(cairo_t* cr, const Row& r, int i, double oy, bool live) {
    const double w = 340, h = 60, x = std::min(g_linkAt.x, cardW() - kIxX - w), under = g_linkAt.y + g_linkAt.h + 6;
    const double y = under + oy + h + 12 <= cardH() ? under : g_linkAt.y - 6 - h, e = 1 - std::pow(1 - g_splitT, 3);
    if (live) { g_splitRect = {x, y + oy, w, h}; g.hits.push_back({{x, y, w, h}, i, -3, Split}); }
    cairo_push_group(cr);
    rrect(cr, x + 1, y + oy + 3, w, h, 16);
    src(cr, Color{0, 0, 0}, 0.22);
    cairo_fill(cr);
    rrect(cr, x, y + oy, w, h, 16);
    src(cr, g.color("surface_container_high"));
    cairo_fill_preserve(cr);
    src(cr, g.color("outline_variant"));
    cairo_set_line_width(cr, 1);
    cairo_stroke(cr);
    RowLayout rl;
    rl.ctrlX = x + 20;
    rl.ctrlW = w - 40;
    rl.ctrl = {rl.ctrlX, y + (h - 28) / 2, rl.ctrlW, 28};
    const Rect tr = sliderTrack(rl);
    if (live) g.hits.push_back({{tr.x - 6, rl.ctrl.y, tr.w + 12, rl.ctrl.h}, i, -1, Slider});
    const int at = static_cast<int>(g.hits.size()) - 1;
    drawSlider(cr, r, rl, oy, live && g.hoverHit == at, live && g.dragHit == at);
    cairo_pop_group_to_source(cr);
    cairo_paint_with_alpha(cr, e);
}
