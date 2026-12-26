// Dashboard > Notes: the notes of Tools > Notes (the same files, src/tools/notes_store.inc), a list and the editor beside it.
time_t mtimeOf(const std::string& path) { struct stat st{}; return stat(path.c_str(), &st) == 0 ? st.st_mtime : 0; }
std::string envDir(const char* var, const std::string& fallback) { const char* v = std::getenv(var); return v && *v ? v : fallback; }
#include "../tools/notes_store.inc"

enum { NtSearch = 0, NtNew, NtText, NtTask, NtPin, NtTrash, NtUndo, NtRow = 100, NtBox = 3000 };
constexpr double kNtW = 828, kNtH = 384, kNtListW = 252, kNtRowH = 62, kNtRowGap = 6, kNtTop = 52, kNtPx = 15;
constexpr size_t kNtMax = 100 * 1024;  // (every key lays out the whole text, on the thread of the bar)
struct DashNotes {
    notes_ui::NoteStore store;
    notes_ui::TextEditor ed;
    std::vector<int> order;    // the notes of the list, by index
    std::vector<int> boxes;    // the tick of each checkbox that shows: its place in the text
    int open = -1;
    std::string last, trashed;  // the note to open again; the one just deleted
    const char* problem = nullptr;  // why the note that was clicked does not open
    bool trashedPin = false, focus = false, dirty = false, failed = false, pressed = false, select = false;
    DashField search;
    textsel::Clicks clicks;
    unsigned styledRev = ~0u;
    double scroll = 0, listScroll = 0;
    timespec dirAt{};
    Clock::time_point editedAt{}, dirtyAt{}, checkedAt{}, trashedAt{};
};
DashNotes g_dn;
Rect dnTextBox() { return {kNtListW + 16 + 22, 52, kNtW - kNtListW - 16 - 44, kNtH - 52 - 14}; }

timespec dnDirTime() {  // (every write of a note is a rename in this folder)
    struct stat st{};
    return stat(notes_ui::notesDir().c_str(), &st) == 0 ? st.st_mtim : timespec{};
}
std::string dnTitle(const std::string& s) {
    std::istringstream in(s);
    for (std::string line; std::getline(in, line);) {
        const mdedit::Prefix p = mdedit::prefixOf(line);
        line.erase(0, static_cast<size_t>(p.length));
        if (line.find_first_not_of(" \t\r") != std::string::npos) return line.substr(0, 200);
    }
    return "";
}
void dnSort() {
    const std::string q = lowerCopy(g_dn.search.text);
    auto& notes = g_dn.store.notes;
    g_dn.order.clear();
    for (size_t i = 0; i < notes.size(); i++)
        if (q.empty() || lowerCopy(notes[i].content + notes[i].file).find(q) != std::string::npos) g_dn.order.push_back(static_cast<int>(i));
    std::stable_sort(g_dn.order.begin(), g_dn.order.end(), [&](int a, int b) {
        const auto &x = notes[static_cast<size_t>(a)], &y = notes[static_cast<size_t>(b)];
        return x.pinned != y.pinned ? x.pinned : x.mtime != y.mtime ? x.mtime > y.mtime : x.id > y.id;
    });
}
int dnFind(const std::string& id) {
    for (size_t i = 0; i < g_dn.store.notes.size(); i++) if (g_dn.store.notes[i].id == id) return static_cast<int>(i);
    return -1;
}

