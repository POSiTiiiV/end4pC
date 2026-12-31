// Finding files: in the subfolders too, by name or by what is written in them, and only some kinds or dates. Also the recent files, and how many
// things are in each folder. Threads do the reading; the window takes what they have found so far. Included once by fil3s.cpp, before the App.
#pragma once

constexpr size_t kFindMost = 20000;                      // more than this is no answer to anything
constexpr uint64_t kFindReads = 64ull * 1024 * 1024;     // a larger file is not looked into

struct Finder {
    std::atomic<bool> cancel{false}, done{false};
    std::mutex mutex;
    std::vector<Entry> found;  // what the window has not taken yet
    bool recent = false;       // the recent files, not a search
    int wakeFd = -1;

    void add(Entry e) {
        bool first;
        { std::lock_guard<std::mutex> lock(mutex); first = found.empty(); found.push_back(std::move(e)); }
        if (first) wake();
    }
    void wake() { const char c = 1; if (wakeFd >= 0 && write(wakeFd, &c, 1) < 0) {} }
};

// Every word in any order; or a pattern such as *.jpg.
bool nameMatches(const std::string& lower, const std::string& wanted) {
    if (wanted.find_first_of("*?") != std::string::npos) return fnmatch(wanted.c_str(), lower.c_str(), 0) == 0;
    std::istringstream words(wanted);
    for (std::string word; words >> word;) if (lower.find(word) == std::string::npos) return false;
    return true;
}
// Is `wanted` (in lower case) written in the file? Read in pieces that overlap, so a word across two pieces is found.
bool textInFile(const std::string& path, const std::string& wanted, const std::atomic<bool>& cancel) {
    std::ifstream in(path, std::ios::binary);
    std::string kept, piece(256 * 1024, '\0');
    for (bool first = true; !cancel && (in.read(piece.data(), static_cast<std::streamsize>(piece.size())), in.gcount() > 0); first = false) {
        const size_t n = static_cast<size_t>(in.gcount());
        if (first && std::memchr(piece.data(), 0, std::min<size_t>(n, 4096))) return false;  // not a text
        kept += lowerCase(piece.substr(0, n));
        if (kept.find(wanted) != std::string::npos) return true;
        if (kept.size() > wanted.size()) kept.erase(0, kept.size() - wanted.size());
    }
    return false;
}

