// Dashboard > Controls.
void dashControlsPaint(DashCtx& X) { X.text(i18n::tr("Controls"), 20, true, 0, X.h / 2, "on_surface_variant", 1, X.w, 1); }
const DashTab kDashControls{"controls", "tuning", "Controls", 640, 290, dashControlsPaint};