// The text of the open note goes to its file. False: it could not be written, it stays in the editor.
bool dnSave() {
    DashNotes& N = g_dn;
    if (!N.dirty || N.open < 0) { N.dirty = false; return true; }
    notes_ui::Note& n = N.store.notes[static_cast<size_t>(N.open)];
    N.last = n.id;
    bool ok = false;
    if (n.linked()) {
        const notes_ui::LinkedSave r = notes_ui::saveLinkedNote(n, N.ed.s);
        ok = r == notes_ui::LinkedSave::Saved;
        if (!ok) {  // the file belongs to another program and changed, or it cannot be written: what was typed becomes a note
            const int i = N.store.create();
            N.store.notes[static_cast<size_t>(i)].content = N.ed.s;
            ok = N.store.save(N.store.notes[static_cast<size_t>(i)]);
            if (ok) { notes_ui::readLinkedNote(N.store.notes[static_cast<size_t>(N.open)]); N.open = i; N.last = N.store.notes[static_cast<size_t>(i)].id; }
            else N.store.notes.pop_back();
        }
    } else {
        n.content = N.ed.s;
        ok = N.store.save(n);
    }
    N.failed = !ok;
    N.dirty = !ok;
    N.editedAt = N.dirtyAt = Clock::now();  // (not saved: again after the same pause)
    N.dirAt = dnDirTime();
    dnSort();
    return ok;
}
void dnTrashed(const notes_ui::Note& n) { g_dn.trashed = n.id; g_dn.trashedPin = n.pinned; g_dn.trashedAt = Clock::now(); }
bool dnClose() {
    DashNotes& N = g_dn;
    if (!dnSave()) return false;
    if (N.open >= 0 && !N.store.notes[static_cast<size_t>(N.open)].linked() && notes_ui::NoteStore::blank(N.ed.s)) {
        const notes_ui::Note& n = N.store.notes[static_cast<size_t>(N.open)];
        if (access((notes_ui::trashDir() + "/" + n.id + ".md").c_str(), F_OK) == 0) dnTrashed(n);  // (it had a text)
        N.store.discardEmpty(N.open);
        dnSort();
    }
    N.open = -1;
    return true;
}
void dnOpen(const std::string id) {  // (a copy: closing the open note may move the one it came from)
    DashNotes& N = g_dn;
    if (!dnClose()) return;
    const int i = dnFind(id);
    if (i < 0) return;
    notes_ui::Note& n = N.store.notes[static_cast<size_t>(i)];
    const bool read = !n.linked() || notes_ui::readLinkedNote(n);
    N.store.refresh(n);
    N.problem = !read ? "The file could not be read" : n.content.size() > kNtMax ? "Too long for here, open it in Tools" : nullptr;
    if (N.problem) return;
    N.open = i;
    N.last = id;
    N.ed.set(n.content);
    N.scroll = 0;
}
void dnNew() {
    DashNotes& N = g_dn;
    if (!dnClose()) return;
    N.search = {};
    N.problem = nullptr;
    N.open = N.store.create();
    N.last = N.store.notes[static_cast<size_t>(N.open)].id;
    N.ed.set("");
    N.scroll = N.listScroll = 0;
    N.focus = true;
    dnSort();
}
// Reads the folder again when another program wrote in it. What is being typed stays (dnSave looks at the file before it writes).
bool dnReload() {
    DashNotes& N = g_dn;
    const timespec now = dnDirTime();
    if (now.tv_sec == N.dirAt.tv_sec && now.tv_nsec == N.dirAt.tv_nsec) return false;
    if (N.dirty || (N.open >= 0 && N.ed.s.empty())) return false;
    N.dirAt = now;
    N.store.load();
    N.open = N.open < 0 ? -1 : dnFind(N.last);
    if (N.open >= 0 && N.store.notes[static_cast<size_t>(N.open)].content != N.ed.s) N.ed.reload(N.store.notes[static_cast<size_t>(N.open)].content);
    if (N.open < 0) N.focus = false;
    dnSort();
    return true;
}
void dashNotesShow(App&, bool on) {
    DashNotes& N = g_dn;
    if (!on) { dnClose(); N.focus = N.search.focus = N.select = N.pressed = false; return; }
    gnInitMeasure();
    N.ed.px = kNtPx;
    if (N.dirty) return;  // (it could not be saved the last time)
    N.search = {};
    N.dirAt = dnDirTime();
    N.store.load();
    N.open = -1;
    N.listScroll = 0;
    dnSort();
    if (dnFind(N.last) >= 0) dnOpen(N.last);
    else if (!N.order.empty()) dnOpen(N.store.notes[static_cast<size_t>(N.order[0])].id);
}

