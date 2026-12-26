// Dashboard > Home.
void dashHomePaint(DashCtx& X) { X.text(i18n::tr("Home"), 20, true, 0, X.h / 2, "on_surface_variant", 1, X.w, 1); }
const DashTab kDashHome{"home", "home", "Home", 640, 290, dashHomePaint};
