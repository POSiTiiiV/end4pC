// The settings of a separate window (Terminal, Text) as a page of it: groups of rows with a switch, a segmented button, a slider or chips, no file to edit.
// Included once by a program, inside its anonymous namespace, after hot(). The program gives the rows, the names of the pages and the choices of the
// chips; its `g` has settingsPage, settingsScroll, settingsMax, dragSlider and sliderTracks, its ids SetTab, SetToggle, SetSegment, SetSlider and SetChip.
#pragma once

enum class SKind { Toggle, Segment, Slider, Chips };
using Choices = std::vector<std::pair<std::string, std::string>>;  // value, label

struct SRow {
    SKind kind;
    int page;
    const char* key;
    const char* title;
    const char* desc;
    Choices choices;  // segmented buttons (chips take theirs from chipChoices)
    double min = 0, max = 0, step = 1;
    const char* unit = "";
    std::function<std::string()> get;
    std::function<void(const std::string&)> set;
};

const std::vector<const char*>& settingsPages();
const std::vector<SRow>& settingRows();
Choices chipChoices(const SRow& r);

// ---- drawing -----------------------------------------------------------------------------------------------------------------------------
constexpr double kSetPad = 28, kSetControlGap = 32, kSliderW = 200, kSetRowMin = 72;

bool hitClipped(const Rect& r, const Rect& view, int id, int arg) {  // the part of a row that is inside the visible area is what can be clicked
    const double x0 = std::max(r.x, view.x), y0 = std::max(r.y, view.y), x1 = std::min(r.x + r.w, view.x + view.w), y1 = std::min(r.y + r.h, view.y + view.h);
    if (x1 <= x0 || y1 <= y0) return false;
    return hot({x0, y0, x1 - x0, y1 - y0}, id, arg);
}

double segmentWidth(const std::string& label) { return std::max(72.0, textWidth(i18n::tr(label.c_str()), 14, true) + 32); }
double controlWidth(const SRow& r) {
    switch (r.kind) {
        case SKind::Toggle: return 52;
        case SKind::Slider: return kSliderW + 12 + 64;
        case SKind::Segment: { double w = 0; for (const auto& c : r.choices) w += segmentWidth(c.second); return w; }
        default: return 0;
    }
}

// The chips of a row, wrapped to `width`: their rectangles (relative to the top left) and the height they take.
double layoutChips(const Choices& choices, double width, std::vector<Rect>& out) {
    out.clear();
    double x = 0, y = 0;
    for (const auto& c : choices) {
        const double w = textWidth(i18n::tr(c.second.c_str()), 14, false) + 32;
        if (x > 0 && x + w > width) { x = 0; y += 40; }
        out.push_back({x, y, w, 32});
        x += w + 8;
    }
    return y + 32;
}

void drawSwitch(cairo_t* cr, const Rect& r, bool on, bool hov) {
    if (on) { src(cr, color("primary")); rrect(cr, r.x, r.y, r.w, r.h, r.h / 2); cairo_fill(cr); }
    else {
        src(cr, color("surface_container_highest"));
        rrect(cr, r.x, r.y, r.w, r.h, r.h / 2);
        cairo_fill(cr);
        src(cr, color("outline"));
        cairo_set_line_width(cr, 2);
        rrect(cr, r.x + 1, r.y + 1, r.w - 2, r.h - 2, r.h / 2 - 1);
        cairo_stroke(cr);
    }
    const double d = on ? 24 : 16, cx = on ? r.x + r.w - 4 - 12 : r.x + 8 + 8, cy = r.y + r.h / 2;
    if (hov) { src(cr, color(on ? "primary" : "on_surface"), 0.12); cairo_arc(cr, cx, cy, 20, 0, 2 * M_PI); cairo_fill(cr); }
    src(cr, color(on ? "on_primary" : "outline"));
    cairo_arc(cr, cx, cy, d / 2, 0, 2 * M_PI);
    cairo_fill(cr);
}

void drawSegments(cairo_t* cr, const SRow& row, int rowIndex, double x, double y, const Rect& view) {
    const std::string value = row.get();
    double w = 0;
    for (const auto& c : row.choices) w += segmentWidth(c.second);
    src(cr, color("outline"));
    cairo_set_line_width(cr, 1);
    rrect(cr, x + 0.5, y + 0.5, w - 1, 39, 19.5);
    cairo_stroke(cr);
    double sx = x;
    for (size_t i = 0; i < row.choices.size(); i++) {
        const double sw = segmentWidth(row.choices[i].second);
        const bool on = row.choices[i].first == value, hov = hitClipped({sx, y, sw, 40}, view, SetSegment, rowIndex * 1000 + static_cast<int>(i));
        cairo_save(cr);
        rrect(cr, x, y, w, 40, 20);
        cairo_clip(cr);
        if (on) { src(cr, color("secondary_container")); cairo_rectangle(cr, sx, y, sw, 40); cairo_fill(cr); }
        else if (hov) { src(cr, color("on_surface"), 0.08); cairo_rectangle(cr, sx, y, sw, 40); cairo_fill(cr); }
        cairo_restore(cr);
        if (i > 0) { src(cr, color("outline")); cairo_rectangle(cr, sx, y, 1, 40); cairo_fill(cr); }
        text(cr, i18n::tr(row.choices[i].second.c_str()), sx, y + 10, 14, true, color(on ? "on_secondary_container" : "on_surface"), 1, sw, 1);
        sx += sw;
    }
}

