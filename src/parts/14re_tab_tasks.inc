// Dashboard > Tasks: the to-do list of the shell (app.todo, the same as on the desktop), as a list or as a board with three columns. A task knows two
// more things here, whether it is being done and when it is due (see todoSaveBoard in 14c_todo_widget.inc).
struct TasksTab {
    int view = 0;
    DashField add, edit;
    std::string editing;  // the task that is edited: its text, and its place, which may change under it
    size_t editAt = 0;
    int scroll[4] = {};   // of the list and of the columns
    int from = -1, target = 0, column = 0;  // the task that is dragged and where it would go
    bool moved = false;
    double x0 = 0, y0 = 0, x = 0, y = 0;
    TodoItem gone;        // the last one that was deleted, for a while
    size_t goneAt = 0;
    std::chrono::steady_clock::time_point goneUntil{};
};
TasksTab g_tasks;
enum { kTkView = 1, kTkAdd = 5, kTkAddGo, kTkUndo, kTkEdit, kTkRow = 1000, kTkCheck = 2000, kTkFocus = 3000, kTkPen = 4000, kTkDrop = 5000 };
constexpr double kTkH = 380, kTkTop = 60, kTkRowH = 44, kTkSlot = 48, kTkListW = 616, kTkCardH = 56, kTkCardSlot = 62, kTkHead = 46, kTkColW = 268;
constexpr size_t kTkMost = 1000;  // shortcut: a list longer than this shows its first thousand (the ids above), page it if anybody gets there

int tkColumn(const TodoItem& t) { return t.done ? 2 : t.doing ? 1 : 0; }
std::vector<size_t> tkOf(const Todo& T, int column) {
    std::vector<size_t> out;
    for (size_t i = 0; i < std::min(T.items.size(), kTkMost); i++) if (tkColumn(T.items[i]) == column) out.push_back(i);
    return out;
}
void tkSave(App& app) { deskSave(app.todo); deskDraw(app, app.todo); }
// The place of the task that is edited; -1: none is, or it is gone.
int tkEdited(const std::vector<TodoItem>& items) {
    const TasksTab& K = g_tasks;
    if (!K.edit.focus) return -1;
    if (K.editAt < items.size() && items[K.editAt].text == K.editing) return static_cast<int>(K.editAt);
    for (size_t i = 0; i < items.size(); i++) if (items[i].text == K.editing) return static_cast<int>(i);
    return -1;
}
std::string tkEditText(const TodoItem& t) {  // its text, with the day it is due
    char day[40] = "";
    if (t.due) std::snprintf(day, sizeof day, " %04d-%02d-%02d", t.due / 10000, t.due / 100 % 100, t.due % 100);
    return t.text + day;
}
void tkEditDone(App& app, bool keep) {
    const int i = tkEdited(app.todo.items);
    g_tasks.edit.focus = false;
    const whentext::When W = whentext::parse(g_tasks.edit.text, clkLocalTm(), true);
    if (i < 0 || !keep || W.title.empty() || g_tasks.edit.text == tkEditText(app.todo.items[static_cast<size_t>(i)])) return;  // (nothing was typed: a "tomorrow" in an old text stays there)
    app.todo.items[static_cast<size_t>(i)].text = W.title;
    app.todo.items[static_cast<size_t>(i)].due = W.day;
    tkSave(app);
}