// Headings are big, the marks of a checkbox make room for the box that is drawn over them, a ticked line is struck out.
PangoLayout* dnLayout() {
    DashNotes& N = g_dn;
    PangoLayout* lay = N.ed.layout(dnTextBox().w);
    pango_layout_set_spacing(lay, 4 * PANGO_SCALE);  // (checkboxes do not touch)
    if (N.styledRev == N.ed.rev) return lay;
    N.styledRev = N.ed.rev;
    PangoAttrList* list = pango_attr_list_new();
    const auto add = [&](PangoAttribute* a, size_t from, size_t to) { a->start_index = static_cast<guint>(from); a->end_index = static_cast<guint>(to); pango_attr_list_insert(list, a); };
    const std::string& s = N.ed.s;
    for (size_t a = 0; a <= s.size();) {
        const size_t b = std::min(s.find('\n', a), s.size()), mark = a + static_cast<size_t>(mdedit::prefixOf(s.substr(a, b - a)).length);
        const mdedit::Prefix p = mdedit::prefixOf(s.substr(a, b - a));
        if (p.kind == mdedit::Kind::Heading) {
            add(pango_attr_scale_new(p.level == 1 ? 1.5 : p.level == 2 ? 1.28 : 1.12), a, b);
            add(pango_attr_weight_new(PANGO_WEIGHT_BOLD), a, b);
            add(pango_attr_foreground_alpha_new(0x5000), a, mark);
        } else if (p.kind == mdedit::Kind::Task) {
            add(pango_attr_foreground_alpha_new(1), a, mark);
            if (p.done) { add(pango_attr_strikethrough_new(TRUE), mark, b); add(pango_attr_foreground_alpha_new(0x8000), mark, b); }
        }
        a = b + 1;
    }
    pango_layout_set_attributes(lay, list);
    pango_attr_list_unref(list);
    return lay;
}
double dnMaxScroll() { dnLayout(); return std::max(0.0, g_dn.ed.contentHeight() + 8 - dnTextBox().h); }
void dnFollowCaret() {
    DashNotes& N = g_dn;
    dnLayout();
    double x = 0, y = 0, h = 0;
    N.ed.caret(N.ed.cur, x, y, h);
    if (y < N.scroll) N.scroll = y;
    else if (y + h > N.scroll + dnTextBox().h) N.scroll = y + h - dnTextBox().h;
    N.scroll = std::clamp(N.scroll, 0.0, dnMaxScroll());
}
void dnEdited() {
    g_dn.editedAt = Clock::now();
    if (!std::exchange(g_dn.dirty, true)) g_dn.dirtyAt = g_dn.editedAt;
}
void dnApply(const MdEditResult& r) {
    notes_ui::TextEditor& ed = g_dn.ed;
    if (!r.changed) return;
    ed.replace(r.from, r.to, r.with, false);
    ed.anc = r.anc;
    ed.cur = r.cur;
    dnEdited();
}

