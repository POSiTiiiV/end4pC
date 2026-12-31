// Searching, the recent files, folders opened inside the list, servers, the panels and folders that open while files are held over them.
// Included once by window.h, inside the anonymous namespace. What does the work is in find.h, network.h, service.h and panels.h.
#pragma once

// ---- searching ---------------------------------------------------------------------------------------------------------------------------
void clearFound() {
    Pane& p = pane();
    p.entries.clear();
    p.view.clear();
    p.groups.clear();
    p.selected.clear();
    p.selectionDirty = true;
    p.cursor = p.anchor = p.lastClickIndex = -1;
    p.scroll = p.scrollMax = 0;
    p.loading = false;
    p.loadError.clear();
    g.dirty = true;
}
void syncFinder(Clock::time_point now) {
    Pane& p = pane();
    const bool words = !p.search.s.empty(), want = (p.contents && words) || (p.deep && (words || p.typeFilter || p.dateFilter));
    if (!showsRecent()) {
        if (!want) {
            p.finderAsked.clear();
            if (!p.finder) return;
            p.finder->cancel = true;
            p.finder.reset();
            p.finderKey.clear();
            clearFound();
            reload(false);
            return;
        }
        const std::string key = std::string(p.deep ? "d" : "-") + (p.contents ? "c" : "-") + (p.showHidden ? "h" : "-") + p.search.s;
        if (key != p.finderAsked) { p.finderAsked = key; p.finderAt = now + std::chrono::milliseconds(250); }  // (it starts when the typing stops)
        if (key != p.finderKey && now >= p.finderAt) {
            if (p.finder) p.finder->cancel = true;
            p.finderKey = key;
            p.finderDone = false;
            clearFound();
            p.finder = findFiles(p.cwd, p.search.s, p.deep, p.contents, p.showHidden, g_wakeFd);
        }
    }
    if (!p.finder || p.finderDone || (!p.finder->done && now - p.finderTaken < std::chrono::milliseconds(150))) return;
    const bool done = p.finder->done;  // (before the last ones are taken, so none is missed)
    std::vector<Entry> fresh;
    { std::lock_guard<std::mutex> lock(p.finder->mutex); fresh.swap(p.finder->found); }
    p.finderTaken = now;
    p.finderDone = done;
    if (!fresh.empty()) {
        std::move(fresh.begin(), fresh.end(), std::back_inserter(p.entries));
        sortPaneEntries(p);
    }
    rebuildView();
}
// Something changed on disk: what is gone leaves the results, a new name comes in.
void refreshFound() {
    Pane& p = pane();
    std::set<std::string> present;
    std::erase_if(p.entries, [&](const Entry& e) { struct stat st; present.insert(e.path); return lstat(e.path.c_str(), &st) != 0; });
    for (const std::string& path : p.selectAfter) {
        Entry e;
        if (present.count(path) || !readEntry(path, e)) continue;
        e.where = fs::path(path).parent_path().lexically_relative(p.cwd).string();
        if (e.where == ".") e.where.clear();
        p.entries.push_back(std::move(e));
        p.selected = {path};
    }
    p.selectAfter.clear();
    sortPaneEntries(p);
    rebuildView();
}
void refresh() {
    if (showsRecent()) openRecent();
    else if (pane().finder) pane().finderKey.clear();
    else reload(true);
}
void openRecent() {
    navigate(homeDir());
    Pane& p = pane();
    p.generation++;  // the listing of the folder that navigate asked for is not wanted
    clearFound();
    p.sort = Sort::Date;
    p.descending = true;
    p.finderDone = false;
    p.finder = recentFiles(g_wakeFd);
}
void toggleExpanded(int i) {
    if (g.pick.on || inTrash() || filtering()) return;
    const std::string path = entryAt(i).path;
    auto& open = pane().expanded;
    if (open.erase(path)) std::erase_if(open, [&](const std::string& other) { return other.rfind(path + "/", 0) == 0; });
    else open.insert(path);
    reload(true);
}

