// Dashboard > Clipboard.
void dashClipboardPaint(DashCtx& X) { X.text(i18n::tr("Clipboard"), 20, true, 0, X.h / 2, "on_surface_variant", 1, X.w, 1); }
const DashTab kDashClipboard{"clipboard", "clipboard", "Clipboard", 640, 290, dashClipboardPaint};
