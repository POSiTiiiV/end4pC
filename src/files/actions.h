// The larger things Files does with files: taking back and doing again, the questions while copying, properties, new names for many files.
// Included once by window.h, inside the anonymous namespace. What the dialogs look like is in sheets.h.
#pragma once

// ---- undo ------------------------------------------------------------------------------------------------------------------------------
void remember(Undo u) {
    g.undo.push_back(std::move(u));
    if (g.undo.size() > 50) g.undo.erase(g.undo.begin());
    g.redo.clear();
}
void takeBack(bool again) {
    auto& stack = again ? g.redo : g.undo;
    if (stack.empty()) { say(i18n::tr(again ? "Nothing to redo" : "Nothing to undo")); return; }
    Job j{Op::Undo, {}, "", {}};
    j.undo = std::move(stack.back());
    j.history = again ? Job::Redoing : Job::Undoing;
    stack.pop_back();
    say(std::string(i18n::tr(again ? "Redo" : "Undo")) + ": " + i18n::tr(j.undo.label));
    g.worker.submit(std::move(j));
}

// ---- closing while files are being copied ------------------------------------------------------------------------------------------------
bool working() { std::lock_guard<std::mutex> lock(g.worker.mutex); return g.worker.busy; }
void requestClose() {
    if (!working()) { g.running = false; return; }
    closeMenu();
    if (g.dialog != Dlg::Clash) { g.dialog = Dlg::StopWork; g.focus = 0; }
    g.dirty = true;
}

// Once per turn of the loop: what the worker wants to know, and what it did.
void workerNews() {
    std::optional<ClashQuestion> question;
    std::vector<std::pair<Undo, Job::History>> finished;
    bool moved = false, busy;
    double seconds = 0;
    {
        std::lock_guard<std::mutex> lock(g.worker.mutex);
        if (!g.worker.answer) question = g.worker.question;
        finished.swap(g.worker.finished);
        moved = std::exchange(g.worker.clipMoved, false);
        busy = g.worker.busy;
        if (!finished.empty() && g.worker.startedAt != Clock::time_point{}) seconds = std::chrono::duration<double>(Clock::now() - g.worker.startedAt).count();
        if (!busy) g.worker.startedAt = {};
    }
    for (auto& [undo, history] : finished) {
        if (history == Job::Undoing) g.redo.push_back(std::move(undo));
        else if (history == Job::Redoing) g.undo.push_back(std::move(undo));
        else {
            const bool trashed = undo.kind == Undo::Trashed;
            if (!g.focused && seconds > 5 && haveTool("notify-send"))  // nobody is looking at the window
                launchDetached("notify-send", (std::string(i18n::tr("Files")) + ": " + i18n::tr("done") + " (" + i18n::tr(undo.label) + ")").c_str());
            remember(std::move(undo));
            if (trashed) say(i18n::tr("Moved to the Trash. Ctrl+Z brings it back"));
        }
    }
    if (moved) clearClipboard();
    if (g.dialog == Dlg::StopWork && !busy) g.running = false;
    if (g.dialog == Dlg::Clash && !question) { g.dialog = Dlg::None; g.focus = 0; g.dirty = true; }
    if (question && (g.dialog == Dlg::None || g.dialog == Dlg::StopWork)) {
        closeMenu();
        closePreview();
        g.clash = *question;
        g.dialogCheck[0] = g.dialogCheck[1] = false;
        openDialog(Dlg::Clash, fs::path(freeName(fs::path(g.clash.to).parent_path().string(), fs::path(g.clash.to).filename().string())).filename().string());
        g.focus = 0;
    }
}
void answerClash(Clash what) {
    ClashAnswer a{what, g.dialogCheck[0]};
    if (what == Clash::Replace && g.dialogCheck[1] && !g.clash.folders) a.what = Clash::ReplaceOlder;
    if (what == Clash::KeepBoth) {
        if (!validName(g.dialogField.s)) { say(i18n::tr("That name is not valid")); return; }
        a.name = g.dialogField.s;
    }
    g.dialog = Dlg::None;
    g.focus = 0;
    g.dirty = true;
    g.worker.reply(std::move(a));
}

