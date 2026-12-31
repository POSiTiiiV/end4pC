// The larger dialogs of Files: a name that is taken, properties, new names for many files. Included once by fil3s.cpp, after ui.h.
// What their buttons do is in actions.h.
#pragma once

enum class Look { Text, Tonal, Filled, Danger };
double buttonWidth(const std::string& label) { return textWidth(label, 14, true) + 36; }
void pillButton(cairo_t* cr, const Rect& r, int id, int arg, const std::string& label, Look look) {
    const bool hov = hot(r, id, arg);
    const Color ink = color(look == Look::Filled ? "on_primary" : look == Look::Danger ? "on_error" : look == Look::Tonal ? "on_secondary_container" : "primary");
    if (look != Look::Text) { src(cr, color(look == Look::Filled ? "primary" : look == Look::Danger ? "error" : "secondary_container")); rrect(cr, r.x, r.y, r.w, r.h, r.h / 2); cairo_fill(cr); }
    if (hov) { src(cr, ink, 0.1); rrect(cr, r.x, r.y, r.w, r.h, r.h / 2); cairo_fill(cr); }
    text(cr, label, r.x, r.y + (r.h - textHeight(label, 14, true)) / 2, 14, true, ink, 1, r.w, 1);
}
struct SheetButton { std::string label; int id, arg; Look look; };
// The buttons at the bottom of a dialog, the main one last.
void sheetButtons(cairo_t* cr, const Rect& card, const std::vector<SheetButton>& buttons) {
    double x = card.x + card.w - 24;
    for (auto it = buttons.rbegin(); it != buttons.rend(); ++it) {
        const double w = buttonWidth(it->label);
        x -= w;
        pillButton(cr, {x, card.y + card.h - 24 - 40, w, 40}, it->id, it->arg, it->label, it->look);
        x -= 8;
    }
}
Rect sheetCard(cairo_t* cr, int W, int H, double w, double h, const std::string& title) {
    cairo_set_source_rgba(cr, 0, 0, 0, 0.32);
    cairo_rectangle(cr, 0, 0, W, H);
    cairo_fill(cr);
    hot({0, 0, static_cast<double>(W), static_cast<double>(H)}, Scrim);
    w = std::min(w, W - 48.0);
    h = std::min(h, H - 32.0);
    const Rect card{(W - w) / 2, (H - h) / 2, w, h};
    src(cr, color("surface_container_high"));
    rrect(cr, card.x, card.y, w, h, 28);
    cairo_fill(cr);
    hot(card, Scrim, 1);
    text(cr, title, card.x + 24, card.y + 20, 22, true, color("on_surface"), 1, w - 48);
    return card;
}
// A field on a dialog has a line around it until it is in use: its colour is the one of the dialog.
void sheetField(cairo_t* cr, const Rect& r, int id, Field& f, int which, const std::string& placeholder) {
    drawField(cr, r, id, f, which, placeholder, false, false);
    if (g.focus == which) return;
    src(cr, color("outline"));
    cairo_set_line_width(cr, 1);
    rrect(cr, r.x + 0.5, r.y + 0.5, r.w - 1, r.h - 1, r.h / 2 - 0.5);
    cairo_stroke(cr);
}
void checkRow(cairo_t* cr, const Rect& r, int which, const std::string& label) {
    const bool on = g.dialogCheck[which], hov = hot(r, DialogCheck, which);
    if (hov) { src(cr, color("on_surface"), 0.06); rrect(cr, r.x - 6, r.y, r.w + 12, r.h, 10); cairo_fill(cr); }
    const double y = r.y + (r.h - 18) / 2;
    src(cr, color(on ? "primary" : "on_surface_variant"));
    rrect(cr, r.x + 1, y + 1, 16, 16, 4);
    if (on) cairo_fill(cr); else { cairo_set_line_width(cr, 2); cairo_stroke(cr); }
    if (on) {
        src(cr, color("on_primary"));
        cairo_set_line_width(cr, 2);
        cairo_move_to(cr, r.x + 5, y + 9); cairo_line_to(cr, r.x + 8, y + 12.5); cairo_line_to(cr, r.x + 13.5, y + 6);
        cairo_stroke(cr);
    }
    text(cr, label, r.x + 28, r.y + (r.h - textHeight(label, 14, false)) / 2, 14, false, color("on_surface"), 1, r.w - 28);
}
// Connected buttons, one of them chosen.
void sheetTabs(cairo_t* cr, const Rect& r, const std::vector<std::string>& labels) {
    const double w = (r.w - 2 * (static_cast<double>(labels.size()) - 1)) / static_cast<double>(labels.size());
    for (size_t i = 0; i < labels.size(); i++) {
        const Rect b{r.x + static_cast<double>(i) * (w + 2), r.y, w, r.h};
        const bool on = g.dialogTab == static_cast<int>(i), hov = hot(b, DialogTab, static_cast<int>(i));
        const Color ink = color(on ? "on_secondary_container" : "on_surface_variant"), bg = color(on ? "secondary_container" : "surface_container_highest");
        src(cr, hov ? mix(ink, bg, 0.08) : bg);
        rrect(cr, b.x, b.y, b.w, b.h, on ? b.h / 2 : 10);
        cairo_fill(cr);
        text(cr, labels[i], b.x, b.y + (b.h - textHeight(labels[i], 13, true)) / 2, 13, true, ink, 1, b.w, 1);
    }
}