// ---- servers -------------------------------------------------------------------------------------------------------------------------------
std::string lastServerFile() { return dataDir() + "/fil3s-server"; }
void openConnect() {
    std::string last = readFile(lastServerFile());
    while (!last.empty() && last.back() == '\n') last.pop_back();
    openDialog(Dlg::Connect, last.empty() ? "sftp://" : last);
}
void startConnection(const std::string& address) {
    if (g.connection) { say(i18n::tr("Another connection is being made")); return; }
    g.connection = connectTo(address, g_wakeFd);
    say(std::string(i18n::tr("Connecting to")) + " " + address);
}
void commitLogin() {
    if (!g.connection) { closeDialog(); return; }
    {
        std::lock_guard<std::mutex> lock(g.connection->mutex);
        if (!g.connection->choices.empty()) return;  // (Enter never says that an unknown computer is trusted)
        g.connection->user = g.dialogField2.s;
        g.connection->password = g.dialogField.s;
    }
    g.connection->reply();
    closeDialog();
}
void networkPoll() {
    const auto c = g.connection;
    if (!c) return;
    if (c->done) {
        g.connection.reset();
        if (g.dialog == Dlg::Login) closeDialog();
        if (c->cancel) return;
        if (!c->error.empty()) { say(c->error); return; }
        std::error_code ec;
        fs::create_directories(dataDir(), ec);
        std::ofstream(lastServerFile(), std::ios::trunc) << c->address << "\n";
        refreshDrives();
        navigate(c->path);
        return;
    }
    std::unique_lock<std::mutex> lock(c->mutex);
    if (!c->asking || c->answered || g.dialog != Dlg::None) return;
    const std::string user = c->user;
    const bool question = !c->choices.empty(), password = c->flags & G_ASK_PASSWORD_NEED_PASSWORD;
    lock.unlock();
    openDialog(Dlg::Login);
    g.dialogField2.s = user;
    g.dialogField2.cur = user.size();
    g.focus = question ? 0 : password && !user.empty() ? 2 : 4;
}

// ---- the entries of other programs ------------------------------------------------------------------------------------------------------------
const std::vector<Service>& services() {
    static const std::vector<Service> all = loadServices();
    return all;
}
std::string mimeOf(const Entry& e) {
    if (e.dir) return "inode/directory";
    gchar* type = g_content_type_guess(e.name.c_str(), nullptr, 0, nullptr);
    gchar* mime = type ? g_content_type_get_mime_type(type) : nullptr;
    const std::string out = mime ? mime : "application/octet-stream";
    g_free(mime);
    g_free(type);
    return out;
}

// ---- the panels ----------------------------------------------------------------------------------------------------------------------------------
void togglePanel(int which) {
    if (which == 0) g.infoOpen = !g.infoOpen;
    else if (which == 1) { g.treeOpen = !g.treeOpen; g_tree.shown.clear(); }
    else {
#ifdef FIL3S_TERMINAL
        g.termOpen = !g.termOpen;
        g.focus = g.termOpen ? 5 : 0;
        g.caretReset = Clock::now();
#else
        runAct(item("", "", Act::Terminal));
#endif
    }
    if (which != 2) saveViewPrefs();
    g.dirty = true;
}

