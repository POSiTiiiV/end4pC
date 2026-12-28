// In-app Settings for windows that do not otherwise have a settings page.
#pragma once

struct AppNameMenu {
    Rect button, row;
    bool open = false;
    bool buttonHovered = false, rowHovered = false;

    bool hover(double px, double py, bool inside) {
        const bool overButton = inside && button.contains(px, py);
        const bool overRow = inside && open && row.contains(px, py);
        const bool changed = overButton != buttonHovered || overRow != rowHovered;
        buttonHovered = overButton;
        rowHovered = overRow;
        return changed;
    }

    void drawButton(cairo_t* cr, const Rect& rect, double px, double py) {
        button = rect;
        const bool hover = rect.contains(px, py);
        src(cr, color(open ? "secondary_container" : hover ? "surface_container_highest" : "surface_container_high"));
        rrect(cr, rect.x, rect.y, rect.w, rect.h, rect.h / 2);
        cairo_fill(cr);
        icon(cr, "settings", rect.x + (rect.w - 22) / 2, rect.y + (rect.h - 22) / 2, 22,
             color(open ? "on_secondary_container" : "on_surface"));
    }

    void drawPopup(cairo_t* cr, int width, double px, double py, bool hidden) {
        if (!open || button.w == 0) { row = {}; return; }
        const double w = std::min(290.0, width - 24.0);
        const double x = std::clamp(button.x + button.w - w, 12.0, width - w - 12.0);
        const double y = button.y + button.h + 8;
        src(cr, color("surface_container_high"));
        rrect(cr, x, y, w, 96, 20);
        cairo_fill(cr);
        text(cr, i18n::tr("Settings"), x + 16, y + 12, 14, true, color("on_surface_variant"), 1, w - 32);
        row = {x + 6, y + 38, w - 12, 50};
        if (row.contains(px, py)) {
            src(cr, color("surface_container_highest"));
            rrect(cr, row.x, row.y, row.w, row.h, 14);
            cairo_fill(cr);
        }
        text(cr, i18n::tr("Hide app name and icon"), row.x + 10, row.y + 15, 15, false, color("on_surface"), 1, row.w - 46);
        if (hidden) icon(cr, "check-circle", row.x + row.w - 30, row.y + (row.h - 20) / 2, 20, color("primary"));
    }

    bool press(double px, double py, AppNameDisplay& preference) {
        if (button.contains(px, py)) {
            open = !open;
            return true;
        }
        if (!open) return false;
        if (row.contains(px, py)) preference.setHidden(!preference.hidden);
        else open = false;
        return true;
    }
};