// ---- new names for many files -------------------------------------------------------------------------------------------------------------
// "Holiday ##" gives Holiday 01, Holiday 02... and each file keeps its extension; or a piece of every name is replaced. The names stay in their order.
std::vector<std::string> newNames(const std::vector<std::string>& names, bool replace, const std::string& a, const std::string& b) {
    std::vector<std::string> out;
    const std::string pattern = a.find('#') == std::string::npos ? a + " #" : a;
    const size_t at = pattern.find('#'), end = std::min(pattern.find_first_not_of('#', at), pattern.size());
    for (size_t i = 0; i < names.size(); i++) {
        const std::string& name = names[i];
        if (replace) {
            std::string changed;
            size_t from = 0;
            for (size_t hit; !a.empty() && (hit = name.find(a, from)) != std::string::npos; from = hit + a.size()) changed += name.substr(from, hit - from) + b;
            out.push_back(changed + name.substr(from));
        } else {
            std::string number = std::to_string(i + 1);
            if (number.size() < end - at) number.insert(0, end - at - number.size(), '0');
            out.push_back(pattern.substr(0, at) + number + pattern.substr(end) + name.substr(stemOf(name).size()));
        }
    }
    return out;
}
// The files of the dialog with their new names; the ones that keep theirs are left out. `problem` says why it cannot be done.
std::vector<std::pair<std::string, std::string>> plannedNames(std::string& problem) {
    std::vector<std::string> names;
    for (const std::string& path : g.dialogPaths) names.push_back(fs::path(path).filename().string());
    const auto fresh = newNames(names, g.dialogTab == 1, g.dialogField.s, g.dialogField2.s);
    std::vector<std::pair<std::string, std::string>> out;
    std::set<std::string> used;
    for (size_t i = 0; i < fresh.size(); i++) {
        const std::string to = (fs::path(g.dialogPaths[i]).parent_path() / fresh[i]).string();
        if (!validName(fresh[i])) problem = i18n::tr("That name is not valid");
        else if (!used.insert(to).second) problem = i18n::tr("Two files would get the same name");
        if (to != g.dialogPaths[i]) out.emplace_back(g.dialogPaths[i], to);
    }
    return out;
}