#ifdef FIL3S_TERMINAL
std::pair<int, int> terminalCell() {
    const t3r::Session& s = *g_shell.session;
    const int row = std::clamp(static_cast<int>((g.py - g_shell.inner.y) / g_shell.lineH), 0, s.rows() - 1), col = std::clamp(static_cast<int>((g.px - g_shell.inner.x) / g_shell.charW), 0, s.cols() - 1);
    return {s.totalLines() - s.rows() - g_shell.back + row, col};
}
void terminalPress() {
    if (!g_shell.session) return;
    g.focus = 5;
    g.caretReset = Clock::now();
    std::tie(g_shell.l0, g_shell.c0) = terminalCell();
    g_shell.l1 = g_shell.l0;
    g_shell.c1 = g_shell.c0;
    g_shell.selecting = true;
    g.dirty = true;
}
void terminalMotion() {
    if (!g_shell.selecting || !g_shell.session) return;
    std::tie(g_shell.l1, g_shell.c1) = terminalCell();
    g.dirty = true;
}
// A name as one word of a shell, whatever is in it (fish and sh read this the same way).
std::string shellWord(const std::string& s) {
    std::string out = "'";
    for (const char c : s) out += c == '\'' ? "'\"'\"'" : c == '\\' ? "'\"\\\\\"'" : std::string(1, c);
    return out + "'";
}
struct PastedText { std::mutex mutex; std::string text; };
std::shared_ptr<PastedText> g_pasted = std::make_shared<PastedText>();
void terminalPaste() {
    if (!g.clip.empty()) {
        std::string words;
        for (const std::string& path : g.clip) words += shellWord(path) + " ";
        g_shell.session->paste(words);
        return;
    }
    const auto offer = g.offers.find(g.selOffer);
    if (!g.selOffer || offer == g.offers.end()) return;
    for (const char* mime : {"text/plain;charset=utf-8", "UTF8_STRING", "text/plain"}) if (offer->second.mimes.count(mime)) {
        if (const auto fd = receiveClip(mime)) std::thread([fd, into = g_pasted, wake = g_wakeFd] {  // (the other program can take its time)
            std::string text;
            readAll(fd->n, text, 4u << 20, [] { return false; });
            { std::lock_guard<std::mutex> lock(into->mutex); into->text += text; }
            const char c = 1;
            if (write(wake, &c, 1) < 0) {}
        }).detach();
        return;
    }
}
bool terminalKey(uint32_t key, xkb_keysym_t sym, bool ctrl, bool shift, bool alt) {
    if (!g_shell.session) return false;
    t3r::Session& s = *g_shell.session;
    const xkb_keysym_t letter = xkb_keysym_to_lower(sym);
    if (ctrl && shift && letter == XKB_KEY_c) {
        if (g_shell.l0 < 0) return false;
        const bool forward = std::pair(g_shell.l0, g_shell.c0) <= std::pair(g_shell.l1, g_shell.c1);
        copyText({forward ? s.text(g_shell.l0, g_shell.c0, g_shell.l1, g_shell.c1) : s.text(g_shell.l1, g_shell.c1, g_shell.l0, g_shell.c0)});
        return false;
    }
    if (ctrl && shift && letter == XKB_KEY_v) { terminalPaste(); return false; }
    if (shift && !ctrl && (sym == XKB_KEY_Prior || sym == XKB_KEY_Next)) { g_shell.back += (sym == XKB_KEY_Prior ? 1 : -1) * (s.rows() - 1); g.dirty = true; return true; }
    g_shell.back = 0;
    g_shell.l0 = -1;
    g.caretReset = Clock::now();
    g.caretOn = true;
    g.dirty = true;
    static const std::map<xkb_keysym_t, VTermKey> special = {
        {XKB_KEY_Return, VTERM_KEY_ENTER}, {XKB_KEY_KP_Enter, VTERM_KEY_KP_ENTER}, {XKB_KEY_Tab, VTERM_KEY_TAB}, {XKB_KEY_ISO_Left_Tab, VTERM_KEY_TAB}, {XKB_KEY_BackSpace, VTERM_KEY_BACKSPACE}, {XKB_KEY_Escape, VTERM_KEY_ESCAPE},
        {XKB_KEY_Up, VTERM_KEY_UP}, {XKB_KEY_Down, VTERM_KEY_DOWN}, {XKB_KEY_Left, VTERM_KEY_LEFT}, {XKB_KEY_Right, VTERM_KEY_RIGHT}, {XKB_KEY_Insert, VTERM_KEY_INS}, {XKB_KEY_Delete, VTERM_KEY_DEL},
        {XKB_KEY_Home, VTERM_KEY_HOME}, {XKB_KEY_End, VTERM_KEY_END}, {XKB_KEY_Prior, VTERM_KEY_PAGEUP}, {XKB_KEY_Next, VTERM_KEY_PAGEDOWN}};
    const int mods = (shift ? VTERM_MOD_SHIFT : 0) | (alt ? VTERM_MOD_ALT : 0) | (ctrl ? VTERM_MOD_CTRL : 0);
    if (const auto it = special.find(sym); it != special.end()) { s.key(it->second, mods); return true; }
    if (sym >= XKB_KEY_F1 && sym <= XKB_KEY_F12) { s.key(static_cast<VTermKey>(VTERM_KEY_FUNCTION(static_cast<int>(sym - XKB_KEY_F1) + 1)), mods); return true; }
    if (ctrl || alt) {
        const uint32_t cp = xkb_keysym_to_utf32(letter);
        if (cp) s.unichar(cp, mods & ~VTERM_MOD_SHIFT);
        return cp != 0;
    }
    char buf[16];
    const int n = xkb_state_key_get_utf8(g.xkbState, key + 8, buf, sizeof buf);
    if (n <= 0 || static_cast<unsigned char>(buf[0]) < 0x20) return false;
    for (const char* c = buf; *c; c = g_utf8_next_char(c)) s.unichar(g_utf8_get_char(c), 0);
    return true;
}
// The shell and the files stay in the same folder, whichever of the two moves.
void terminalPoll() {
    t3r::Session::reapZombies();
    if (!g_shell.session) return;
    t3r::Session& s = *g_shell.session;
    if (s.pump()) g.dirty = true;
    if (s.exited()) {
        g_shell.session.reset();
        g.termOpen = false;
        if (g.focus == 5) g.focus = 0;
        g.dirty = true;
        return;
    }
    {
        std::lock_guard<std::mutex> lock(g_pasted->mutex);
        if (!g_pasted->text.empty()) { s.paste(g_pasted->text); g_pasted->text.clear(); }
    }
    const auto now = Clock::now();
    if (!g.termOpen || now - g_shell.lookedAt < std::chrono::milliseconds(250)) return;
    g_shell.lookedAt = now;
    const std::string cwd = s.cwd(), files = pane().cwd;
    if (files != g_shell.shown) {
        if (!s.runningProgram().empty()) return;  // (a program is in front: it goes there when that is done)
        g_shell.shown = files;
        if (cwd == files) return;
        s.unichar('u', VTERM_MOD_CTRL);  // what was typed and not sent is cleared
        const std::string line = " cd " + shellWord(files);
        for (const char* c = line.c_str(); *c; c = g_utf8_next_char(c)) s.unichar(g_utf8_get_char(c), 0);
        s.key(VTERM_KEY_ENTER, 0);
        g_shell.folder = files;
        g_shell.lookedAt = now + std::chrono::milliseconds(1200);  // (time for the shell to get there)
        return;
    }
    if (!cwd.empty() && cwd != g_shell.folder) {  // somebody typed cd
        g_shell.folder = cwd;
        std::error_code ec;
        if (cwd != files && fs::is_directory(cwd, ec)) navigate(cwd);
        g_shell.shown = pane().cwd;
    }
}
#else
void terminalPress() {}
void terminalMotion() {}
void terminalPoll() {}
bool terminalKey(uint32_t, xkb_keysym_t, bool, bool, bool) { return false; }
#endif