double dnListMax() { return std::max(0.0, g_dn.order.size() * (kNtRowH + kNtRowGap) - kNtRowGap - (kNtH - kNtTop)); }
void dnListPaint(DashCtx& X) {
    DashNotes& N = g_dn;
    dashFieldPaint(X, N.search, NtSearch, "magnifer", i18n::tr("Search notes"), 0, 0, kNtListW - 48);
    X.hit(NtNew, kNtListW - 40, 0, 40, 40);
    X.card(kNtListW - 40, 0, 40, 40, "primary", 14);
    if (X.hot(NtNew)) { roundedRect(X.cr, kNtListW - 40, 0, 40, 40, 14); setSource(X.cr, X.app.color("on_primary"), X.down(NtNew) ? 0.2 : 0.1); cairo_fill(X.cr); }
    setSource(X.cr, X.app.color("on_primary"));
    roundedRect(X.cr, kNtListW - 28, 18.7, 16, 2.6, 1.3);
    roundedRect(X.cr, kNtListW - 21.3, 12, 2.6, 16, 1.3);
    cairo_fill(X.cr);
    N.listScroll = std::clamp(N.listScroll, 0.0, dnListMax());
    cairo_save(X.cr);
    cairo_rectangle(X.cr, 0, kNtTop, kNtListW, kNtH - kNtTop);
    cairo_clip(X.cr);
    for (size_t k = 0; k < N.order.size(); k++) {
        const double y = kNtTop + k * (kNtRowH + kNtRowGap) - N.listScroll, top = std::max(y, kNtTop), bottom = std::min(y + kNtRowH, kNtH);
        if (bottom <= top) continue;
        const int id = NtRow + static_cast<int>(k);
        const notes_ui::Note& n = N.store.notes[static_cast<size_t>(N.order[k])];
        const bool on = N.order[k] == N.open;
        X.hit(id, 0, top, kNtListW, bottom - top);
        X.card(0, y, kNtListW, kNtRowH, on ? "secondary_container" : X.hot(id) ? "surface_container_highest" : "surface_container_high", 20);
        const std::string& text = on ? N.ed.s : n.content;
        const std::string title = n.linked() ? n.filename() : dnTitle(text);
        const char* ink = on ? "on_secondary_container" : "on_surface";
        dashLine(X, title.empty() ? i18n::tr("New note") : title, 14, true, 18, y + 22, kNtListW - 36 - (n.pinned ? 22 : 0), ink, title.empty() ? 0.6 : 1);
        if (n.pinned) drawIcon(X.cr, "pin", kNtListW - 34, y + 13, 17, X.app.color(on ? ink : "primary"), true);
        std::tm tm{};
        localtime_r(&n.mtime, &tm);
        dashLine(X, clkDayKey(tm) == clkDayKey(clkLocalTm()) ? clkFormat("%H:%M", tm) : clkFormat("%d %b %Y", tm), 12, false, 18, y + 43, kNtListW - 36, on ? ink : "on_surface_variant", on ? 0.8 : 1);
    }
    cairo_restore(X.cr);
    if (N.order.empty()) X.text(i18n::tr(N.search.text.empty() ? "No notes yet" : "Nothing found"), 14, false, 0, kNtTop + 40, "on_surface_variant", 1, kNtListW, 1);
}
void dnEditorPaint(DashCtx& X) {
    DashNotes& N = g_dn;
    const double x = kNtListW + 16, w = kNtW - x;
    X.card(x, 0, w, kNtH, "surface_container_high", 28);
    if (N.open < 0) {
        dashEmpty(X, "notes", i18n::tr(N.problem ? N.problem : "Write something down"), i18n::tr("Notes are plain Markdown files, also in Tools"), x, w, kNtH / 2 - 10);
        dashPill(X, NtNew, "pen", i18n::tr("New note"), x + w / 2 - 60, kNtH / 2 + 72, 40, true);
        return;
    }
    const notes_ui::Note& n = N.store.notes[static_cast<size_t>(N.open)];
    X.text(i18n::tr(N.failed ? "Could not save the note" : N.dirty ? "Saving…" : "Saved"), 12, false, x + 22, 28, N.failed ? "error" : "on_surface_variant");
    dashIconButton(X, NtTrash, n.linked() ? "link-broken" : "trash-bin-minimalistic", x + w - 50, 10, 36);
    dashIconButton(X, NtPin, "pin", x + w - 90, 10, 36, n.pinned);
    dashIconButton(X, NtTask, "checklist-minimalistic", x + w - 130, 10, 36);

    notes_ui::TextEditor& ed = N.ed;
    const Rect t = dnTextBox();
    X.hit(NtText, x, t.y - 4, w, kNtH - t.y + 4);
    N.scroll = std::clamp(N.scroll, 0.0, dnMaxScroll());
    PangoLayout* lay = dnLayout();
    cairo_save(X.cr);
    cairo_rectangle(X.cr, t.x - 8, t.y, t.w + 16, t.h);
    cairo_clip(X.cr);
    cairo_translate(X.cr, t.x, t.y - N.scroll);
    if (ed.s.empty()) X.text(i18n::tr("Write something here..."), kNtPx, false, 0, 11, "on_surface_variant", 0.7);
    for (const Rect& s : ed.selectionRects()) { setSource(X.cr, X.app.color("primary"), 0.3); cairo_rectangle(X.cr, s.x, s.y, s.w, s.h); cairo_fill(X.cr); }
    setSource(X.cr, X.app.color("on_surface"));
    pango_cairo_update_layout(X.cr, lay);
    cairo_move_to(X.cr, 0, 0);
    pango_cairo_show_layout(X.cr, lay);
    N.boxes.clear();
    for (size_t a = 0; a <= ed.s.size();) {
        const size_t b = std::min(ed.s.find('\n', a), ed.s.size());
        const mdedit::Prefix p = mdedit::prefixOf(ed.s.substr(a, b - a));
        double bx = 0, by = 0, bh = 0;
        if (p.kind == mdedit::Kind::Task) {
            ed.caret(static_cast<int>(a) + p.indent, bx, by, bh);
            const double y = by + (bh - 18) / 2, hy = t.y - N.scroll + y;
            if (hy > t.y - 18 && hy < t.y + t.h) {
                const int id = NtBox + static_cast<int>(N.boxes.size());
                N.boxes.push_back(static_cast<int>(ed.s.find('[', a)) + 1);
                if (hy >= t.y - 4 && hy + 22 <= kNtH) X.hit(id, t.x + bx - 4, hy - 2, 26, 22);
                roundedRect(X.cr, bx, y, 18, 18, 6);
                setSource(X.cr, X.app.color(p.done ? "primary" : "on_surface_variant"), p.done ? 1 : X.hot(id) ? 0.5 : 0.28);
                cairo_fill(X.cr);
                if (p.done) {
                    setSource(X.cr, X.app.color("on_primary"));
                    cairo_set_line_width(X.cr, 2.2);
                    cairo_set_line_cap(X.cr, CAIRO_LINE_CAP_ROUND);
                    cairo_set_line_join(X.cr, CAIRO_LINE_JOIN_ROUND);
                    cairo_move_to(X.cr, bx + 4.8, y + 9.4);
                    cairo_line_to(X.cr, bx + 7.8, y + 12.4);
                    cairo_line_to(X.cr, bx + 13.4, y + 6.2);
                    cairo_stroke(X.cr);
                }
            }
        }
        a = b + 1;
    }
    if (N.focus) {
        double cx = 0, cy = 0, ch = 0;
        ed.caret(ed.cur, cx, cy, ch);
        roundedRect(X.cr, cx - 1, cy, 2, ch, 1);
        setSource(X.cr, X.app.color("primary"));
        cairo_fill(X.cr);
    }
    cairo_restore(X.cr);
    if (const double max = dnMaxScroll(); max > 0) {
        const double th = std::max(28.0, t.h * t.h / (max + t.h));
        roundedRect(X.cr, x + w - 9, t.y + (t.h - th) * N.scroll / max, 4, th, 2);
        setSource(X.cr, X.app.color("on_surface_variant"), 0.35);
        cairo_fill(X.cr);
    }
}
void dashNotesPaint(DashCtx& X) {
    dnListPaint(X);
    dnEditorPaint(X);
    if (!g_dn.trashed.empty()) dashPill(X, NtUndo, "undo-left", i18n::tr("Note deleted") + std::string("  ·  ") + i18n::tr("Undo"), 0, kNtH - 40, 40, true);
}

