// Dashboard > Notifications.
void dashNotificationsPaint(DashCtx& X) { X.text(i18n::tr("Notifications"), 20, true, 0, X.h / 2, "on_surface_variant", 1, X.w, 1); }
const DashTab kDashNotifications{"notifications", "bell", "Notifications", 640, 290, dashNotificationsPaint};