void drawClash(cairo_t* cr, int W, int H) {
    const ClashQuestion& q = g.clash;
    const bool files = !q.folders && !q.mixed;
    const std::string name = fs::path(q.to).filename().string();
    const Rect card = sheetCard(cr, W, H, 580, files ? 464 : 428, i18n::tr(q.folders ? "This folder is already there" : "This name is already taken"));
    const double x = card.x + 24, w = card.w - 48;
    double y = card.y + 54;
    text(cr, "“" + name + "”  ·  " + tabLabel(fs::path(q.to).parent_path().string()), x, y, 14, false, color("on_surface_variant"), 1, w);
    y += 30;
    const double half = (w - 10) / 2;
    const auto side = [&](double sx, const std::string& path, const struct stat& st, const char* title, bool newer) {
        src(cr, color("surface_container"));
        rrect(cr, sx, y, half, 92, 18);
        cairo_fill(cr);
        static std::map<std::string, Entry> entries;  // (read once per question, not at every frame)
        if (entries.size() > 8) entries.clear();
        auto it = entries.find(path);
        if (it == entries.end() || it->second.mtime != st.st_mtim.tv_sec) { Entry e; readEntry(path, e); it = entries.insert_or_assign(path, e).first; }
        drawTile(cr, it->second, sx + 12, y + 18, 56, 14, false);
        const double tx = sx + 80, tw = half - 92;
        text(cr, i18n::tr(title), tx, y + 14, 13, true, color("primary"), 1, tw);
        text(cr, S_ISDIR(st.st_mode) ? std::string(i18n::tr("Folder")) : formatSize(static_cast<uint64_t>(st.st_size)), tx, y + 34, 13, false, color("on_surface"), 1, tw);
        text(cr, formatDate(st.st_mtim.tv_sec, g.clock24) + (newer ? "  ·  " + std::string(i18n::tr("newer")) : ""), tx, y + 54, 12, newer, color(newer ? "primary" : "on_surface_variant"), 1, tw);
    };
    side(x, q.from, q.a, "Coming in", q.a.st_mtim.tv_sec > q.b.st_mtim.tv_sec);
    side(x + half + 10, q.to, q.b, "Already there", q.b.st_mtim.tv_sec > q.a.st_mtim.tv_sec);
    y += 104;
    text(cr, i18n::tr("New name, to keep both"), x, y, 13, false, color("on_surface_variant"), 1, w);
    sheetField(cr, {x, y + 22, w, 44}, DialogField, g.dialogField, 2, "");
    y += 78;
    checkRow(cr, {x, y, w, 30}, 0, i18n::tr(q.folders ? "Do the same for all other folders" : "Do the same for all other files"));
    if (files) checkRow(cr, {x, y + 34, w, 30}, 1, i18n::tr("Replace only when the new one is newer"));
    std::vector<SheetButton> buttons = {{i18n::tr("Cancel"), DialogButton, static_cast<int>(Clash::Cancel), Look::Text}, {i18n::tr("Skip"), DialogButton, static_cast<int>(Clash::Skip), Look::Tonal},
                                        {i18n::tr("Keep both"), DialogButton, static_cast<int>(Clash::KeepBoth), files || q.mixed ? Look::Filled : Look::Tonal}};
    if (!q.mixed) buttons.push_back({i18n::tr(q.folders ? "Merge" : "Replace"), DialogButton, static_cast<int>(Clash::Replace), q.folders ? Look::Filled : Look::Danger});
    sheetButtons(cr, card, buttons);
}