void drawSlider(cairo_t* cr, const SRow& row, int rowIndex, double x, double cy, const Rect& view) {
    const double value = std::atof(row.get().c_str());
    const double t = std::clamp((value - row.min) / (row.max - row.min), 0.0, 1.0);
    const Rect track{x, cy - 12, kSliderW, 24};
    g.sliderTracks[rowIndex] = track;
    const bool hov = hitClipped(track, view, SetSlider, rowIndex * 1000) || g.dragSlider == rowIndex;
    const double hx = x + t * kSliderW;
    src(cr, color("secondary_container"));
    rrect(cr, hx + 6, cy - 3, std::max(0.0, x + kSliderW - hx - 6), 6, 3);
    cairo_fill(cr);
    src(cr, color("primary"));
    rrect(cr, x, cy - 3, std::max(0.0, hx - 6 - x), 6, 3);
    cairo_fill(cr);
    const double hw = hov ? 3 : 4, hh = hov ? 28 : 24;
    src(cr, color("primary"));
    rrect(cr, hx - hw / 2, cy - hh / 2, hw, hh, hw / 2);
    cairo_fill(cr);
    const std::string label = row.get() + (row.unit[0] ? " " + std::string(i18n::tr(row.unit)) : "");
    text(cr, label, x + kSliderW + 12, cy - 10, 14, false, color("on_surface_variant"), 1, 64);
}

void drawSettingRow(cairo_t* cr, const SRow& row, int rowIndex, double x0, double x1, double& y, const Rect& view) {
    const double controlW = row.kind == SKind::Chips ? 0 : controlWidth(row);
    const double textW = x1 - x0 - (controlW > 0 ? controlW + kSetControlGap : 0);
    const std::string title = i18n::tr(row.title), desc = i18n::tr(row.desc);
    const double descH = textHeight(desc, 13, false, textW);
    double h = std::max(kSetRowMin, 20 + 22 + 4 + descH + 20);
    std::vector<Rect> chips;
    Choices choices;
    if (row.kind == SKind::Chips) { choices = chipChoices(row); h += 12 + layoutChips(choices, x1 - x0, chips) - 8; }
    text(cr, title, x0, y + 20, 16, true, color("on_surface"), 1, textW);
    text(cr, desc, x0, y + 20 + 22 + 4, 13, false, color("on_surface_variant"), 1, textW, 0, true);
    const double cx = x1 - controlW, cy = y + (row.kind == SKind::Chips ? 36 : h / 2);
    switch (row.kind) {
        case SKind::Toggle: {
            const Rect r{cx, cy - 16, 52, 32};
            drawSwitch(cr, r, row.get() == "1", hitClipped(r, view, SetToggle, rowIndex * 1000));
            break;
        }
        case SKind::Segment: drawSegments(cr, row, rowIndex, cx, cy - 20, view); break;
        case SKind::Slider: drawSlider(cr, row, rowIndex, cx, cy, view); break;
        case SKind::Chips: {
            const std::string value = row.get();
            const double top = y + 20 + 22 + 4 + descH + 12;
            for (size_t i = 0; i < chips.size(); i++) {
                const Rect c{x0 + chips[i].x, top + chips[i].y, chips[i].w, 32};
                const bool on = choices[i].first == value, hov = hitClipped(c, view, SetChip, rowIndex * 1000 + static_cast<int>(i));
                if (on) { src(cr, color("secondary_container")); rrect(cr, c.x, c.y, c.w, c.h, 8); cairo_fill(cr); }
                else { src(cr, color("outline")); cairo_set_line_width(cr, 1); rrect(cr, c.x + 0.5, c.y + 0.5, c.w - 1, c.h - 1, 7.5); cairo_stroke(cr); }
                if (hov) { src(cr, color("on_surface"), 0.08); rrect(cr, c.x, c.y, c.w, c.h, 8); cairo_fill(cr); }
                text(cr, i18n::tr(choices[i].second.c_str()), c.x, c.y + 6, 14, on, color(on ? "on_secondary_container" : "on_surface_variant"), 1, c.w, 1);
            }
            break;
        }
    }
    y += h;
    src(cr, color("outline_variant"), 0.6);
    cairo_rectangle(cr, x0, y, x1 - x0, 1);
    cairo_fill(cr);
}