std::shared_ptr<Finder> findFiles(const std::string& root, const std::string& text, bool deep, bool contents, bool showHidden, int wakeFd) {
    auto f = std::make_shared<Finder>();
    f->wakeFd = wakeFd;
    std::thread([f, root, wanted = lowerCase(text), deep, contents, showHidden] {
        std::deque<fs::path> folders = {root};  // (the near ones first)
        size_t count = 0;
        while (!folders.empty() && !f->cancel && count < kFindMost) {
            const fs::path folder = folders.front();
            folders.pop_front();
            std::error_code ec;
            for (fs::directory_iterator it(folder, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end && !f->cancel && count < kFindMost; it.increment(ec)) {
                const std::string name = it->path().filename().string();
                if (!showHidden && name[0] == '.') continue;
                std::error_code e2;
                const bool real = fs::is_directory(it->symlink_status(e2));
                if (deep && real) folders.push_back(it->path());  // (links are not followed: they can go round in a circle)
                if (contents ? real : !nameMatches(lowerCase(name), wanted)) continue;
                Entry e;
                if (!readEntry(it->path(), e)) continue;
                if (contents && (!e.regular || e.size > kFindReads || !textInFile(e.path, wanted, f->cancel))) continue;
                e.where = folder == fs::path(root) ? "" : folder.lexically_relative(root).string();
                f->add(std::move(e));
                count++;
            }
        }
        f->done = true;
        f->wake();
    }).detach();
    return f;
}

// What programs wrote in the list of recent files of the desktop, newest first.
std::shared_ptr<Finder> recentFiles(int wakeFd) {
    auto f = std::make_shared<Finder>();
    f->wakeFd = wakeFd;
    f->recent = true;
    std::thread([f] {
        GBookmarkFile* list = g_bookmark_file_new();
        const std::string path = envDir("XDG_DATA_HOME", homeDir() + "/.local/share") + "/recently-used.xbel";
        if (g_bookmark_file_load_from_file(list, path.c_str(), nullptr)) {
            std::vector<std::pair<gint64, std::string>> files;
            gchar** uris = g_bookmark_file_get_uris(list, nullptr);
            for (gchar** uri = uris; *uri; ++uri) {
                std::string file;
                GDateTime* when = g_bookmark_file_get_visited_date_time(list, *uri, nullptr);
                if (when && uriDecode(*uri, file)) files.emplace_back(-g_date_time_to_unix(when), file);
            }
            g_strfreev(uris);
            std::sort(files.begin(), files.end());
            for (size_t i = 0, shown = 0; i < files.size() && shown < 300 && !f->cancel; i++) {
                Entry e;
                if (!readEntry(files[i].second, e)) continue;
                e.where = fs::path(e.path).parent_path().string();
                if (e.where.rfind(homeDir() + "/", 0) == 0) e.where = "~" + e.where.substr(homeDir().size());
                e.mtime = -files[i].first;  // (sorted by date, the last used is first)
                f->add(std::move(e));
                shown++;
            }
        }
        g_bookmark_file_free(list);
        f->done = true;
        f->wake();
    }).detach();
    return f;
}

// ---- only some of them ---------------------------------------------------------------------------------------------------------------------
constexpr const char* kTypeFilters[] = {"Any type", "Folders", "Pictures", "Videos", "Music", "Documents", "Archives", "Code"};
constexpr const char* kDateFilters[] = {"Any time", "Today", "Last 7 days", "Last 30 days", "This year"};
bool typeAccepted(const Entry& e, int filter) {
    static const std::set<std::string> documents = {"doc", "docx", "odt", "rtf", "xls", "xlsx", "ods", "csv", "ppt", "pptx", "odp", "epub", "md", "tex"};
    switch (filter) {
        case 1: return e.dir;
        case 2: return e.kind == Kind::Image;
        case 3: return e.kind == Kind::Video;
        case 4: return e.kind == Kind::Audio;
        case 5: return e.kind == Kind::Pdf || (e.kind == Kind::Text && !e.dir) || documents.count(e.extension);
        case 6: return e.kind == Kind::Archive;
        case 7: return e.kind == Kind::Code;
        default: return true;
    }
}
bool dateAccepted(time_t when, int filter, time_t now) {
    if (filter == 0) return true;
    struct tm t{};
    localtime_r(&now, &t);
    t.tm_hour = t.tm_min = t.tm_sec = 0;
    if (filter == 4) { t.tm_mon = 0; t.tm_mday = 1; }
    else if (filter == 2) t.tm_mday -= 6;
    else if (filter == 3) t.tm_mday -= 29;
    t.tm_isdst = -1;
    return when >= mktime(&t);
}

// ---- groups ----------------------------------------------------------------------------------------------------------------------------------
// The heading an entry goes under when the files are shown in groups, after what they are sorted by.
std::string groupOf(const Entry& e, Sort by, time_t now) {
    if (by == Sort::Date || by == Sort::Created || by == Sort::Accessed) {
        const time_t when = by == Sort::Date ? e.mtime : by == Sort::Accessed ? e.atime : e.created ? e.created->tv_sec : 0;
        if (when <= 0) return i18n::tr("Unknown");
        struct tm day{}, today{};
        localtime_r(&when, &day);
        localtime_r(&now, &today);
        if (when > now) return i18n::tr("Today");
        for (int filter : {1, 2}) if (dateAccepted(when, filter, now)) return i18n::tr(filter == 1 ? "Today" : "Last 7 days");
        char month[64];
        std::strftime(month, sizeof month, "%B %Y", &day);
        return month;
    }
    if (e.dir) return i18n::tr("Folders");
    if (by == Sort::Size) return i18n::tr(e.size < (1 << 20) ? "Under 1 MB" : e.size < (100 << 20) ? "1 to 100 MB" : e.size < (1ull << 30) ? "100 MB to 1 GB" : "Over 1 GB");
    if (by == Sort::Type) {
        static const char* kinds[] = {"Folders", "Pictures", "Music", "Videos", "Archives", "PDF", "Text", "Code", "Others"};
        return i18n::tr(kinds[static_cast<int>(e.kind)]);
    }
    if (by == Sort::Extension) return e.extension.empty() ? std::string(i18n::tr("Others")) : "." + e.extension;
    const char* end = g_utf8_find_next_char(e.name.c_str(), nullptr);
    const std::string letter = e.name.substr(0, static_cast<size_t>(end - e.name.c_str()));
    if (!g_utf8_validate(letter.c_str(), -1, nullptr) || !g_unichar_isalpha(g_utf8_get_char(letter.c_str()))) return "0–9 #";
    gchar* upper = g_utf8_strup(letter.c_str(), -1);
    const std::string out = upper;
    g_free(upper);
    return out;
}

// ---- how many things are in each folder ------------------------------------------------------------------------------------------------------------
struct FolderCounts {
    std::mutex mutex;
    std::map<std::string, std::pair<time_t, int>> known;  // the folder, when it was changed, how many things are in it
    std::set<std::string> asked;
    int wakeFd = -1;

    int get(const Entry& e) {  // -1: not known yet
        std::lock_guard<std::mutex> lock(mutex);
        const auto it = known.find(e.path);
        if (it != known.end() && it->second.first == e.mtime) return it->second.second;
        if (asked.size() < 64 && asked.insert(e.path).second) {
            times[e.path] = e.mtime;
            if (asked.size() == 1) std::thread([this] { run(); }).detach();
        }
        return -1;
    }

  private:
    std::map<std::string, time_t> times;
    void run() {
        while (true) {
            std::string path;
            { std::lock_guard<std::mutex> lock(mutex); if (asked.empty()) break; path = *asked.begin(); }
            int n = 0;
            if (DIR* d = opendir(path.c_str())) {
                while (const dirent* e = readdir(d)) if (e->d_name[0] != '.' ) n++;
                closedir(d);
            }
            std::lock_guard<std::mutex> lock(mutex);
            if (known.size() > 20000) known.clear();
            known[path] = {times[path], n};
            times.erase(path);
            asked.erase(path);
        }
        const char c = 1;
        if (wakeFd >= 0 && write(wakeFd, &c, 1) < 0) {}
    }
};
