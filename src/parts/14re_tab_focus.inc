// Dashboard > Focus.
void dashFocusPaint(DashCtx& X) { X.text(i18n::tr("Focus"), 20, true, 0, X.h / 2, "on_surface_variant", 1, X.w, 1); }
const DashTab kDashFocus{"focus", "stopwatch", "Focus", 640, 290, dashFocusPaint};
