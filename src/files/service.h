// The entries other programs add to the right-click menu: the "service menus" of KDE, .desktop files in kio/servicemenus (Ark, KDE Connect, Claude...).
// Included once by fil3s.cpp, inside the anonymous namespace.
#pragma once

struct Service {
    std::string name, icon, exec, submenu, folder;
    std::vector<std::string> mimes, notMimes;
    bool top = false;  // wants to be in the menu itself, not in the submenu
    int least = 0, most = 0;
};

std::vector<std::string> keyList(GKeyFile* k, const char* group, const char* name) {
    std::vector<std::string> out;
    gchar* text = g_key_file_get_string(k, group, name, nullptr);
    std::stringstream in(text ? text : "");
    g_free(text);
    for (std::string s; std::getline(in, s, ';');) if (!s.empty()) out.push_back(s);
    return out;
}
std::string keyText(GKeyFile* k, const char* group, const char* name, bool translated = false) {
    gchar* text = translated ? g_key_file_get_locale_string(k, group, name, nullptr, nullptr) : g_key_file_get_string(k, group, name, nullptr);
    const std::string out = text ? text : "";
    g_free(text);
    return out;
}
bool canRun(std::string program) {
    if (!program.empty() && program.front() == '"') program = program.substr(1, program.find('"', 1) - 1);
    return program.empty() || haveTool(program);
}

void readServices(const fs::path& file, std::vector<Service>& out) {
    GKeyFile* k = g_key_file_new();
    const char* main = "Desktop Entry";
    if (g_key_file_load_from_file(k, file.c_str(), G_KEY_FILE_KEEP_TRANSLATIONS, nullptr) && keyText(k, main, "Hidden") != "true" && canRun(keyText(k, main, "TryExec"))) {
        // (what asks for a remote protocol only, or for a right the system may refuse, is not for here)
        const auto protocols = keyList(k, main, "X-KDE-Protocols");
        const bool local = protocols.empty() || std::find(protocols.begin(), protocols.end(), "file") != protocols.end();
        Service base;
        base.submenu = keyText(k, main, "X-KDE-Submenu", true);
        base.mimes = keyList(k, main, "MimeType");
        if (base.mimes.empty()) base.mimes = keyList(k, main, "X-KDE-MimeType");
        base.notMimes = keyList(k, main, "ExcludeServiceTypes");
        base.top = keyText(k, main, "X-KDE-Priority") == "TopLevel";
        base.folder = keyText(k, main, "Path");
        if (const std::string n = keyText(k, main, "X-KDE-RequiredNumberOfUrls"); !n.empty()) base.least = base.most = std::atoi(n.c_str());
        if (const std::string n = keyText(k, main, "X-KDE-MinNumberOfUrls"); !n.empty()) base.least = std::atoi(n.c_str());
        if (const std::string n = keyText(k, main, "X-KDE-MaxNumberOfUrls"); !n.empty()) base.most = std::atoi(n.c_str());
        if (local) for (const std::string& action : keyList(k, main, "Actions")) {
            const std::string group = "Desktop Action " + action;
            Service s = base;
            s.name = keyText(k, group.c_str(), "Name", true);
            s.icon = keyText(k, group.c_str(), "Icon");
            s.exec = keyText(k, group.c_str(), "Exec");
            if (!s.name.empty() && !s.exec.empty() && canRun(keyText(k, group.c_str(), "TryExec"))) out.push_back(std::move(s));
        }
    }
    g_key_file_free(k);
}
std::vector<Service> loadServices() {
    std::vector<Service> out;
    std::vector<std::string> bases = {envDir("XDG_DATA_HOME", homeDir() + "/.local/share")};
    std::stringstream in(envDir("XDG_DATA_DIRS", "/usr/local/share:/usr/share"));
    for (std::string dir; std::getline(in, dir, ':');) if (!dir.empty()) bases.push_back(dir);
    std::set<std::string> seen;  // (a file of the user replaces the one of the system with that name)
    for (const std::string& base : bases) {
        std::error_code ec;
        for (fs::directory_iterator it(base + "/kio/servicemenus", ec), end; !ec && it != end; it.increment(ec))
            if (it->path().extension() == ".desktop" && seen.insert(it->path().filename().string()).second) readServices(it->path(), out);
    }
    return out;
}

bool mimeFits(const std::string& wanted, const std::string& mime) {
    if (wanted == "all/all" || wanted == "application/octet-stream") return true;
    if (wanted == "all/allfiles") return mime != "inode/directory";
    if (wanted.size() > 2 && wanted.compare(wanted.size() - 2, 2, "/*") == 0) return mime.rfind(wanted.substr(0, wanted.size() - 1), 0) == 0;
    gchar *a = g_content_type_from_mime_type(mime.c_str()), *b = g_content_type_from_mime_type(wanted.c_str());
    const bool same = a && b && g_content_type_is_a(a, b);
    g_free(a);
    g_free(b);
    return same;
}
bool serviceFits(const Service& s, const std::vector<std::string>& mimes) {
    const int n = static_cast<int>(mimes.size());
    if ((s.least && n < s.least) || (s.most && n > s.most)) return false;
    if (n > 1 && s.exec.find("%F") == std::string::npos && s.exec.find("%U") == std::string::npos && !s.most) return false;
    for (const std::string& mime : mimes) {
        const auto fits = [&](const std::string& wanted) { return mimeFits(wanted, mime); };
        if (std::none_of(s.mimes.begin(), s.mimes.end(), fits) || std::any_of(s.notMimes.begin(), s.notMimes.end(), fits)) return false;
    }
    return true;
}

// The command with the files in the place of %f, %F, %u, %U. The line is split first, so a file name is always one argument, whatever is in it.
std::vector<std::string> serviceCommand(const Service& s, const std::vector<std::string>& paths) {
    gint count = 0;
    gchar** words = nullptr;
    std::vector<std::string> out;
    if (paths.empty() || !g_shell_parse_argv(s.exec.c_str(), &count, &words, nullptr)) return out;
    for (gint i = 0; i < count; i++) {
        const std::string word = words[i];
        if (word == "%F") { out.insert(out.end(), paths.begin(), paths.end()); continue; }
        if (word == "%U") { for (const std::string& path : paths) out.push_back(uriEncode(path)); continue; }
        std::string made;
        for (size_t k = 0; k < word.size(); k++) {
            if (word[k] != '%' || k + 1 == word.size()) { made += word[k]; continue; }
            const char c = word[++k];
            if (c == 'f') made += paths[0];
            else if (c == 'u') made += uriEncode(paths[0]);
            else if (c == 'd') made += fs::path(paths[0]).parent_path().string();
            else if (c == 'n') made += fs::path(paths[0]).filename().string();
            else if (c == 'c') made += s.name;
            else if (c == '%') made += '%';
        }
        if (!made.empty() || word.empty()) out.push_back(made);  // (%i and such leave nothing)
    }
    g_strfreev(words);
    return out;
}