// ---- files held over a folder: it opens after a moment ---------------------------------------------------------------------------------------
void springPoll(Clock::time_point now) {
    const bool over = g.dndActive && !offersTab() && !g.dndDest.empty() && (g.dndItem >= 0 || g.dndTab >= 0 || g.dndPlace >= 0 || g.dndTree >= 0);
    if (!over) { g.springDest.clear(); return; }
    const std::string at = g.dndDest + (g.dndTab >= 0 ? "\n" + std::to_string(g.dndTab) : "");
    if (at != g.springDest) { g.springDest = at; g.springAt = now; return; }
    if (now - g.springAt < std::chrono::milliseconds(900)) return;
    g.springAt = now + std::chrono::hours(1);  // once
    if (g.dndTab >= 0) switchTab(g.dndTab);
    else if (g.dndTree >= 0) { if (!g_tree.open.count(g.dndDest)) g_tree.toggle(g.dndDest); g.dirty = true; return; }
    else {
        if (g.dndPane >= 0) g.hitPane = g.dndPane;
        std::error_code ec;
        if (fs::is_directory(g.dndDest, ec) && g.dndDest != pane().cwd) navigate(g.dndDest);
        g.hitPane = -1;
    }
    g.dndItem = g.dndTab = g.dndPlace = -1;  // (the next movement says what is under the pointer now; a drop goes into the folder that opened)
    g.dirty = true;
}
