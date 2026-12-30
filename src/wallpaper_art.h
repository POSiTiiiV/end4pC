// The cut-out file, the depth file and the drawn name of a wallpaper, for the transitions of wallpaper_subject.h: used by the shell and by the preview in Settings.
#pragma once

#include <cstdlib>
#include <string>
#include <sys/stat.h>

#include <pango/pangocairo.h>

#include "hidpi.h"
#include "wallpaper_subject.h"

inline bool fileHasContent(const std::string& path) {
    struct stat st{};
    return stat(path.c_str(), &st) == 0 && st.st_size > 0;
}
inline std::string cutoutFile(const std::string& path, const struct stat& st) {
    const char *cache = std::getenv("XDG_CACHE_HOME"), *home = std::getenv("HOME");
    return (cache && *cache ? std::string(cache) : std::string(home ? home : "") + "/.cache") + "/end4pC/cutouts/" + wallpaper::cutoutName(path, st.st_mtime, st.st_size);
}

// How near everything is in that picture; made before the cut-out.
inline std::string depthFile(const std::string& cutout) { return cutout.substr(0, cutout.rfind('.')) + "-depth.png"; }

// The name of the picture in heavy letters, white on nothing, as large as the screen lets it be; `box`: where it is (middle, size; 0..1).
inline cairo_surface_t* renderPictureTitle(std::string title, int w, int h, double scale, float box[4]) {
    if (title.size() > 14) {  // two lines, cut at the space nearest to the middle
        size_t best = std::string::npos;
        for (size_t i = title.find(' '); i != std::string::npos; i = title.find(' ', i + 1))
            if (best == std::string::npos || std::abs(2.0 * i - title.size()) < std::abs(2.0 * best - title.size())) best = i;
        if (best != std::string::npos) title[best] = '\n';
    }
    cairo_surface_t* surf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, hidpi::bufferExtent(w, scale), hidpi::bufferExtent(h, scale));
    cairo_surface_set_device_scale(surf, scale, scale);
    cairo_t* cr = cairo_create(surf);
    PangoLayout* layout = pango_cairo_create_layout(cr);
    PangoFontDescription* fd = pango_font_description_from_string("Sans");
    pango_font_description_set_weight(fd, PANGO_WEIGHT_HEAVY);
    pango_layout_set_text(layout, title.c_str(), -1);
    pango_layout_set_alignment(layout, PANGO_ALIGN_CENTER);
    pango_layout_set_line_spacing(layout, 0.85f);
    PangoRectangle ink{};
    double size = 100;
    for (int pass = 0; pass < 2; pass++) {
        pango_font_description_set_absolute_size(fd, size * PANGO_SCALE);
        pango_layout_set_font_description(layout, fd);
        pango_layout_get_pixel_extents(layout, &ink, nullptr);
        if (ink.width <= 0 || ink.height <= 0) break;
        if (pass == 0) size *= std::min(w * 0.86 / ink.width, h * 0.46 / ink.height);
    }
    if (ink.width > 0 && ink.height > 0) {
        cairo_set_source_rgb(cr, 1, 1, 1);
        cairo_move_to(cr, (w - ink.width) / 2.0 - ink.x, (h - ink.height) / 2.0 - ink.y);
        pango_cairo_show_layout(cr, layout);
        const float at[4] = {0.5f, 0.5f, (ink.width + 4.f) / w, (ink.height + 4.f) / h};
        std::copy(at, at + 4, box);
    }
    pango_font_description_free(fd);
    g_object_unref(layout);
    cairo_destroy(cr);
    return surf;
}
