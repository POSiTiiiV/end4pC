// Dashboard > Wallpapers.
void dashWallpapersPaint(DashCtx& X) { X.text(i18n::tr("Wallpapers"), 20, true, 0, X.h / 2, "on_surface_variant", 1, X.w, 1); }
const DashTab kDashWallpapers{"wallpapers", "gallery", "Wallpapers", 640, 290, dashWallpapersPaint};