// (the card itself is drawn by the program)
void drawSettings(cairo_t* cr, const Rect& area) {
    // the pages of the settings: pills in a row
    double x = area.x + kSetPad;
    const double tabY = area.y + 20;
    const std::vector<const char*>& pages = settingsPages();
    for (int i = 0; i < static_cast<int>(pages.size()); i++) {
        const std::string label = i18n::tr(pages[static_cast<size_t>(i)]);
        const double w = textWidth(label, 14, true) + 40;
        const Rect r{x, tabY, w, 40};
        const bool on = i == g.settingsPage, hov = hot(r, SetTab, i);
        if (on) { src(cr, color("secondary_container")); rrect(cr, r.x, r.y, r.w, r.h, 20); cairo_fill(cr); }
        else if (hov) { src(cr, color("on_surface"), 0.08); rrect(cr, r.x, r.y, r.w, r.h, 20); cairo_fill(cr); }
        text(cr, label, r.x, r.y + 10, 14, true, color(on ? "on_secondary_container" : "on_surface_variant"), 1, r.w, 1);
        x += w + 8;
    }
    const Rect view{area.x, tabY + 40 + 8, area.w, area.y + area.h - (tabY + 40 + 8) - 12};
    const double x0 = area.x + kSetPad, x1 = area.x + area.w - kSetPad;
    g.sliderTracks.clear();
    cairo_save(cr);
    cairo_rectangle(cr, view.x, view.y, view.w, view.h);
    cairo_clip(cr);
    double y = view.y - g.settingsScroll;
    const double startY = y;
    const auto& rows = settingRows();
    for (size_t i = 0; i < rows.size(); i++)
        if (rows[i].page == g.settingsPage) drawSettingRow(cr, rows[i], static_cast<int>(i), x0, x1, y, view);
    g.settingsMax = std::max(0.0, (y - startY) - view.h);
    g.settingsScroll = std::clamp(g.settingsScroll, 0.0, g.settingsMax);
    cairo_restore(cr);
}

// ---- the mouse ---------------------------------------------------------------------------------------------------------------------------
// The value a slider gets from the pointer, snapped to its step.
void dragSliderTo(int rowIndex) {
    const auto track = g.sliderTracks.find(rowIndex);
    if (track == g.sliderTracks.end()) return;
    const SRow& row = settingRows()[static_cast<size_t>(rowIndex)];
    const double t = std::clamp((g.px - track->second.x) / track->second.w, 0.0, 1.0);
    const double v = std::clamp(std::round((row.min + t * (row.max - row.min)) / row.step) * row.step, row.min, row.max);
    const std::string text = std::to_string(static_cast<int>(v));
    if (text != row.get()) { row.set(text); g.dirty = true; }
}

// A click on a control of the settings page: arg is the row (thousands) and the option of it.
void clickSetting(int id, int arg) {
    const int rowIndex = arg / 1000, opt = arg % 1000;
    if (rowIndex < 0 || rowIndex >= static_cast<int>(settingRows().size())) return;
    const SRow& row = settingRows()[static_cast<size_t>(rowIndex)];
    if (id == SetToggle) row.set(row.get() == "1" ? "0" : "1");
    else if (id == SetSegment) { if (opt < static_cast<int>(row.choices.size())) row.set(row.choices[static_cast<size_t>(opt)].first); }
    else if (id == SetChip) { const Choices c = chipChoices(row); if (opt < static_cast<int>(c.size())) row.set(c[static_cast<size_t>(opt)].first); }
    else if (id == SetSlider) { g.dragSlider = rowIndex; dragSliderTo(rowIndex); }
    g.dirty = true;
}

// ---- what the choice of a font offers ------------------------------------------------------------------------------------------------------
std::string runCapture(const std::vector<std::string>& argv, int timeoutMs, bool& ok, int* exitCode);  // proc.h
// (those with letters: the icon and emoji fonts are left out)
std::vector<std::string> monospaceFamilies() {
    bool ok = false;
    std::set<std::string> seen;
    std::stringstream ss(runCapture({"fc-list", ":spacing=mono:lang=en", "family"}, 2000, ok, nullptr));
    for (std::string line; std::getline(ss, line);) {
        std::string family = line.substr(0, line.find(','));
        while (!family.empty() && family.back() == ' ') family.pop_back();
        if (!family.empty()) seen.insert(family);
    }
    return {seen.begin(), seen.end()};
}
