// Dashboard > Notes.
void dashNotesPaint(DashCtx& X) { X.text(i18n::tr("Notes"), 20, true, 0, X.h / 2, "on_surface_variant", 1, X.w, 1); }
const DashTab kDashNotes{"notes", "notes", "Notes", 640, 290, dashNotesPaint};