std::vector<std::pair<std::string, std::string>> plannedNames(std::string& problem);
void drawRenameMany(cairo_t* cr, int W, int H) {
    const Rect card = sheetCard(cr, W, H, 540, 430, std::string(i18n::tr("Rename")) + " " + std::to_string(g.dialogPaths.size()) + " " + i18n::tr("items"));
    const double x = card.x + 24, w = card.w - 48;
    double y = card.y + 62;
    sheetTabs(cr, {x, y, w, 36}, {i18n::tr("New name and number"), i18n::tr("Replace text")});
    y += 50;
    if (g.dialogTab == 0) sheetField(cr, {x, y, w, 44}, DialogField, g.dialogField, 2, i18n::tr("Holiday ##"));
    else {
        sheetField(cr, {x, y, w / 2 - 5, 44}, DialogField, g.dialogField, 2, i18n::tr("Find"));
        sheetField(cr, {x + w / 2 + 5, y, w / 2 - 5, 44}, DialogField2, g.dialogField2, 4, i18n::tr("Replace with"));
    }
    y += 54;
    text(cr, i18n::tr(g.dialogTab == 0 ? "# is the number: ## counts 01, 02, 03. Extensions stay." : "Every place in the name where the text is found changes."), x + 4, y, 12, false, color("on_surface_variant"), 1, w);
    y += 28;
    std::string problem;
    const auto plan = g.dialogField.s.empty() ? std::vector<std::pair<std::string, std::string>>{} : plannedNames(problem);
    for (size_t i = 0; i < plan.size() && y < card.y + card.h - 112; i++, y += 22) {
        const double half = (w - 30) / 2;
        text(cr, fs::path(plan[i].first).filename().string(), x + 4, y, 13, false, color("on_surface_variant"), 1, half);
        icon(cr, "arrow-right", x + half + 6, y, 16, color("on_surface_variant"));
        text(cr, fs::path(plan[i].second).filename().string(), x + half + 30, y, 13, false, color("on_surface"), 1, half);
    }
    if (!problem.empty()) text(cr, problem, x + 4, card.y + card.h - 94, 13, true, color("error"), 1, w);
    sheetButtons(cr, card, {{i18n::tr("Cancel"), DialogCancel, 0, Look::Text}, {i18n::tr("Rename"), DialogOk, 0, Look::Filled}});
}