// The end of a row or a card: what can be done with the task while the pointer is on it, or when it is due. Gives the room that is left.
double tkPaintEnd(DashCtx& X, const TodoItem& t, int i, double right, double cy) {
    const bool hot = g_tasks.from < 0 && (X.hot(kTkRow + i) || X.hot(kTkCheck + i) || X.hot(kTkFocus + i) || X.hot(kTkPen + i) || X.hot(kTkDrop + i));
    if (hot) {
        planButton(X, kTkDrop + i, right - 30, cy - 15, 30, 30, "trash-bin-minimalistic", "", "error_container", "on_error_container");
        planButton(X, kTkPen + i, right - 64, cy - 15, 30, 30, "pen", "", "secondary_container", "on_secondary_container");
        right -= 68;
        if (!t.done) { planButton(X, kTkFocus + i, right - 30, cy - 15, 30, 30, "stopwatch", "", "primary", "on_primary"); right -= 34; }
    } else if (t.due) {
        const int today = clkDayKey(clkLocalTm());
        const std::string s = calDayName(t.due);
        const double w = clkTextWidth(X.L, s, 12, true) + 20;
        const char* role = t.done ? "surface_container_high" : t.due < today ? "error_container" : t.due == today ? "tertiary_container" : "secondary_container";
        roundedRect(X.cr, right - w, cy - 12, w, 24, 12);
        setSource(X.cr, X.app.color(role));
        cairo_fill(X.cr);
        X.text(s, 12, true, right - w, cy, t.done ? "on_surface_variant" : t.due < today ? "on_error_container" : t.due == today ? "on_tertiary_container" : "on_secondary_container", 1, w, 1);
        right -= w + 4;
    }
    return right - 6;
}
void tkPaintCheck(DashCtx& X, const TodoItem& t, int i, double cx, double cy, const char* accent, const char* onAccent) {
    X.hit(kTkCheck + i, cx - 18, cy - 18, 36, 36);
    shapePath(X.cr, t.done ? "Cookie9Sided" : "Circle", cx - 11, cy - 11, 22);
    setSource(X.cr, X.app.color(accent), t.done ? 1 : X.hot(kTkCheck + i) ? 0.45 : 0.22);
    cairo_fill(X.cr);
    if (!t.done && !X.hot(kTkCheck + i)) return;
    cairo_move_to(X.cr, cx - 4.5, cy + 0.5); cairo_rel_line_to(X.cr, 3, 3); cairo_rel_line_to(X.cr, 6, -6.5);
    cairo_set_line_width(X.cr, 2);
    cairo_set_line_cap(X.cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_join(X.cr, CAIRO_LINE_JOIN_ROUND);
    setSource(X.cr, X.app.color(t.done ? onAccent : accent));
    cairo_stroke(X.cr);
}
void tkPaintRow(DashCtx& X, const TodoItem& t, int i, double x, double y, double w, bool lifted) {
    if (i == tkEdited(X.app.todo.items)) { dashFieldPaint(X, g_tasks.edit, kTkEdit, "pen", "", x, y, w, kTkRowH); return; }
    if (!lifted) X.hit(kTkRow + i, x, y, w, kTkRowH);
    X.card(x, y, w, kTkRowH, lifted ? "primary_container" : X.hot(kTkRow + i) ? "surface_container_highest" : "surface_container_high", 16);
    const double cy = y + kTkRowH / 2;
    tkPaintCheck(X, t, i, x + 24, cy, "primary", "on_primary");
    const double right = tkPaintEnd(X, t, i, x + w - 10, cy);
    const int tw = planFit(X, t.text, 14, !t.done, x + 48, cy, right - x - 48, lifted ? "on_primary_container" : "on_surface", t.done ? 0.5 : 1);
    if (t.done) { cairo_rectangle(X.cr, x + 48, cy, tw, 1.5); setSource(X.cr, X.app.color("on_surface"), 0.5); cairo_fill(X.cr); }
}

void tkPaintList(DashCtx& X) {
    TasksTab& K = g_tasks;
    const std::vector<TodoItem>& items = X.app.todo.items;
    const int n = static_cast<int>(std::min(items.size(), kTkMost)), fits = static_cast<int>((X.h - kTkTop + kTkSlot - kTkRowH) / kTkSlot);
    K.scroll[0] = std::clamp(K.scroll[0], 0, std::max(0, n - fits));
    const bool drag = K.moved && K.from >= 0 && K.from < n;
    std::vector<int> order;
    for (int i = 0; i < n; i++) if (!drag || i != K.from) order.push_back(i);
    if (drag) order.insert(order.begin() + std::clamp(K.target, 0, n - 1), -1);  // the gap where it would go
    for (int s = K.scroll[0]; s < n && s < K.scroll[0] + fits; s++)
        if (const int i = order[static_cast<size_t>(s)]; i >= 0) tkPaintRow(X, items[static_cast<size_t>(i)], i, 0, kTkTop + (s - K.scroll[0]) * kTkSlot, kTkListW, false);
    if (drag) tkPaintRow(X, items[static_cast<size_t>(K.from)], K.from, 0, std::clamp(K.y - kTkRowH / 2, kTkTop - 8, X.h - kTkRowH), kTkListW, true);
    if (!n) {
        shapePath(X.cr, "Cookie12Sided", (kTkListW - 132) / 2, kTkTop + 50, 132);
        setSource(X.cr, X.app.color("secondary_container"));
        cairo_fill(X.cr);
        drawIcon(X.cr, "check-circle", (kTkListW - 56) / 2, kTkTop + 88, 56, X.app.color("on_secondary_container"));
        X.text(i18n::tr("Nothing to do"), 16, true, 0, kTkTop + 210, "on_surface", 1, kTkListW, 1);
        X.text(i18n::tr("Type a task above, with its day if it has one: \"Pay rent friday\""), 13, false, 0, kTkTop + 234, "on_surface_variant", 1, kTkListW, 1);
    }

    // the ring: how much of it is done
    const double x = kTkListW + 12, w = X.w - x, h = X.h - kTkTop, d = 136, cx = x + w / 2, cy = kTkTop + 98;
    const int done = static_cast<int>(std::count_if(items.begin(), items.end(), [](const TodoItem& t) { return t.done; }));
    X.card(x, kTkTop, w, h, "tertiary_container", 28);
    cairo_set_line_width(X.cr, 14);
    cairo_set_line_cap(X.cr, CAIRO_LINE_CAP_ROUND);
    cairo_new_path(X.cr);
    cairo_arc(X.cr, cx, cy, d / 2 - 7, 0, 2 * M_PI);
    setSource(X.cr, X.app.color("on_tertiary_container"), 0.14);
    cairo_stroke(X.cr);
    if (done) {
        cairo_new_path(X.cr);
        cairo_arc(X.cr, cx, cy, d / 2 - 7, -M_PI / 2, -M_PI / 2 + 2 * M_PI * done / n);
        setSource(X.cr, X.app.color("tertiary"));
        cairo_stroke(X.cr);
    }
    X.text(std::to_string(n ? 100 * done / n : 0) + "%", 30, true, x, cy, "on_tertiary_container", 1, w, 1);
    X.text(n && done == n ? std::string(i18n::tr("All clear")) : std::to_string(n - done) + " " + i18n::tr("to do"), 20, true, x, kTkTop + 200, "on_tertiary_container", 1, w, 1);
    X.text(std::to_string(done) + " " + i18n::tr("done"), 13, false, x, kTkTop + 226, "on_tertiary_container", 0.8, w, 1);
}

void tkPaintCard(DashCtx& X, const TodoItem& t, int i, double x, double y, double w, bool lifted) {
    if (i == tkEdited(X.app.todo.items)) { dashFieldPaint(X, g_tasks.edit, kTkEdit, "pen", "", x, y, w, kTkCardH); return; }
    if (!lifted) X.hit(kTkRow + i, x, y, w, kTkCardH);
    roundedRect(X.cr, x, y, w, kTkCardH, 18);
    setSource(X.cr, X.app.color(lifted ? "primary" : "surface"));
    cairo_fill_preserve(X.cr);
    setSource(X.cr, X.app.color("on_surface"), !lifted && X.hot(kTkRow + i) ? 0.1 : 0.04);
    cairo_fill(X.cr);
    const double right = lifted ? x + w - 12 : tkPaintEnd(X, t, i, x + w - 10, y + kTkCardH / 2);
    planFit(X, t.text, 13, true, x + 14, y + kTkCardH / 2, right - x - 14, lifted ? "on_primary" : "on_surface", t.done && !lifted ? 0.6 : 1, 0, 2);
}
void tkPaintBoard(DashCtx& X) {
    static const struct { const char *name, *icon, *bg, *ink; } kCols[3] = {
        {"To do", "checklist-minimalistic", "secondary_container", "on_secondary_container"}, {"Doing", "bolt", "primary_container", "on_primary_container"}, {"Done", "check-circle", "tertiary_container", "on_tertiary_container"}};
    TasksTab& K = g_tasks;
    const std::vector<TodoItem>& items = X.app.todo.items;
    const bool drag = K.moved && K.from >= 0 && K.from < static_cast<int>(items.size());
    const double h = X.h - kTkTop;
    const int fits = static_cast<int>((h - kTkHead - 10 + kTkCardSlot - kTkCardH) / kTkCardSlot);
    for (int c = 0; c < 3; c++) {
        const double x = c * (kTkColW + 12);
        std::vector<size_t> in = tkOf(X.app.todo, c);
        X.card(x, kTkTop, kTkColW, h, kCols[c].bg, 28);
        drawIcon(X.cr, kCols[c].icon, x + 16, kTkTop + 13, 20, X.app.color(kCols[c].ink), true);
        X.text(i18n::tr(kCols[c].name), 16, true, x + 44, kTkTop + 23, kCols[c].ink);
        X.text(std::to_string(in.size()), 14, true, x, kTkTop + 23, kCols[c].ink, 0.8, kTkColW - 18, 2);
        constexpr size_t kGap = static_cast<size_t>(-1);
        if (drag) {
            in.erase(std::remove(in.begin(), in.end(), static_cast<size_t>(K.from)), in.end());
            if (K.column == c) in.insert(in.begin() + std::clamp(K.target, 0, static_cast<int>(in.size())), kGap);
        }
        int& scroll = K.scroll[1 + c];
        const int n = static_cast<int>(in.size());
        scroll = std::clamp(scroll, 0, std::max(0, n - fits));
        for (int s = scroll; s < n && s < scroll + fits; s++) {
            const size_t i = in[static_cast<size_t>(s)];
            const double y = kTkTop + kTkHead + (s - scroll) * kTkCardSlot;
            if (i != kGap) { tkPaintCard(X, items[i], static_cast<int>(i), x + 10, y, kTkColW - 20, false); continue; }
            roundedRect(X.cr, x + 10, y, kTkColW - 20, kTkCardH, 18);
            setSource(X.cr, X.app.color(kCols[c].ink), 0.12);
            cairo_fill(X.cr);
        }
        if (n > scroll + fits) X.text("+" + std::to_string(n - scroll - fits), 11, true, x, kTkTop + 23, kCols[c].ink, 0.7, kTkColW - 44, 2);
    }
    if (drag) tkPaintCard(X, items[static_cast<size_t>(K.from)], K.from, std::clamp(K.x - (kTkColW - 20) / 2, 0.0, X.w - kTkColW + 20), std::clamp(K.y - kTkCardH / 2, 0.0, X.h - kTkCardH), kTkColW - 20, true);
}

void dashTasksPaint(DashCtx& X) {
    TasksTab& K = g_tasks;
    planChoice(X, kTkView, {{"list-check", "List"}, {"align-top", "Board"}}, K.view, 0, 2, 216, 44);
    const double x = 228, w = X.w - x - 56;
    const whentext::When W = whentext::parse(K.add.text, clkLocalTm(), true);
    dashFieldPaint(X, K.add, kTkAdd, "add-circle", i18n::tr("Add a task"), x, 0, w, 48);
    if (W.day && !W.title.empty()) {  // the day it understood
        const std::string s = calDayName(W.day);
        const double cw = clkTextWidth(X.L, s, 12, true) + 24;
        roundedRect(X.cr, x + w - cw - 10, 10, cw, 28, 14);
        setSource(X.cr, X.app.color("tertiary_container"));
        cairo_fill(X.cr);
        X.text(s, 12, true, x + w - cw - 10, 24, "on_tertiary_container", 1, cw, 1);
    }
    planButton(X, kTkAddGo, X.w - 48, 0, 48, 48, "add-circle", "", W.title.empty() ? "surface_container_high" : "primary", W.title.empty() ? "on_surface_variant" : "on_primary");
    if (K.view == 0) tkPaintList(X); else tkPaintBoard(X);
    if (!K.gone.text.empty()) {
        const double sw = 360, sx = (X.w - sw) / 2, sy = X.h - 56;
        X.hit(kTkUndo, sx, sy, sw, 48);
        roundedRect(X.cr, sx, sy, sw, 48, 24);
        setSource(X.cr, X.app.color("inverse_surface"));
        cairo_fill(X.cr);
        planFit(X, i18n::tr("Deleted") + std::string(": ") + K.gone.text, 13, false, sx + 20, sy + 24, sw - 140, "inverse_on_surface");
        planButton(X, kTkUndo, sx + sw - 106, sy + 6, 100, 36, "undo-left-round", i18n::tr("Undo"), "primary", "on_primary");
    }
}

void tkAdd(App& app) {
    const whentext::When W = whentext::parse(g_tasks.add.text, clkLocalTm(), true);
    if (W.title.empty()) return;
    TodoItem t;
    t.text = W.title;
    t.due = W.day;
    app.todo.items.push_back(std::move(t));
    g_tasks.add.text.clear();
    g_tasks.scroll[0] = g_tasks.scroll[1] = static_cast<int>(app.todo.items.size());
    tkSave(app);
}
void dashTasksClick(App& app, int id, double, double, uint32_t button) {
    TasksTab& K = g_tasks;
    std::vector<TodoItem>& items = app.todo.items;
    if (button != 0x110) return;
    if (id == kTkEdit) return;
    tkEditDone(app, true);
    K.add.focus = id == kTkAdd || id == kTkAddGo;
    if (K.moved) return;  // (that was a drag)
    const size_t i = static_cast<size_t>(id % 1000);
    if (id == kTkView || id == kTkView + 1) K.view = id - kTkView;
    else if (id == kTkAddGo) tkAdd(app);
    else if (id == kTkUndo && !K.gone.text.empty()) {
        items.insert(items.begin() + static_cast<long>(std::min(K.goneAt, items.size())), K.gone);
        K.gone = {};
        tkSave(app);
    }
    else if (id < kTkRow || i >= items.size()) return;
    else if (id >= kTkDrop) {
        K.gone = items[i];
        K.goneAt = i;
        K.goneUntil = std::chrono::steady_clock::now() + std::chrono::seconds(8);
        items.erase(items.begin() + static_cast<long>(i));
        tkSave(app);
    }
    else if (id >= kTkPen || id < kTkCheck) {
        K.editing = items[i].text;
        K.editAt = i;
        K.edit = {tkEditText(items[i]), true, false};
    }
    else if (id >= kTkFocus) focusStart(app, items[i].text);
    else { items[i].done = !items[i].done; tkSave(app); }
}
void dashTasksDrag(App& app, int id, double x, double y, bool done) {
    TasksTab& K = g_tasks;
    std::vector<TodoItem>& items = app.todo.items;
    if (K.from < 0) {  // the press
        K.moved = false;
        if (done || id < kTkRow || id >= kTkCheck || K.edit.focus) return;
        K.from = id - kTkRow;
        K.x0 = x; K.y0 = y;
    }
    K.x = x; K.y = y;
    if (std::hypot(x - K.x0, y - K.y0) > 6) K.moved = true;
    if (static_cast<size_t>(K.from) >= items.size()) K.moved = false;
    if (K.moved) {
        K.column = std::clamp(static_cast<int>(x / (kTkColW + 12)), 0, 2);
        const double top = K.view == 0 ? kTkTop : kTkTop + kTkHead, slot = K.view == 0 ? kTkSlot : kTkCardSlot;
        int& scroll = K.scroll[K.view == 0 ? 0 : 1 + K.column];
        if (y < top - 4 && scroll > 0) scroll--;
        else if (y > kTkH - 6) scroll++;
        K.target = std::max(0, scroll + static_cast<int>(std::floor((y - top) / slot)));
    }
    if (!done) return;
    if (K.moved) {
        TodoItem t = items[static_cast<size_t>(K.from)];
        items.erase(items.begin() + K.from);
        size_t at = static_cast<size_t>(K.target);
        if (K.view == 1) {  // between the cards it was dropped between; its place in the list changes no more than that needs
            const std::vector<size_t> in = tkOf(app.todo, K.column);
            const size_t slot = std::min(at, in.size());
            at = std::clamp(static_cast<size_t>(K.from), slot ? in[slot - 1] + 1 : 0, slot < in.size() ? in[slot] : items.size());
            t.done = K.column == 2;
            if (!t.done) t.doing = K.column == 1;
        }
        items.insert(items.begin() + static_cast<long>(std::min(at, items.size())), std::move(t));
        tkSave(app);
    }
    K.from = -1;
}
bool dashTasksScroll(App& app, int, int dir) {
    g_tasks.scroll[g_tasks.view == 0 ? 0 : 1 + std::clamp(static_cast<int>(dashBodyX(app) / (kTkColW + 12)), 0, 2)] += dir;
    return true;
}
bool dashTasksKey(App& app, uint32_t key) {
    TasksTab& K = g_tasks;
    if (K.edit.focus) {
        if (key == KEY_ESC) { tkEditDone(app, false); return true; }
        const bool took = dashFieldKey(app, K.edit, key);
        if (K.edit.entered) tkEditDone(app, true);
        return took;
    }
    if (!K.add.focus) return false;
    const bool took = dashFieldKey(app, K.add, key);
    if (K.add.entered) { K.add.entered = false; tkAdd(app); }
    return took;
}
bool dashTasksTick(App&) {
    TasksTab& K = g_tasks;
    if (K.gone.text.empty() || std::chrono::steady_clock::now() < K.goneUntil) return false;
    K.gone = {};
    return true;
}
void dashTasksShow(App& app, bool on) {
    if (on) return;
    tkEditDone(app, true);
    g_tasks.add.focus = false;
    g_tasks.from = -1;
}
const DashTab kDashTasks{"tasks", "checklist", "Tasks", 828, kTkH, dashTasksPaint, dashTasksClick, dashTasksDrag, dashTasksScroll, dashTasksKey, dashTasksTick, dashTasksShow};
