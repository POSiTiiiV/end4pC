// Dashboard > Tasks.
void dashTasksPaint(DashCtx& X) { X.text(i18n::tr("Tasks"), 20, true, 0, X.h / 2, "on_surface_variant", 1, X.w, 1); }
const DashTab kDashTasks{"tasks", "checklist", "Tasks", 640, 290, dashTasksPaint};