// ---- properties --------------------------------------------------------------------------------------------------------------------------
void openProperties(std::vector<std::string> paths) {
    if (paths.empty()) return;
    closeDialog();
    auto p = std::make_shared<Props>();
    p->paths = std::move(paths);
    if (!readEntry(p->paths[0], p->entry)) return;
    lstat(p->paths[0].c_str(), &p->info);
    if (p->entry.link) { std::error_code ec; p->target = fs::read_symlink(p->paths[0], ec).string(); }
    if (const auto* user = getpwuid(p->info.st_uid)) p->owner = user->pw_name; else p->owner = std::to_string(p->info.st_uid);
    if (const auto* group = getgrgid(p->info.st_gid)) p->group = group->gr_name; else p->group = std::to_string(p->info.st_gid);
    if (p->entry.regular) if (const auto apps = fileApplications(p->entry); apps.preferred) p->opens = g_app_info_get_display_name(apps.preferred.get());
    g.props = p;
    openDialog(Dlg::Properties);
    g.dialogTab = 0;
    g.focus = 0;
    std::thread([p] {  // the size of everything in it, the picture's or the video's own data
        const auto add = [&](const fs::path& path) {
            struct stat st{};
            if (lstat(path.c_str(), &st) != 0) return;
            if (S_ISDIR(st.st_mode)) p->folders++;
            else { p->files++; p->bytes += static_cast<uint64_t>(st.st_size); }
            p->used += static_cast<uint64_t>(st.st_blocks) * 512;
        };
        for (const std::string& path : p->paths) {
            add(path);
            std::error_code ec;
            if (!fs::is_directory(fs::symlink_status(path, ec))) continue;
            for (fs::recursive_directory_iterator it(path, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end && !p->cancel; it.increment(ec)) add(it->path());
        }
        std::string media;
        int w = 0, h = 0;
        if (p->paths.size() == 1 && p->entry.kind == Kind::Image && gdk_pixbuf_get_file_info(p->paths[0].c_str(), &w, &h)) media = std::to_string(w) + " × " + std::to_string(h);
        else if (p->paths.size() == 1 && p->entry.regular && (p->entry.kind == Kind::Video || p->entry.kind == Kind::Audio)) media = durationText(probeDuration(p->paths[0]));
        { std::lock_guard<std::mutex> lock(p->mutex); p->media = media; }
        p->measured = true;
        previewWake();
    }).detach();
}
constexpr GChecksumType kHashes[] = {G_CHECKSUM_MD5, G_CHECKSUM_SHA1, G_CHECKSUM_SHA256};
void calculateHash(int which) {
    const auto p = g.props;
    if (!p || which < 0 || which > 2 || p->hashing.exchange(which) != -1) return;
    std::thread([p, which] {
        GChecksum* sum = g_checksum_new(kHashes[which]);
        std::ifstream in(p->paths[0], std::ios::binary);
        std::vector<char> buffer(1 << 20);
        while (!p->cancel && (in.read(buffer.data(), static_cast<std::streamsize>(buffer.size())), in.gcount() > 0)) g_checksum_update(sum, reinterpret_cast<const guchar*>(buffer.data()), in.gcount());
        { std::lock_guard<std::mutex> lock(p->mutex); p->hashes[which] = in.eof() ? g_checksum_get_string(sum) : i18n::tr("Could not read the file"); }
        g_checksum_free(sum);
        p->hashing = -1;
        previewWake();
    }).detach();
}
// A checksum was typed or pasted: the one of that length is worked out, and the dialog says whether it is the same.
void checkHash() {
    const int which = hashOfLength(cleanHash(g.dialogField.s).size());
    bool needed;
    { std::lock_guard<std::mutex> lock(g.props->mutex); needed = which >= 0 && g.props->hashes[which].empty(); }
    if (needed) calculateHash(which);
}

void toggleRight(int bit) {
    const auto p = g.props;
    if (!p || p->paths.size() != 1) return;
    const mode_t mode = (p->info.st_mode ^ static_cast<mode_t>(1u << bit)) & 07777;
    if (chmod(p->paths[0].c_str(), mode) != 0) { say(std::generic_category().message(errno)); return; }
    lstat(p->paths[0].c_str(), &p->info);
    g.dirty = true;
}
// The rights of a folder, given to everything in it. Folders can be opened by whoever reads them; files only stay programs if they were.
void spreadRights() {
    const auto p = g.props;
    if (!p || !p->entry.dir || p->entry.link) return;
    const auto word = [&](int shift) { const auto m = p->info.st_mode >> shift; return std::string(m & 4 ? "r" : "") + (m & 2 ? "w" : "") + (m & 1 ? "X" : ""); };
    submitCommands({{{"chmod", "-R", "--", "u=" + word(6) + ",g=" + word(3) + ",o=" + word(0), p->paths[0]}, p->entry.name, "", "", 0, ""}});
    say(i18n::tr("Changing the permissions of everything inside"));
}

// ---- small ones --------------------------------------------------------------------------------------------------------------------------
void selectMatching(const std::string& pattern) {
    const std::string glob = pattern.find_first_of("*?[") == std::string::npos ? "*" + pattern + "*" : pattern;
    pane().selected.clear();
    for (int i : pane().view) { const Entry& e = pane().entries[static_cast<size_t>(i)]; if (fnmatch(glob.c_str(), e.name.c_str(), FNM_CASEFOLD) == 0) pane().selected.insert(e.path); }
    pane().selectionDirty = true;
    g.dirty = true;
    if (pane().selected.empty()) say(i18n::tr("No file matches your search"));
}
void invertSelection() {
    std::set<std::string> rest;
    for (int i : pane().view) { const std::string& path = pane().entries[static_cast<size_t>(i)].path; if (!pane().selected.count(path)) rest.insert(path); }
    pane().selected = std::move(rest);
    pane().selectionDirty = true;
    g.dirty = true;
}
void zoom(int step) {
    const int to = step == 0 ? 1 : std::clamp(g.iconSize + step, 0, static_cast<int>(std::size(kFileIconSizes)) - 1);
    if (to != g.iconSize) runAct(item("", "", Act::SetIconSize, to));
}
// The file a link leads to, in its own folder.
void showTarget(const std::string& path) {
    std::error_code ec;
    const fs::path target = fs::canonical(path, ec);
    if (ec) { say(i18n::tr("The file this link leads to is gone")); return; }
    navigate(target.parent_path().string());
    pane().selectAfter = {target.string()};
}
// Files of the Templates folder of the user, offered under "New".
std::vector<fs::path> templates() {
    std::vector<fs::path> out;
    const char* folder = g_get_user_special_dir(G_USER_DIRECTORY_TEMPLATES);
    std::error_code ec;
    if (!folder || fs::path(folder) == homeDir()) return out;
    for (fs::directory_iterator it(folder, ec), end; !ec && it != end && out.size() < 20; it.increment(ec)) if (it->is_regular_file(ec) && it->path().filename().string()[0] != '.') out.push_back(it->path());
    std::sort(out.begin(), out.end());
    return out;
}

// ---- the dialogs of this file ----------------------------------------------------------------------------------------------------------------
// What the main button (or Enter) does. False: the dialog is one of window.h.
bool commitSheet() {
    switch (g.dialog) {
        case Dlg::Clash: answerClash(g.clash.folders ? Clash::Replace : Clash::KeepBoth); return true;  // (Enter never replaces a file)
        case Dlg::Login: commitLogin(); return true;
        case Dlg::Connect: { const std::string address = g.dialogField.s; if (!isAddress(address)) { say(i18n::tr("Start with sftp://, smb://, ftp://, dav:// or nfs://")); return true; } closeDialog(); startConnection(address); return true; }
        case Dlg::StopWork: g.worker.cancelAll(); g.running = false; return true;
        case Dlg::Properties: closeDialog(); return true;
        case Dlg::SelectMatching: { const std::string pattern = g.dialogField.s; closeDialog(); if (!pattern.empty()) selectMatching(pattern); return true; }
        case Dlg::PasteData: {
            const std::string name = g.dialogField.s;
            if (!validName(name)) { say(i18n::tr("That name is not valid")); return true; }
            closeDialog();
            pasteData(name);
            return true;
        }
        case Dlg::RenameMany: {
            std::string problem;
            Job j{Op::Rename, {}, "", {}};
            j.undo = {Undo::Moved, plannedNames(problem), "Rename"};
            if (!problem.empty()) { say(problem); return true; }
            closeDialog();
            if (!j.undo.pairs.empty()) g.worker.submit(std::move(j));
            return true;
        }
        default: return false;
    }
}
void sheetButton(int arg) {
    if (g.dialog == Dlg::Clash) { answerClash(static_cast<Clash>(arg)); return; }
    if (g.dialog == Dlg::Login && g.connection) { { std::lock_guard<std::mutex> lock(g.connection->mutex); g.connection->choice = arg; } g.connection->reply(); closeDialog(); return; }
    if (g.dialog != Dlg::Properties || !g.props) return;
    if (arg < 100) toggleRight(arg);
    else if (arg == 100) spreadRights();
    else if (arg < 200) calculateHash(arg - 110);
    else if (arg - 200 < static_cast<int>(g.props->shown.size())) copyText({g.props->shown[static_cast<size_t>(arg - 200)]});
}
void sheetTab(int tab) {
    g.dialogTab = tab;
    g.focus = g.dialog == Dlg::RenameMany || (g.dialog == Dlg::Properties && tab == 2) ? 2 : 0;
    if (g.dialog == Dlg::RenameMany || g.dialog == Dlg::Properties) g.dialogField = g.dialogField2 = {};
    g.dirty = true;
}
