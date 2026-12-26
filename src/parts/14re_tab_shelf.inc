// Dashboard > Shelf.
void dashShelfPaint(DashCtx& X) { X.text(i18n::tr("Shelf"), 20, true, 0, X.h / 2, "on_surface_variant", 1, X.w, 1); }
const DashTab kDashShelf{"shelf", "inbox", "Shelf", 640, 290, dashShelfPaint};
