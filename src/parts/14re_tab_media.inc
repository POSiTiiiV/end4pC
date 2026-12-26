// Dashboard > Media.
void dashMediaPaint(DashCtx& X) { X.text(i18n::tr("Media"), 20, true, 0, X.h / 2, "on_surface_variant", 1, X.w, 1); }
const DashTab kDashMedia{"media", "music-note", "Media", 640, 290, dashMediaPaint};