constexpr const char* kHashNames[] = {"MD5", "SHA1", "SHA256"};
std::string cleanHash(std::string s) {
    s.erase(std::remove_if(s.begin(), s.end(), [](unsigned char c) { return std::isspace(c); }), s.end());
    return lowerCase(s);
}
int hashOfLength(size_t length) { return length == 32 ? 0 : length == 40 ? 1 : length == 64 ? 2 : -1; }
void drawProperties(cairo_t* cr, int W, int H) {
    Props& p = *g.props;
    const Entry& e = p.entry;
    const bool one = p.paths.size() == 1;
    const Rect card = sheetCard(cr, W, H, 520, 560, "");
    const double x = card.x + 24, w = card.w - 48;
    drawTile(cr, e, x, card.y + 24, 64, 16, false);
    text(cr, one ? e.name : std::to_string(p.paths.size()) + " " + i18n::tr("items"), x + 80, card.y + 26, 18, true, color("on_surface"), 1, w - 80, 0, true, 2);
    double y = card.y + 104;
    std::vector<std::string> tabs = {i18n::tr("General")};
    if (one && !e.link) tabs.push_back(i18n::tr("Permissions"));
    if (one && !e.link && e.regular) tabs.push_back(i18n::tr("Checksums"));
    if (tabs.size() > 1) { sheetTabs(cr, {x, y, w, 36}, tabs); y += 50; }
    p.shown.clear();
    const auto row = [&](const char* label, const std::string& value) {  // a click copies the value
        if (value.empty()) return;
        const Rect r{x - 8, y, w + 16, 30};
        if (hot(r, DialogButton, 200 + static_cast<int>(p.shown.size()))) { src(cr, color("on_surface"), 0.06); rrect(cr, r.x, r.y, r.w, r.h, 10); cairo_fill(cr); icon(cr, "copy", r.x + r.w - 26, r.y + 6, 18, color("on_surface_variant")); }
        p.shown.push_back(value);
        if (label[0]) text(cr, i18n::tr(label), x, y + 6, 13, false, color("on_surface_variant"), 1, 120);
        text(cr, value, x + (label[0] ? 128 : 0), y + 6, label[0] ? 13 : 12, false, color("on_surface"), 1, w - (label[0] ? 154 : 0));
        y += 30;
    };
    std::lock_guard<std::mutex> lock(p.mutex);
    if (g.dialogTab == 0) {
        if (one) row("Type", entryType(e));
        row("Location", fs::path(p.paths[0]).parent_path().string());
        row("Leads to", p.target);
        gchar* exact = g_strdup_printf("%'llu", static_cast<unsigned long long>(p.bytes.load()));
        row("Size", formatSize(p.bytes) + (p.measured ? "  (" + std::string(exact) + " " + i18n::tr("bytes") + ")" : "…"));
        g_free(exact);
        row("Space used", formatSize(p.used) + (p.measured ? "" : "…"));
        if (!one || e.dir) row("Contents", statusCounts(p.folders - (one && p.folders > 0 ? 1 : 0), p.files) + (p.measured ? "" : "…"));
        row(e.kind == Kind::Image ? "Dimensions" : "Length", p.media);
        if (one) {
            if (e.created) row("Created", formatDate(e.created->tv_sec, g.clock24));
            row("Modified", formatDate(e.mtime, g.clock24));
            row("Accessed", formatDate(e.atime, g.clock24));
            row("Opens with", p.opens);
        }
    } else if (g.dialogTab == 1) {
        row("Owner", p.owner);
        row("Group", p.group);
        y += 10;
        const char* who[] = {"Owner", "Group", "Others"};
        const char* what[] = {"Read", "Write", e.dir ? "Open" : "Run"};
        for (int i = 0; i < 3; i++) {
            text(cr, i18n::tr(who[i]), x, y + 10, 14, true, color("on_surface"), 1, 100);
            const double cw = (w - 128 - 16) / 3;
            for (int k = 0; k < 3; k++) {
                const int bit = (2 - i) * 3 + (2 - k);
                const Rect chip{x + 128 + k * (cw + 8), y, cw, 38};
                const bool on = p.info.st_mode & (1u << bit), hov = hot(chip, DialogButton, bit);
                const Color ink = color(on ? "on_primary_container" : "on_surface_variant"), bg = color(on ? "primary_container" : "surface_container_highest");
                src(cr, hov ? mix(ink, bg, 0.1) : bg);
                rrect(cr, chip.x, chip.y, chip.w, chip.h, on ? 19 : 10);
                cairo_fill(cr);
                text(cr, i18n::tr(what[k]), chip.x, chip.y + 10, 13, on, ink, on ? 1 : 0.7, chip.w, 1);
            }
            y += 48;
        }
        char octal[8];
        std::snprintf(octal, sizeof octal, "%03o", p.info.st_mode & 07777);
        row("As a number", octal);
        if (e.dir) { const std::string label = i18n::tr("Give everything inside the same permissions"); y += 8; pillButton(cr, {x, y, std::min(w, buttonWidth(label)), 38}, DialogButton, 100, label, Look::Tonal); }
    } else {
        sheetField(cr, {x, y, w, 44}, DialogField, g.dialogField, 2, i18n::tr("Paste a checksum here to compare"));
        const std::string given = cleanHash(g.dialogField.s);
        const int wanted = hashOfLength(given.size());
        const bool known = wanted >= 0 && !p.hashes[wanted].empty(), same = known && p.hashes[wanted] == given;
        const char* verdict = given.empty() ? "" : wanted < 0 ? "Not an MD5, SHA1 or SHA256 checksum" : !known ? "Calculating…" : same ? "It is the same: the file is intact" : "It is different: this is not the same file";
        text(cr, i18n::tr(verdict), x + 4, y + 52, 13, true, color(same ? "primary" : known ? "error" : "on_surface_variant"), 1, w);
        y += 84;
        for (int i = 0; i < 3; i++) {
            text(cr, kHashNames[i], x, y, 13, true, color("on_surface"));
            y += 22;
            if (!p.hashes[i].empty()) row("", p.hashes[i]);
            else {
                const std::string label = i18n::tr(p.hashing == i ? "Calculating…" : "Calculate");
                pillButton(cr, {x, y, buttonWidth(label), 32}, DialogButton, 110 + i, label, Look::Tonal);
                y += 32;
            }
            y += 14;
        }
    }
    sheetButtons(cr, card, {{i18n::tr("Close"), DialogCancel, 0, Look::Filled}});
}