void dashNotesClick(App& app, int id, double, double, uint32_t button) {
    DashNotes& N = g_dn;
    if (button != 0x110) return;
    N.search.focus = id == NtSearch;
    if (id == NtSearch) N.focus = false;
    else if (id == NtNew) dnNew();
    else if (id >= NtBox && id < NtBox + static_cast<int>(N.boxes.size())) {
        notes_ui::TextEditor& ed = N.ed;
        const int at = N.boxes[static_cast<size_t>(id - NtBox)], cur = ed.cur, anc = ed.anc;
        ed.replace(at, at + 1, ed.s[static_cast<size_t>(at)] == ' ' ? "x" : " ", false);
        ed.cur = cur;
        ed.anc = anc;
        dnEdited();
    } else if (id >= NtRow && id < NtRow + static_cast<int>(N.order.size())) {
        N.focus = false;
        dnOpen(N.store.notes[static_cast<size_t>(N.order[static_cast<size_t>(id - NtRow)])].id);
    } else if (N.open >= 0 && id == NtTask) {
        dnApply(mdApply(N.ed.s, N.ed.anc, N.ed.cur, MdAct::Task));
        N.focus = true;
        dnFollowCaret();
    } else if (N.open >= 0 && id == NtPin && !N.ed.s.empty() && dnSave()) {
        notes_ui::Note& n = N.store.notes[static_cast<size_t>(N.open)];
        n.pinned = !n.pinned;
        N.failed = !N.store.savePins();
        N.dirAt = dnDirTime();
        dnSort();
    } else if (N.open >= 0 && id == NtTrash && dnSave()) {
        const notes_ui::Note n = N.store.notes[static_cast<size_t>(N.open)];
        const bool file = n.linked() || access(notes_ui::NoteStore::pathOf(n.id).c_str(), F_OK) == 0;
        if (!N.store.trash(N.open)) { N.failed = true; return; }
        N.open = -1;
        N.focus = false;
        N.store.savePins();
        N.dirAt = dnDirTime();
        if (file) dnTrashed(n);
        dnSort();
        if (!N.order.empty()) dnOpen(N.store.notes[static_cast<size_t>(N.order[0])].id);
    } else if (id == NtUndo) {
        const std::string back = std::exchange(N.trashed, "");
        const int i = back.rfind("file:", 0) == 0 ? N.store.link(back.substr(5)) : N.store.restore(back, N.trashedPin);  // (of a linked file only the link was removed)
        if (i < 0) return;
        N.store.notes[static_cast<size_t>(i)].pinned = N.trashedPin;
        N.store.savePins();
        N.dirAt = dnDirTime();
        dnSort();
        dnOpen(back);
    }
    (void)app;
}
void dashNotesDrag(App& app, int id, double x, double y, bool done) {
    DashNotes& N = g_dn;
    if (id != NtText || N.open < 0) return;
    const Rect t = dnTextBox();
    dnLayout();
    if (!N.pressed) {
        N.pressed = N.focus = true;
        N.search.focus = false;
        N.select = editorPress(N.ed, N.clicks, N.ed.indexAt(x - t.x, y - t.y + N.scroll), x, y, dashMod(app, XKB_MOD_NAME_SHIFT));
    } else if (N.select && !done) {
        if (y < t.y) N.scroll -= 12;
        else if (y > t.y + t.h) N.scroll += 12;
        N.scroll = std::clamp(N.scroll, 0.0, dnMaxScroll());
        N.ed.moveTo(N.ed.indexAt(x - t.x, y - t.y + N.scroll), true);
    }
    if (done) N.pressed = N.select = false;
}
bool dashNotesScroll(App& app, int, int dir) {
    if (dashBodyX(app) < kNtListW) g_dn.listScroll = std::clamp(g_dn.listScroll + dir * 60.0, 0.0, dnListMax());
    else g_dn.scroll = std::clamp(g_dn.scroll + dir * 48.0, 0.0, dnMaxScroll());
    return true;
}
bool dashNotesKey(App& app, uint32_t key) {
    DashNotes& N = g_dn;
    if (!app.xkbState) return false;
    const bool ctrl = dashMod(app, XKB_MOD_NAME_CTRL);
    const xkb_keysym_t sym = xkb_keysym_to_lower(xkb_state_key_get_one_sym(app.xkbState, key + 8));
    if (ctrl && sym == XKB_KEY_n) { dnNew(); return true; }
    if (N.search.focus) {
        const bool used = dashFieldKey(app, N.search, key);
        if (N.search.entered && !N.order.empty()) { N.search.focus = false; dnOpen(N.store.notes[static_cast<size_t>(N.order[0])].id); }
        N.listScroll = 0;
        dnSort();
        return used;
    }
    if (N.open < 0) return false;
    if (!N.focus) { N.focus = key == KEY_ENTER; return N.focus; }
    if (key == KEY_ESC) { N.focus = false; dnSave(); return true; }
    dnLayout();
    const unsigned before = N.ed.rev;
    bool used = true;
    if (ctrl && sym == XKB_KEY_v) {
        std::string clip;
        if (notes_ui::clipboardPaste(clip)) N.ed.insert(clip);
    } else if (const MdEditResult r = key == KEY_ENTER && !N.ed.hasSel() ? mdEnter(N.ed.s, N.ed.cur) : MdEditResult{}; r.changed) dnApply(r);
    else used = editorKey(app, N.ed, key, std::floor(dnTextBox().h / (kNtPx * 1.5)));
    if (N.ed.rev != before) dnEdited();
    dnFollowCaret();
    return used;
}
bool dashNotesTick(App&) {
    DashNotes& N = g_dn;
    const auto now = Clock::now();
    bool redraw = false;
    if (N.dirty && (now - N.editedAt > std::chrono::milliseconds(600) || now - N.dirtyAt > std::chrono::seconds(5))) { dnSave(); redraw = true; }
    if (now - N.checkedAt > std::chrono::seconds(1)) { N.checkedAt = now; redraw = dnReload() || redraw; }
    if (!N.trashed.empty() && now - N.trashedAt > std::chrono::seconds(8)) { N.trashed.clear(); redraw = true; }
    return redraw;
}
const DashTab kDashNotes{"notes", "notes", "Notes", kNtW, kNtH, dashNotesPaint, dashNotesClick, dashNotesDrag, dashNotesScroll, dashNotesKey, dashNotesTick, dashNotesShow};