void drawStopWork(cairo_t* cr, int W, int H) {
    const Rect card = sheetCard(cr, W, H, 460, 200, i18n::tr("Still working"));
    text(cr, i18n::tr("Files is not done yet. If you wait, the window closes by itself when it is. Stopping leaves the rest as it was."), card.x + 24, card.y + 62, 14, false, color("on_surface_variant"), 1, card.w - 48, 0, true);
    sheetButtons(cr, card, {{i18n::tr("Go back"), DialogCancel, 0, Look::Text}, {i18n::tr("Stop and close"), DialogOk, 0, Look::Danger}});
}

// What a server asks: a name and a password, or whether an unknown computer can be trusted.
void drawLogin(cairo_t* cr, int W, int H) {
    Connection& c = *g.connection;
    std::lock_guard<std::mutex> lock(c.mutex);
    const bool password = c.flags & G_ASK_PASSWORD_NEED_PASSWORD;
    const double lines = std::min(200.0, textHeight(c.message, 14, false, std::min(500.0, W - 48.0) - 48));
    const Rect card = sheetCard(cr, W, H, 500, 160 + lines + (c.choices.empty() ? password ? 120 : 60 : 0), i18n::tr("Connect to a server"));
    double y = card.y + 60;
    text(cr, c.message, card.x + 24, y, 14, false, color("on_surface_variant"), 1, card.w - 48, 0, true, 12);
    y += lines + 14;
    std::vector<SheetButton> buttons;
    if (c.choices.empty()) {
        sheetField(cr, {card.x + 24, y, card.w - 48, 48}, DialogField2, g.dialogField2, 4, i18n::tr("User name"));
        if (password) {
            const Rect r{card.x + 24, y + 58, card.w - 48, 48};
            drawPassphrase(cr, r, g.dialogField);
        }
        buttons = {{i18n::tr("Cancel"), DialogCancel, 0, Look::Text}, {i18n::tr("Connect"), DialogOk, 0, Look::Filled}};
    } else for (size_t i = 0; i < c.choices.size(); i++) buttons.push_back({c.choices[i], DialogButton, static_cast<int>(i), Look::Tonal});
    sheetButtons(cr, card, buttons);
}

bool drawSheet(cairo_t* cr, int W, int H) {
    switch (g.dialog) {
        case Dlg::Clash: drawClash(cr, W, H); return true;
        case Dlg::RenameMany: drawRenameMany(cr, W, H); return true;
        case Dlg::Properties: if (g.props) drawProperties(cr, W, H); return true;
        case Dlg::Login: if (g.connection) drawLogin(cr, W, H); return true;
        case Dlg::StopWork: drawStopWork(cr, W, H); return true;
        default: return false;
    }
}
