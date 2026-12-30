

const std::map<std::string, std::vector<double>>& materialShapes() {
    static const auto shapes = [] {
        std::map<std::string, std::vector<double>> out;
        std::ifstream f(assetsDir() + "/shapes.txt");
        std::string line;
        while (std::getline(f, line)) {
            std::stringstream ss(line);
            std::string name;
            ss >> name;
            std::vector<double> nums;
            for (double v; ss >> v;) nums.push_back(v);
            if (!name.empty() && nums.size() >= 8 && (nums.size() - 2) % 6 == 0) out[name] = std::move(nums);
        }
        return out;
    }();
    return shapes;
}

void shapePath(cairo_t* cr, const std::string& name, double x, double y, double size) {
    const auto& all = materialShapes();
    auto it = all.find(name);
    if (it == all.end()) it = all.find("Cookie9Sided");
    if (it == all.end()) return;
    const auto& n = it->second;
    cairo_new_sub_path(cr);
    cairo_move_to(cr, x + n[0] * size, y + n[1] * size);
    for (size_t i = 2; i + 5 < n.size(); i += 6)
        cairo_curve_to(cr, x + n[i] * size, y + n[i + 1] * size, x + n[i + 2] * size, y + n[i + 3] * size, x + n[i + 4] * size, y + n[i + 5] * size);
    cairo_close_path(cr);
}

constexpr int kSelW = 1400, kSelH = 812, kSelRadius = 32;
constexpr int kMainX = 252, kMainW = kSelW - kMainX - 16;
constexpr int kTileGap = 12;
constexpr double kRowH = 178;  // about how high a row of the grid is: it is made to fit the pictures in it
constexpr size_t kMaxRecents = 60;
constexpr int kSearchY = 16, kSearchH = 44, kHeroY = 72, kHeroH = 282, kHeadY = 370, kGridTop = 406, kGridH = kSelH - kGridTop - 16;
constexpr double kModeSeconds = 0.18;
constexpr const char* kSelTitleFont = "Sans Bold 15";
constexpr const char* kSelChipFont = "Sans 9";
constexpr const char* kSelSmallFont = "Sans 9";

int g_thumbFd = -1;
int g_thumbWrite = -1;

std::string expandHome(const std::string& path) {
    return !path.empty() && path[0] == '~' ? homeDir() + path.substr(1) : path;
}

std::string schemeLabel(const std::string& id) {
    std::string out = id.rfind("scheme-", 0) == 0 ? id.substr(7) : id;
    bool up = true;
    for (char& c : out) {
        if (c == '-') { c = ' '; up = true; }
        else if (up) { c = static_cast<char>(std::toupper(static_cast<unsigned char>(c))); up = false; }
    }
    return out;
}

const std::vector<std::pair<std::string, std::string>> kOnlineProviders = {{"kpopping", "Kpopping"}, {"youtube", "YouTube"}, {"wallhaven", "Wallhaven"}, {"uhdpaper", "UHDPaper"}, {"unsplash", "Unsplash"}, {"pexels", "Pexels"}};
bool providerNeedsKey(const std::string& p) { return p == "unsplash" || p == "pexels"; }
std::string providerLabel(const std::string& p) {
    for (const auto& [id, name] : kOnlineProviders) if (id == p) return name;
    return p;
}
const std::vector<std::pair<std::string, std::string>> kWallhavenSorts = {{"Top", "toplist"}, {"Hot", "hot"}, {"Latest", "date_added"}, {"Random", "random"}, {"Views", "views"}, {"Favorites", "favorites"}};
const char* kOnlineResLabels[3] = {"1080p", "2K", "4K"};
const int kOnlineResWidths[3] = {1920, 2560, 3840};
std::string onlinePrefsFile() { return stateDir() + "/wallpaper-online.txt"; }
void loadOnlinePrefs(Selector& sel) {
    std::ifstream f(onlinePrefsFile());
    std::string line;
    bool resSet = false;
    while (std::getline(f, line)) {
        if (line.rfind("sort=", 0) == 0) {
            for (const auto& [lab, id] : kWallhavenSorts) if (line.substr(5) == id) sel.onlineSort = id;
        } else if (line.rfind("res=", 0) == 0) {
            for (int i = 0; i < 3; i++) if (line.substr(4) == kOnlineResLabels[i]) { sel.onlineRes = i; resSet = true; }
        }
    }
    (void)resSet;
}
void saveOnlinePrefs(const Selector& sel) {
    std::filesystem::create_directories(stateDir());
    std::ofstream f(onlinePrefsFile(), std::ios::trunc);
    f << "sort=" << sel.onlineSort << "\nres=" << kOnlineResLabels[std::clamp(sel.onlineRes, 0, 2)] << "\n";
}
std::string onlineTileKey(const std::string& provider, const std::string& id) { return "online:" + provider + ":" + id; }
bool isOnlineTile(const std::string& key) { return key.rfind("online:", 0) == 0; }
// A folder in the grid: "folder:<path>" opens it, "up:<path>" is the tile that goes back to the parent.
bool isFolderTile(const std::string& key) { return key.rfind("folder:", 0) == 0 || key.rfind("up:", 0) == 0; }
std::string folderTilePath(const std::string& key) { return key.substr(key.find(':') + 1); }
// Several wallpapers used together ("set:...") and a layout for them ("layout:N"): 08c_picker_sets.inc.
bool isSetTile(const std::string& key) { return key.rfind("set:", 0) == 0; }
bool isLayoutTile(const std::string& key) { return key.rfind("layout:", 0) == 0; }
const OnlineItem* onlineItemFor(const Selector& sel, const std::string& key) {
    for (const auto& it : sel.onlineItems) if (onlineTileKey(sel.onlineProvider, it.id) == key) return &it;
    return nullptr;
}

// A video wallpaper (played by mpvpaper, scripts/video_wallpaper.sh). The shell itself only ever paints the still picture of it.
bool isVideoExt(const std::string& lowerExt) { return lowerExt == "mp4" || lowerExt == "webm" || lowerExt == "mkv" || lowerExt == "mov"; }
bool isVideoPath(const std::string& path) {
    const size_t dot = path.rfind('.');
    return dot != std::string::npos && isVideoExt(lowerCopy(path.substr(dot + 1)));
}
std::vector<std::string> collectWallpapers(const std::string& dir) {
    std::vector<std::string> out;
    if (DIR* d = opendir(dir.c_str())) {
        while (const dirent* e = readdir(d)) {
            const std::string name = e->d_name;
            const size_t dot = name.rfind('.');
            if (dot == std::string::npos || name[0] == '.') continue;
            const std::string ext = lowerCopy(name.substr(dot + 1));
            if (ext == "jpg" || ext == "jpeg" || ext == "png" || ext == "webp" || isVideoExt(ext)) out.push_back(dir + "/" + name);
        }
        closedir(d);
    }
    return out;
}
// Every picture in dir and in all the folders under it. A folder already walked (a symlink that points back up) is skipped.
constexpr int kMaxFolderDepth = 8;
std::vector<std::string> collectWallpapersDeep(const std::string& dir, int depth = 0, std::set<std::string>* seen = nullptr) {
    std::set<std::string> local;
    if (!seen) seen = &local;
    char real[PATH_MAX];
    if (!realpath(dir.c_str(), real) || !seen->insert(real).second) return {};
    std::vector<std::string> out = collectWallpapers(dir);
    if (depth >= kMaxFolderDepth) return out;
    if (DIR* d = opendir(dir.c_str())) {
        std::vector<std::string> subs;
        while (const dirent* e = readdir(d)) {
            const std::string name = e->d_name;
            if (name[0] == '.') continue;
            struct stat st{};
            const std::string full = dir + "/" + name;
            if (stat(full.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) subs.push_back(full);
        }
        closedir(d);
        for (const std::string& sub : subs)
            for (std::string& f : collectWallpapersDeep(sub, depth + 1, seen)) out.push_back(std::move(f));
    }
    return out;
}
void sortNewestFirst(std::vector<std::string>& out) {
    std::map<std::string, long long> added;
    for (const auto& path : out) {
        struct statx st{};
        long long t = 0;
        if (statx(AT_FDCWD, path.c_str(), 0, STATX_BTIME | STATX_MTIME, &st) == 0)
            t = (st.stx_mask & STATX_BTIME) ? static_cast<long long>(st.stx_btime.tv_sec) * 1000000000LL + st.stx_btime.tv_nsec
                                            : static_cast<long long>(st.stx_mtime.tv_sec) * 1000000000LL + st.stx_mtime.tv_nsec;
        added[path] = t;
    }
    std::sort(out.begin(), out.end(), [&](const std::string& a, const std::string& b) {
        if (added[a] != added[b]) return added[a] > added[b];
        return strcasecmp(a.c_str(), b.c_str()) < 0;
    });
}
std::vector<std::string> listWallpapers(const std::string& dir) {
    std::vector<std::string> out = collectWallpapers(dir);
    sortNewestFirst(out);
    return out;
}
std::vector<std::string> wallpaperFolders(const std::string& dir) {
    std::vector<std::string> out;
    if (DIR* d = opendir(dir.c_str())) {
        while (const dirent* e = readdir(d)) {
            const std::string name = e->d_name;
            if (name[0] == '.') continue;
            struct stat st{};
            const std::string full = dir + "/" + name;
            if (stat(full.c_str(), &st) == 0 && S_ISDIR(st.st_mode) && !collectWallpapersDeep(full).empty()) out.push_back(full);
        }
        closedir(d);
    }
    std::sort(out.begin(), out.end(), [](const std::string& a, const std::string& b) { return strcasecmp(a.c_str(), b.c_str()) < 0; });
    return out;
}

std::string cachedPicture(const std::string& src, const char* ending) {
    struct stat st{};
    stat(src.c_str(), &st);
    char name[64];
    std::snprintf(name, sizeof name, "%016zx%s", std::hash<std::string>{}(src + "|" + std::to_string(st.st_mtim.tv_sec) + "." + std::to_string(st.st_mtim.tv_nsec) + "|" + std::to_string(st.st_size)), ending);
    const char* c = std::getenv("XDG_CACHE_HOME");
    return (c ? std::string(c) : homeDir() + "/.cache") + "/end4pC/thumbs/" + name;
}
std::string thumbCachePath(const std::string& src) { return cachedPicture(src, ".whole.png"); }
std::string heroCachePath(const std::string& src) { return cachedPicture(src, ".hero.jpg"); }

cairo_surface_t* loadPicture(const std::string& file) {
    if (file.size() > 4 && file.compare(file.size() - 4, 4, ".png") == 0) {  // (much quicker than the loaders of gdk-pixbuf)
        cairo_surface_t* png = cairo_image_surface_create_from_png(file.c_str());
        if (cairo_surface_status(png) == CAIRO_STATUS_SUCCESS) return png;
        cairo_surface_destroy(png);
    }
    GdkPixbuf* pb = gdk_pixbuf_new_from_file(file.c_str(), nullptr);
    if (!pb) return nullptr;
    cairo_surface_t* img = surfaceFromPixbuf(pb);
    g_object_unref(pb);
    return img;
}
// The whole picture, as high as the rows of the grid get.
cairo_surface_t* loadThumbSurface(const std::string& file) {
    cairo_surface_t* big = loadPicture(file);
    if (!big) return nullptr;
    const int bw = cairo_image_surface_get_width(big), bh = cairo_image_surface_get_height(big);
    const double k = std::min(1.0, 220.0 / bh);
    cairo_surface_t* small = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, std::max(1, static_cast<int>(bw * k + 0.5)), std::max(1, static_cast<int>(bh * k + 0.5)));
    cairo_t* cr = mkcr(small);
    cairo_scale(cr, k, k);
    cairo_set_source_surface(cr, big, 0, 0);
    cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_GOOD);
    cairo_paint(cr);
    cairo_destroy(cr);
    cairo_surface_destroy(big);
    return small;
}

// Width and height from the first bytes of a JPEG, PNG or WebP (0, 0: neither). gdk-pixbuf takes 20 ms for each, too slow for a whole library.
std::pair<int, int> pictureSize(const std::string& path) {
    const int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return {0, 0};
    unsigned char b[30] = {};
    const auto at = [&](off_t from, size_t n) { return pread(fd, b, n, from) == static_cast<ssize_t>(n); };
    std::pair<int, int> size{0, 0};
    if (!at(0, 30)) {}
    else if (std::memcmp(b, "\x89PNG", 4) == 0) size = {b[16] << 24 | b[17] << 16 | b[18] << 8 | b[19], b[20] << 24 | b[21] << 16 | b[22] << 8 | b[23]};
    else if (std::memcmp(b, "RIFF", 4) == 0 && std::memcmp(b + 8, "WEBPVP8", 7) == 0) {
        if (b[15] == 'X') size = {1 + (b[24] | b[25] << 8 | b[26] << 16), 1 + (b[27] | b[28] << 8 | b[29] << 16)};
        else if (b[15] == 'L') size = {1 + (b[21] | (b[22] & 0x3F) << 8), 1 + (b[22] >> 6 | b[23] << 2 | (b[24] & 0x0F) << 10)};
        else size = {(b[26] | b[27] << 8) & 0x3FFF, (b[28] | b[29] << 8) & 0x3FFF};
    } else if (b[0] == 0xFF && b[1] == 0xD8) {
        off_t from = 2;
        for (int i = 0; i < 500 && at(from, 9) && b[0] == 0xFF; i++) {
            if (b[1] >= 0xC0 && b[1] <= 0xCF && b[1] != 0xC4 && b[1] != 0xC8 && b[1] != 0xCC) { size = {b[7] << 8 | b[8], b[5] << 8 | b[6]}; break; }
            from += b[1] == 0xFF ? 1 : 2 + (b[2] << 8 | b[3]);
        }
    }
    close(fd);
    return size;
}
std::map<std::string, double> g_aspect;  // width / height of the pictures seen so far
int g_aspectGen = 0;
std::mutex g_aspectMx;
std::map<std::string, double> g_aspectNew;  // (read by the thread of readAspects)
double aspectOfFile(const std::string& path) {
    const auto [w, h] = pictureSize(path);
    return w > 0 && h > 0 ? double(w) / h : 16.0 / 9;
}
void aspectsRead();
// The first ones now, the others in a thread: aspectsRead() takes them when it is done.
void readAspects(const std::vector<std::string>& files) {
    std::vector<std::string> later;
    size_t now = 0;
    for (const std::string& f : files) {
        if (g_aspect.count(f)) continue;
        if (now++ < 80) g_aspect[f] = aspectOfFile(f);
        else later.push_back(f);
    }
    if (now) g_aspectGen++;
    if (later.empty()) return;
    std::thread([later] {
        std::map<std::string, double> got;
        for (const std::string& f : later) got[f] = aspectOfFile(f);
        {
            std::lock_guard<std::mutex> lock(g_aspectMx);
            g_aspectNew.merge(got);
        }
        aspectsRead();
    }).detach();
}

// The previews that are still missing, made ahead by scripts/thumb.sh. on: false ends it.
void prepareThumbs(const std::string& dir, const std::string& videos, bool on) {
    const std::string list = std::filesystem::path(thumbCachePath("")).parent_path().string() + "/missing.tsv";
    if (!on) { std::remove(list.c_str()); return; }
    std::thread([dir, videos, list] {  // (thousands of files to look at)
        std::string missing;
        std::vector<std::string> files = collectWallpapersDeep(dir);
        for (std::string& f : collectWallpapersDeep(videos)) files.push_back(std::move(f));
        for (const auto place : {thumbCachePath, heroCachePath})  // (first all the small ones)
            for (const std::string& f : files)
                if (const std::string to = place(f); access(to.c_str(), F_OK) != 0 && f.find_first_of("\n\t") == f.npos) missing += f + "\t" + to + "\n";
        if (missing.empty()) return;
        std::error_code error;
        std::filesystem::create_directories(std::filesystem::path(list).parent_path(), error);
        const std::string part = list + ".part", script = scriptPath("thumb.sh");
        if (!(std::ofstream(part) << missing).flush() || std::rename(part.c_str(), list.c_str()) != 0) return;
        runDetached({script.c_str(), "all", list.c_str()});
    }).detach();
}

std::pair<int, int> tilesSeen(const Selector& sel);
void startThumbJobs(App& app) {
    Selector& sel = app.sel;
    const auto [seen, seenEnd] = sel.jobs.empty() ? std::pair{0, 0} : tilesSeen(sel);
    while (sel.inflight < 3 && !sel.jobs.empty() && g_thumbWrite >= 0) {
        // What is on the screen goes before what was scrolled past.
        auto next = std::find_if(sel.jobs.begin(), sel.jobs.end(), [&](const auto& j) {
            return j.second.ends_with(".hero.jpg") || std::find(sel.files.begin() + seen, sel.files.begin() + seenEnd, j.first) != sel.files.begin() + seenEnd;
        });
        if (next == sel.jobs.end()) next = sel.jobs.begin();
        const auto job = *next;
        sel.jobs.erase(next);
        const std::string script = scriptPath("thumb.sh");
        if (fork() == 0) {
            childSignalReset();
            dup2(g_thumbWrite, STDOUT_FILENO);
            int nul = open("/dev/null", O_RDWR);
            dup2(nul, STDERR_FILENO);
            execl(script.c_str(), script.c_str(), job.first.c_str(), job.second.c_str(), nullptr);
            _exit(127);
        }
        sel.inflight++;
    }
}

cairo_surface_t* setCard(App& app, const std::string& key);
cairo_surface_t* thumbFor(App& app, const std::string& path) {
    Selector& sel = app.sel;
    if (isSetTile(path) || isLayoutTile(path)) return setCard(app, path);
    if (auto it = sel.thumbs.find(path); it != sel.thumbs.end()) return it->second;
    if (isOnlineTile(path)) {
        const OnlineItem* oi = onlineItemFor(sel, path);
        cairo_surface_t* surf = oi ? loadThumbSurface(oi->thumb) : nullptr;
        if (oi) sel.thumbs[path] = surf;
        return surf;
    }
    const std::string file = thumbCachePath(path);
    if (access(file.c_str(), R_OK) == 0) {
        cairo_surface_t* surf = loadThumbSurface(file);
        sel.thumbs[path] = surf;
        return surf;
    }
    if (sel.requested.insert(path).second) {
        sel.jobs.emplace_back(path, file);
        startThumbJobs(app);
    }
    return nullptr;
}

// The picture the picker is about: the wallpaper, or that of the chosen tile.
std::string selectorWallpaper(const App& app) {
    if (app.sel.tile)
        for (const CollageTile& t : collageTiles(collageForOutput(app, app.sel.wallpaperTarget), 100, 100))
            if (t.id == app.sel.tile && !t.img.empty()) return t.img;
    return app.sel.wallpaperTarget.empty() ? app.wallpaper : wallpaperForOutput(app, app.sel.wallpaperTarget);
}

bool defaultPreviewHasOverrides(const App& app) {
    return app.cfg.perMonitorWallpapers && app.sel.wallpaperTarget.empty() &&
        std::any_of(app.outputs.begin(), app.outputs.end(), [&](const auto& output) {
            const auto override = app.monitorWallpapers.find(output->connector);
            std::error_code error;
            return override != app.monitorWallpapers.end() && std::filesystem::is_regular_file(override->second, error);
        });
}

void clearSelectorHero(Selector& sel) {
    if (sel.hero) cairo_surface_destroy(sel.hero);
    if (sel.heroBlur) cairo_surface_destroy(sel.heroBlur);
    sel.hero = sel.heroBlur = nullptr;
}

cairo_surface_t* heroFor(App& app) {
    Selector& sel = app.sel;
    const auto& wallpaper = selectorWallpaper(app);
    if (sel.heroPath != wallpaper) {
        clearSelectorHero(sel);
        sel.heroPath = wallpaper;
        sel.heroW = sel.heroH = 0;
        if (!sel.heroPath.empty()) gdk_pixbuf_get_file_info(sel.heroPath.c_str(), &sel.heroW, &sel.heroH);
    }
    if (!sel.hero && !sel.heroPath.empty()) {
        const std::string file = heroCachePath(sel.heroPath);
        if (access(file.c_str(), R_OK) == 0) {
            if (GdkPixbuf* pb = gdk_pixbuf_new_from_file(file.c_str(), nullptr)) {
                sel.hero = surfaceFromPixbuf(pb);
                g_object_unref(pb);
            }
        } else if (sel.requested.insert(file).second) {
            sel.jobs.insert(sel.jobs.begin(), {sel.heroPath, file});
            startThumbJobs(app);
        }
    }
    return sel.hero;
}

cairo_surface_t* blurredSelectorHero(Selector& sel, cairo_surface_t* hero) {
    if (sel.heroBlur) return sel.heroBlur;
    if (!hero) return nullptr;
    const int w = cairo_image_surface_get_width(hero), h = cairo_image_surface_get_height(hero);
    const double scale = std::min(1.0, 192.0 / std::max(w, h));
    const int sw = std::max(1, static_cast<int>(w * scale)), sh = std::max(1, static_cast<int>(h * scale));
    cairo_surface_t* blurred = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, sw, sh);
    if (cairo_surface_status(blurred) != CAIRO_STATUS_SUCCESS) {
        cairo_surface_destroy(blurred);
        return nullptr;
    }
    cairo_t* cr = mkcr(blurred);
    cairo_scale(cr, double(sw) / w, double(sh) / h);
    cairo_set_source_surface(cr, hero, 0, 0);
    cairo_pattern_set_extend(cairo_get_source(cr), CAIRO_EXTEND_PAD);
    cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_GOOD);
    cairo_paint(cr);
    cairo_destroy(cr);
    boxBlurArgb32(blurred, 3, 3);
    sel.heroBlur = blurred;
    return blurred;
}

std::string wpListFile(const char* name) { return stateDir() + "/" + name; }
std::vector<std::string> readPathList(const std::string& file) {
    std::vector<std::string> out;
    std::ifstream f(file);
    std::string line;
    while (std::getline(f, line)) if (!line.empty()) out.push_back(line);
    return out;
}
void writePathList(const std::string& file, const std::vector<std::string>& v) {
    std::filesystem::create_directories(stateDir());
    std::ofstream f(file, std::ios::trunc);
    for (const auto& p : v) f << p << "\n";
}
bool isFavourite(const Selector& sel, const std::string& path) { return std::find(sel.favs.begin(), sel.favs.end(), path) != sel.favs.end(); }

std::string baseName(const std::string& path, bool noExt) {
    std::string n = path.substr(path.rfind('/') == std::string::npos ? 0 : path.rfind('/') + 1);
    if (noExt) if (const size_t dot = n.rfind('.'); dot != std::string::npos && dot > 0) n.resize(dot);
    return n;
}
std::string dirName(const std::string& path) { return path.substr(0, path.rfind('/') == std::string::npos ? 0 : path.rfind('/')); }

void drawSelector(App& app);
void applyTheme(App& app, const std::string& wallpaper);

struct WallpaperDestination {
    std::string connector;
    int tile = 0;  // of the collage (0: the wallpaper)
    int fit = -1;  // the whole picture (1), filling the tile (0), or as the tile has it
};
void applyWallpaperDestination(App& app, const std::string& wallpaper, const WallpaperDestination& destination);
struct OnlineEvent { std::string kind, provider, text, id; int gen = 0; bool append = false, apply = false; WallpaperDestination destination{}; };
void onlinePost(OnlineEvent ev);
void aspectsRead() { OnlineEvent ev; ev.kind = "aspects"; onlinePost(ev); }
std::mutex g_onMx;
std::vector<OnlineEvent> g_onEvents;
int g_onlineFd = -1, g_onlineWrite = -1;

std::string captureArgv(const std::vector<std::string>& argv, const std::string& input = "", const std::function<void(const std::string&)>& onLine = {}) {
    int in[2], out[2];
    if (pipe2(in, O_CLOEXEC) != 0) return "";
    if (pipe2(out, O_CLOEXEC) != 0) { close(in[0]); close(in[1]); return ""; }
    const int nul = open("/dev/null", O_WRONLY | O_CLOEXEC);
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, in[0], 0);
    posix_spawn_file_actions_adddup2(&fa, out[1], 1);
    if (nul >= 0) posix_spawn_file_actions_adddup2(&fa, nul, 2);
    posix_spawnattr_t at;
    posix_spawnattr_init(&at);
    sigset_t none, dflt;  // the shell blocks some signals and ignores SIGCHLD: the helper starts clean
    sigemptyset(&none);
    sigemptyset(&dflt);
    sigaddset(&dflt, SIGCHLD);
    posix_spawnattr_setsigmask(&at, &none);
    posix_spawnattr_setsigdefault(&at, &dflt);
    posix_spawnattr_setflags(&at, POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF);
    std::vector<char*> av;
    for (const auto& a : argv) av.push_back(const_cast<char*>(a.c_str()));
    av.push_back(nullptr);
    pid_t pid = 0;
    const int rc = posix_spawnp(&pid, argv[0].c_str(), &fa, &at, av.data(), environ);
    posix_spawn_file_actions_destroy(&fa);
    posix_spawnattr_destroy(&at);
    close(in[0]);
    close(out[1]);
    if (nul >= 0) close(nul);
    std::string result;
    if (rc == 0) {
        for (size_t off = 0; off < input.size();) {
            const ssize_t n = write(in[1], input.data() + off, input.size() - off);
            if (n <= 0) break;
            off += static_cast<size_t>(n);
        }
        close(in[1]);
        char buf[4096];
        ssize_t n;
        size_t seen = 0;
        while ((n = read(out[0], buf, sizeof buf)) > 0) {
            result.append(buf, static_cast<size_t>(n));
            for (size_t nl; onLine && (nl = result.find('\n', seen)) != std::string::npos; seen = nl + 1) onLine(result.substr(seen, nl - seen));
        }
        int st = 0;
        waitpid(pid, &st, 0);  // (fails with ECHILD while SIGCHLD is ignored: nothing to do)
    } else {
        close(in[1]);
    }
    close(out[0]);
    return result;
}

void onlinePost(OnlineEvent ev) {
    {
        std::lock_guard<std::mutex> lk(g_onMx);
        g_onEvents.push_back(std::move(ev));
    }
    if (g_onlineWrite >= 0) { const ssize_t r = write(g_onlineWrite, "x\n", 2); (void)r; }
}
std::string onlineScript() { return assetsDir() + "/../scripts/wallpaper_online.py"; }
std::string onlineThumbDir() {
    const char* c = std::getenv("XDG_CACHE_HOME");
    return (c ? std::string(c) : homeDir() + "/.cache") + "/end4pC/online-thumbs";
}
std::string firstLine(const std::string& t) { return t.substr(0, t.find('\n')); }

void onlineRebuildFiles(Selector& sel) {
    sel.files.clear();
    for (const auto& it : sel.onlineItems) sel.files.push_back(onlineTileKey(sel.onlineProvider, it.id));
}

bool isKpop(const std::string& provider);
std::string trimmed(const std::string& s);
void kpRun(const std::vector<std::string>& args, const std::string& provider, int gen = 0, bool append = false);
void onlineFetch(App& app, int page, bool append) {
    Selector& sel = app.sel;
    if (sel.onlineProvider.empty()) return;
    sel.onlineState = 1;
    sel.onlineError.clear();
    const int gen = ++sel.onlineGen;
    sel.kpProgress.clear();
    sel.kpTypeAt = std::chrono::steady_clock::time_point::max();
    if (isKpop(sel.onlineProvider)) {
        sel.onlineQuery = sel.query;
        kpRun({"search", sel.onlineProvider, sel.query, std::to_string(page)}, sel.onlineProvider, gen, append);
        return;
    }
    const int width = kOnlineResWidths[std::clamp(sel.onlineRes, 0, 2)];
    const std::string provider = sel.onlineProvider, query = append ? sel.onlineQuery : sel.query, dir = onlineThumbDir(), script = onlineScript();
    const std::string sort = provider == "wallhaven" ? sel.onlineSort : "", seed = page > 1 ? sel.onlineSeed : "";
    sel.onlineQuery = query;
    std::thread([=] {
        const std::string out = captureArgv({"python3", "-I", script, "--search", provider, query, std::to_string(page), std::to_string(width), dir, sort, seed});
        onlinePost({"search", provider, out, "", gen, append});
    }).detach();
}

void onlineStart(App& app, const std::string& provider) {
    Selector& sel = app.sel;
    sel.onlineProvider = provider;
    sel.onlineItems.clear();
    sel.files.clear();
    sel.query.clear();
    sel.onlinePage = sel.onlinePages = 0;
    sel.keyPanel = sel.keyReveal = sel.keySaving = false;
    std::fill(sel.keyInput.begin(), sel.keyInput.end(), '\0');
    sel.keyInput.clear();
    sel.keyMsg.clear();
    sel.scrollRow = 0;
    sel.chips.clear();
    sel.kpStatus.clear();
    sel.kpPlaying.clear();
    sel.kpProgress.clear();
    sel.kpTypeAt = std::chrono::steady_clock::time_point::max();
    if (isKpop(provider)) {  // (its last search comes back: "query" in kpEvent)
        sel.onlineState = 1;
        kpRun({"last", provider}, provider, ++sel.onlineGen);
        return;
    }
    onlineFetch(app, 1, false);
}

void onlineSearch(App& app) {
    Selector& sel = app.sel;
    sel.onlineItems.clear();
    sel.files.clear();
    sel.scrollRow = 0;
    sel.onlinePage = sel.onlinePages = 0;
    onlineFetch(app, 1, false);
}

// Typing in Kpopping and YouTube: the old results go, and half a second after the last letter the new search starts (Enter: at once).
void kpTyped(Selector& sel) {
    if (trimmed(sel.query) == trimmed(sel.onlineQuery) && sel.kpTypeAt == std::chrono::steady_clock::time_point::max()) return;
    sel.onlineGen++;  // (whatever still loads is not for this)
    sel.onlineItems.clear();
    sel.files.clear();
    sel.scrollRow = 0;
    sel.onlinePage = sel.onlinePages = 0;
    sel.onlineError.clear();
    sel.kpStatus.clear();
    sel.kpProgress.clear();
    sel.onlineState = 1;
    sel.kpTypeAt = std::chrono::steady_clock::now() + std::chrono::milliseconds(500);
}

// The grid: rows as wide as the window in which every picture is whole, so their heights differ a little.
struct GridRow { int first = 0, count = 0; double y = 0, h = 0; };
struct Grid { std::vector<GridRow> rows; std::vector<Rect> cells; };  // (y from the top of the whole list)
double tileAspect(const Selector& sel, const std::string& key) {
    if (isSetTile(key) || isLayoutTile(key)) return sel.screenAspect;
    if (isFolderTile(key)) return 16.0 / 9;
    std::string file = key;
    if (isOnlineTile(key)) {
        const OnlineItem* item = onlineItemFor(sel, key);
        if (!item) return 16.0 / 9;
        file = item->thumb;
        if (!g_aspect.count(file)) g_aspect[file] = aspectOfFile(file);
    }
    const auto it = g_aspect.find(file);
    return it == g_aspect.end() ? 16.0 / 9 : std::clamp(it->second, 0.56, 3.2);
}
void gridLayout(const std::vector<double>& aspects, double width, Grid& g) {
    g = {};
    double y = 0;
    for (size_t first = 0; first < aspects.size();) {
        double sum = 0;
        size_t n = 0;
        const auto height = [&](double total, size_t count) { return (width - (count - 1.0) * kTileGap) / total; };
        while (first + n < aspects.size() && (n == 0 || height(sum, n) > kRowH)) sum += aspects[first + n++];
        double h = height(sum, n);
        if (h < kRowH && n > 1) {  // one picture less when that is nearer to the height wanted
            const double less = height(sum - aspects[first + n - 1], n - 1);
            if (less - kRowH < kRowH - h) { h = less; n--; }
        }
        h = std::min(h, first + n >= aspects.size() ? kRowH : kRowH * 1.5);  // (the last row is not stretched)
        g.rows.push_back({static_cast<int>(first), static_cast<int>(n), y, h});
        double x = kMainX;
        for (size_t i = first; i < first + n; i++) {
            g.cells.push_back({x, y, aspects[i] * h, h});
            x += aspects[i] * h + kTileGap;
        }
        y += h + kTileGap;
        first += n;
    }
}
const Grid& gridOf(const Selector& sel) {
    static Grid grid;
    static std::vector<std::string> files;
    static int gen = -1;
    static double aspect = 0;
    if (gen == g_aspectGen && aspect == sel.screenAspect && files == sel.files) return grid;
    files = sel.files;
    gen = g_aspectGen;
    aspect = sel.screenAspect;
    std::vector<double> aspects;
    for (const std::string& f : files) aspects.push_back(tileAspect(sel, f));
    gridLayout(aspects, kMainW, grid);
    return grid;
}
int maxScrollRow(const Selector& sel) {
    const auto& rows = gridOf(sel).rows;
    int row = static_cast<int>(rows.size()) - 1;
    while (row > 0 && rows.back().y + rows.back().h - rows[row - 1].y <= kGridH) row--;
    return std::max(0, row);
}
int rowOfTile(const Selector& sel, int idx) {
    const auto& rows = gridOf(sel).rows;
    for (size_t r = 0; r < rows.size(); r++) if (idx < rows[r].first + rows[r].count) return static_cast<int>(r);
    return 0;
}
// Scrolls as little as shows the whole row of a tile.
void showTile(Selector& sel, int idx) {
    const auto& rows = gridOf(sel).rows;
    if (rows.empty()) { sel.scrollRow = 0; return; }
    const int row = rowOfTile(sel, idx);
    sel.scrollRow = std::min(sel.scrollRow, row);
    while (sel.scrollRow < row && rows[row].y + rows[row].h - rows[sel.scrollRow].y > kGridH) sel.scrollRow++;
    sel.scrollRow = std::clamp(sel.scrollRow, 0, maxScrollRow(sel));
}
Rect tileRect(const Selector& sel, int idx) {
    const Grid& g = gridOf(sel);
    if (idx < 0 || idx >= static_cast<int>(g.cells.size())) return {};
    Rect t = g.cells[idx];
    t.y += sel.gridY - g.rows[std::clamp(sel.scrollRow, 0, static_cast<int>(g.rows.size()) - 1)].y;
    return t;
}
// The tiles that can be seen, first and one past the last; the lowest row may be cut.
std::string g_kpWant, g_kpLast;
// (08d_picker_styles.inc)
bool g_pickerGrid = false;  // the next opening is the grid, whatever the style
std::pair<int, int> pickerSeen();
void pickerDraw(App& app);
void pickerFresh();
void pickerClear();
void pickerConfigure(int w, int h);
bool pickerMoving(const App& app);
void pickerMotion(App& app);
void pickerClick(App& app);
void pickerScroll(App& app, int by);
std::pair<int, int> tilesSeen(const Selector& sel) {
    if (sel.full) return pickerSeen();
    const auto& rows = gridOf(sel).rows;
    if (rows.empty()) return {0, 0};
    const size_t top = static_cast<size_t>(std::clamp(sel.scrollRow, 0, static_cast<int>(rows.size()) - 1));
    size_t end = top;
    while (end < rows.size() && rows[end].y - rows[top].y < kGridH - 8) end++;
    return {rows[top].first, rows[end - 1].first + rows[end - 1].count};
}

void onlineMaybeMore(App& app) {
    Selector& sel = app.sel;
    if (sel.onlineProvider.empty() || sel.keyPanel || sel.onlineState != 0 || sel.onlinePage <= 0 || sel.onlinePage >= sel.onlinePages) return;
    if (sel.scrollRow + 4 >= static_cast<int>(gridOf(sel).rows.size())) onlineFetch(app, sel.onlinePage + 1, true);
}

std::string kpSearching(const Selector& sel) {
    if (!isKpop(sel.onlineProvider)) return "Looking for wallpapers…";
    return "Searching " + std::string(sel.onlineProvider == "youtube" ? "YouTube" : "kpopping.com") + "…" + (sel.kpProgress.empty() ? "" : "  (" + sel.kpProgress + " albums)");
}

void onlineSaveKey(App& app) {
    Selector& sel = app.sel;
    if (sel.keyInput.empty() || sel.keySaving || sel.onlineProvider.empty()) return;
    sel.keySaving = true;
    sel.keyMsg.clear();
    std::string key = sel.keyInput;
    const std::string provider = sel.onlineProvider, script = onlineScript();
    std::thread([key, provider, script]() mutable {
        const std::string out = captureArgv({"python3", "-I", script, "--key-set", provider}, key);
        std::fill(key.begin(), key.end(), '\0');
        onlinePost({"key", provider, firstLine(out), "", 0, false});
    }).detach();
}

// A picture of uhdpaper.com that is in one of the folders already, in any resolution: the files keep the names of the site.
std::string uhdSaved(const Selector& sel, const std::string& id) {
    if (id.size() < 8) return "";
    static const std::regex res("-(8k|4k|2k|hd)(?=-)", std::regex::icase);
    const std::string end = id.substr(id.size() - 8), want = std::regex_replace(id, res, "");
    for (const auto& path : sel.allFiles) {
        const std::string name = baseName(path, true);
        if (name.ends_with(end) && std::regex_replace(name, res, "") == want) return path;
    }
    return "";
}

void onlineDownload(App& app, const OnlineItem& it, bool apply, WallpaperDestination destination = {}) {
    Selector& sel = app.sel;
    const std::string tag = sel.onlineProvider + ":" + it.id;
    if (!sel.downloading.insert(tag).second) return;
    sel.onlineError.clear();
    sel.onlineNote.clear();
    const std::string provider = sel.onlineProvider, script = onlineScript(), dest = expandHome(app.cfg.wallpaperDir) + "/" + provider + "_" + it.id;
    // Already downloaded (the script saves it as dest + .png, .webp or .jpg): use that file, do not fetch it again.
    for (const std::string& have : {provider == "uhdpaper" ? uhdSaved(sel, it.id) : dest + ".png", dest + ".webp", dest + ".jpg"}) {
        if (access(have.c_str(), R_OK) != 0) continue;
        sel.downloading.erase(tag);
        if (std::find(sel.allFiles.begin(), sel.allFiles.end(), have) == sel.allFiles.end()) sel.allFiles.insert(sel.allFiles.begin(), have);
        if (apply) applyWallpaperDestination(app, have, destination);
        else sel.onlineNote = "Saved " + baseName(have, false);
        return;
    }
    const OnlineItem item = it;
    std::thread([=] {
        const std::string out = captureArgv({"python3", "-I", script, "--download", provider, item.id, item.full, item.dl, dest});
        onlinePost({"download", provider, firstLine(out), item.id, 0, false, apply, destination});
    }).detach();
}

std::vector<std::string> splitTabs(const std::string& line) {
    std::vector<std::string> v;
    size_t a = 0;
    while (true) {
        const size_t b = line.find('\t', a);
        v.push_back(line.substr(a, b == std::string::npos ? std::string::npos : b - a));
        if (b == std::string::npos) break;
        a = b + 1;
    }
    return v;
}

int maxScrollRow(const Selector& sel);
void kpEvent(App& app, const OnlineEvent& ev);
void translateEvent(App& app, const OnlineEvent& ev);
void findSongEvent(App& app, const OnlineEvent& ev);
void googleEvent(const OnlineEvent& ev);
void onlineDrain(App& app) {
    char junk[64];
    while (g_onlineFd >= 0 && read(g_onlineFd, junk, sizeof junk) > 0) {}
    std::vector<OnlineEvent> evs;
    {
        std::lock_guard<std::mutex> lk(g_onMx);
        evs.swap(g_onEvents);
    }
    Selector& sel = app.sel;
    for (const OnlineEvent& ev : evs) {
        if (ev.kind == "aspects") {
            std::lock_guard<std::mutex> lock(g_aspectMx);
            g_aspect.merge(g_aspectNew);
            g_aspectNew.clear();
            g_aspectGen++;
            if (sel.open()) sel.scrollRow = std::clamp(sel.scrollRow, 0, maxScrollRow(sel));
        } else if (ev.kind == "translate") {
            translateEvent(app, ev);
        } else if (ev.kind == "song") {
            findSongEvent(app, ev);
        } else if (ev.kind == "google") {
            googleEvent(ev);
        } else if (ev.kind == "kpop") {
            kpEvent(app, ev);
        } else if (ev.kind == "download") {
            sel.downloading.erase(ev.provider + ":" + ev.id);
            if (ev.text.empty() || ev.text.rfind("error", 0) == 0) { sel.onlineError = ev.text.empty() ? "The download failed." : ev.text.substr(ev.text.find(' ') == std::string::npos ? 0 : ev.text.find(' ') + 1); }
            else {
                sel.allFiles.insert(sel.allFiles.begin(), ev.text);
                if (ev.provider == "uhdpaper" && ev.provider == sel.onlineProvider)
                    for (auto& it : sel.onlineItems) if (it.id == ev.id) { it.file = ev.text; it.badges = "Saved"; }
                if (ev.apply) applyWallpaperDestination(app, ev.text, ev.destination);
                else sel.onlineNote = "Saved " + baseName(ev.text, false);
            }
        } else if (!sel.open()) {
            continue;
        } else if (ev.kind == "key") {
            if (ev.provider != sel.onlineProvider) continue;
            sel.keySaving = false;
            if (ev.text == "ok") {
                std::fill(sel.keyInput.begin(), sel.keyInput.end(), '\0');
                sel.keyInput.clear();
                sel.keyPanel = false;
                sel.keyMsg.clear();
                onlineFetch(app, 1, false);
            } else {
                sel.keyMsg = ev.text.rfind("error: ", 0) == 0 ? ev.text.substr(7) : "The key could not be saved.";
            }
        } else if (ev.kind == "search") {
            if (ev.gen != sel.onlineGen || ev.provider != sel.onlineProvider) continue;
            const auto lines = [&] {
                std::vector<std::string> l;
                std::istringstream in(ev.text);
                std::string x;
                while (std::getline(in, x)) if (!x.empty()) l.push_back(x);
                return l;
            }();
            sel.onlineState = 0;
            if (lines.empty()) { sel.onlineState = 2; sel.onlineError = "The service did not answer. Is the helper installed (python3)?"; }
            else if (lines[0].rfind("error\t", 0) == 0) {
                const auto f = splitTabs(lines[0]);
                if (f.size() > 1 && f[1] == "1") {
                    sel.keyPanel = true;
                    sel.keyMsg = sel.onlineItems.empty() && !sel.keyInput.empty() ? "" : (f.size() > 2 && f[2].find("rejected") != std::string::npos ? f[2] : "");
                    sel.files.clear();
                } else {
                    sel.onlineState = 2;
                    sel.onlineError = f.size() > 2 ? f[2] : "Something went wrong.";
                }
            } else {
                if (!ev.append) { sel.onlineItems.clear(); sel.scrollRow = 0; }
                for (size_t i = 0; i < lines.size(); i++) {
                    const auto f = splitTabs(lines[i]);
                    if (f.size() >= 1 && f[0] == "pages" && f.size() > 1) {
                        sel.onlinePages = std::atoi(f[1].c_str());
                        if (f.size() > 2 && (!ev.append || !f[2].empty())) sel.onlineSeed = f[2];
                        continue;
                    }
                    if (f.size() < 3) continue;
                    OnlineItem it;
                    it.id = f[0]; it.thumb = f[1]; it.full = f[2];
                    it.dl = f.size() > 3 ? f[3] : "";
                    it.w = f.size() > 4 ? std::atoi(f[4].c_str()) : 0;
                    it.h = f.size() > 5 ? std::atoi(f[5].c_str()) : 0;
                    it.author = f.size() > 6 ? f[6] : "";
                    it.title = f.size() > 7 ? f[7] : "";
                    if (ev.provider == "uhdpaper" && !(it.file = uhdSaved(sel, it.id)).empty()) it.badges = "Saved";
                    sel.onlineItems.push_back(it);
                }
                sel.onlinePage = ev.append ? sel.onlinePage + 1 : 1;
                sel.keyPanel = false;
                onlineRebuildFiles(sel);
            }
        }
    }
    if (sel.open()) drawSelector(app);
}

void rebuildSelectorList(App& app) {
    Selector& sel = app.sel;
    if (sel.full) pickerFresh();
    const std::string key = sel.cat >= 0 && sel.cat < static_cast<int>(sel.cats.size()) ? sel.cats[sel.cat].second : "all";
    if (key.rfind("online:", 0) == 0) { onlineRebuildFiles(sel); sel.focusIdx = 0; sel.hoverTile = -1; return; }
    const std::set<std::string> have(sel.allFiles.begin(), sel.allFiles.end());
    std::vector<std::string> base;
    if (key == "all") { for (const auto& p : sel.allFiles) if (!sel.videoOnly.count(p)) base.push_back(p); }
    else if (key == "videos") { for (const auto& p : sel.allFiles) if (isVideoPath(p) && p.rfind(expandHome(app.cfg.videoDir) + "/", 0) == 0) base.push_back(p); }
    else if (key == "fav") { for (const auto& p : sel.favs) if (have.count(p) || isSetTile(p)) base.push_back(p); }
    else if (key == "recent") { for (const auto& p : sel.recents) if (have.count(p) || isSetTile(p)) base.push_back(p); }
    else if (key == "sets") { for (const auto& p : sel.recents) if (isSetTile(p)) base.push_back(p); }
    else if (key == "layouts") { for (size_t i = 0; i < kCollagePresets.size(); i++) base.push_back("layout:" + std::to_string(i)); }
    else if (key.rfind("dir:", 0) == 0) { const std::string d = key.substr(4); for (const auto& p : sel.allFiles) if (p.rfind(d + "/", 0) == 0) base.push_back(p); }  // (a folder shows what is in the folders under it too)
    sel.files.clear();
    const std::string q = lowerCopy(sel.query);
    if (q.empty() && !sel.full && app.cfg.selectorFolders != "sidebar" && key == "all") {
        const std::string top = key == "all" ? expandHome(app.cfg.wallpaperDir) : key.substr(4);
        const std::string dir = sel.browse.empty() ? top : sel.browse;
        std::vector<std::string> folders;
        for (const std::string& f : wallpaperFolders(dir)) folders.push_back("folder:" + f);
        const std::vector<std::string> pics = listWallpapers(dir);
        if (dir != top) sel.files.push_back("up:" + dirName(dir));
        sel.folderCount.clear();
        for (const std::string& f : folders) {
            const std::string path = folderTilePath(f) + "/";
            int n = 0;
            for (const std::string& p : sel.allFiles) if (p.rfind(path, 0) == 0) n++;
            sel.folderCount[f] = n;
        }
        const bool first = app.cfg.selectorFolders == "first";
        if (first) sel.files.insert(sel.files.end(), folders.begin(), folders.end());
        sel.files.insert(sel.files.end(), pics.begin(), pics.end());
        if (!first) sel.files.insert(sel.files.end(), folders.begin(), folders.end());
        sel.scrollRow = 0;
        sel.focusIdx = 0;
        sel.hoverTile = -1;
        return;
    }
    if (q.empty()) sel.files = base;
    else {  // the words of the name and of its folders
        std::vector<std::string> names;
        const std::string root = expandHome(app.cfg.wallpaperDir) + "/";
        for (const auto& p : base) names.push_back(p.starts_with(root) ? p.substr(root.size()) : isSetTile(p) ? p : baseName(p, false));
        for (const size_t i : wordsearch::find(q, names)) sel.files.push_back(base[i]);
    }
    sel.scrollRow = 0;
    sel.focusIdx = 0;
    sel.hoverTile = -1;
}

// ---- the tree of folders in the sidebar ----------------------------------------------------------------------------------------------------------
std::set<std::string> g_openDirs;  // the unfolded ones: kept until the shell restarts

void readFolderTree(Selector& sel, const std::string& root) {
    sel.dirRoot = root;
    sel.dirKids.clear();
    std::set<std::string> seen;
    for (const std::string& p : sel.allFiles) {
        if (p.rfind(root + "/", 0) != 0) continue;
        for (std::string d = dirName(p); d.size() > root.size() && seen.insert(d).second; d = dirName(d)) sel.dirKids[dirName(d)].push_back(d);
    }
    for (auto& [dir, kids] : sel.dirKids) std::sort(kids.begin(), kids.end(), [](const std::string& a, const std::string& b) { return strcasecmp(a.c_str(), b.c_str()) < 0; });
}
bool isDirCat(const std::string& key) { return key.rfind("dir:", 0) == 0; }
int dirDepth(const Selector& sel, const std::string& key) {
    return static_cast<int>(std::count(key.begin(), key.end(), '/') - std::count(sel.dirRoot.begin(), sel.dirRoot.end(), '/')) - 1;
}
// Puts the folders that can be seen among the categories. A category that was folded away gives its place to the folder it is in.
void layoutFolderRows(App& app) {
    Selector& sel = app.sel;
    const std::string was = sel.cats[std::clamp(sel.cat, 0, static_cast<int>(sel.cats.size()) - 1)].second;
    sel.cats.erase(std::remove_if(sel.cats.begin(), sel.cats.end(), [](const auto& c) { return isDirCat(c.second); }), sel.cats.end());
    std::vector<std::pair<std::string, std::string>> rows;
    std::function<void(const std::string&)> add = [&](const std::string& dir) {
        const auto kids = sel.dirKids.find(dir);
        if (kids == sel.dirKids.end()) return;
        for (const std::string& d : kids->second) {
            rows.push_back({baseName(d, false), "dir:" + d});
            if (g_openDirs.count(d)) add(d);
        }
    };
    add(sel.dirRoot);
    const auto online = std::find_if(sel.cats.begin(), sel.cats.end(), [](const auto& c) { return c.second.rfind("online:", 0) == 0; });
    sel.cats.insert(online, rows.begin(), rows.end());
    for (std::string key = was;; key = dirName(key)) {
        const auto it = std::find_if(sel.cats.begin(), sel.cats.end(), [&](const auto& c) { return c.second == key; });
        if (it == sel.cats.end() && isDirCat(key) && dirDepth(sel, key) > 0) continue;
        const int now = it == sel.cats.end() ? 0 : static_cast<int>(it - sel.cats.begin());
        if (now != sel.cat) { sel.cat = now; sel.navAnim.snap(now); }
        if (key != was) rebuildSelectorList(app);
        break;
    }
}

bool isKpop(const std::string& provider) { return provider == "kpopping" || provider == "youtube"; }
bool kpChipsShown(const Selector& sel) { return isKpop(sel.onlineProvider) || (sel.onlineProvider.empty() && sel.randomPanel); }
std::vector<Rect> kpLayoutChips(const Selector& sel, const Rect& hero);
struct KpButton { std::string verb, icon, tip; Rect rect; };
std::vector<KpButton> kpButtons(const Selector& sel, const OnlineItem& item, const Rect& tile);

struct SelGeom {
    Rect search, hero, light, dark, shuffle, fav, folder, pick, close;
    Rect keyCard, keyInput, keyEye, keySave, keyOpen, change, retry;
    Rect dlgCard, dlgPreview, dlgCancel, dlgOk, targetButton, targetMenu;
    Rect one, several, view, fit, edit;  // one wallpaper or several, the small screen, and the buttons for the chosen tile
    std::vector<Rect> targets;
    std::vector<Rect> nav;
    std::vector<std::pair<double, std::string>> labels;
    std::vector<Rect> sortChips, resChips, kpChips;
    double sortLabelX = 0, resLabelX = 0, chipLabelY = 0, resLabelY = 0;
    double navTop = 84, navBottom = 0, navMax = 0;  // the part of the sidebar that scrolls (the light/dark switch below it never moves)
};
SelGeom selGeom(const Selector& sel) {
    SelGeom g;
    g.search = {double(kMainX), double(kSearchY), double(kMainW - 40 - 10), double(kSearchH)};
    g.close = {double(kMainX + kMainW - 40), double(kSearchY + 2), 40, 40};
    g.hero = {double(kMainX), double(kHeroY), double(kMainW), double(kHeroH)};
    g.one = {g.hero.x + 28, g.hero.y + 26, 76, 28};
    g.several = {g.one.x + g.one.w, g.one.y, 88, 28};
    const double by0 = g.hero.y + g.hero.h - 28 - 46, right = g.hero.x + g.hero.w - 28;
    g.pick = {right - 46, by0, 46, 46};
    Rect left = g.hero;  // (what the small screen leaves)
    if (sel.multi) {
        const double w = std::min(440.0, (g.hero.h - 48) * sel.screenAspect), h = w / sel.screenAspect;
        g.view = {g.pick.x - 16 - w, g.hero.y + (g.hero.h - h) / 2, w, h};
        left.w -= w + 16;
    }
    if (!sel.wallpaperTargets.empty() && !sel.keyPanel) {
        g.targetButton = {g.search.x + g.search.w - 192, g.search.y + 4, 188, 36};
        if (sel.wallpaperMenuOpen) {
            constexpr int rowsPerColumn = 15;
            const int count = static_cast<int>(sel.wallpaperTargets.size());
            const int rows = std::min(count, rowsPerColumn), cols = std::max(1, (count + rowsPerColumn - 1) / rowsPerColumn);
            const double columnW = std::min(252.0, (kMainW - 40.0) / cols);
            const double width = 16 + cols * columnW;
            const double x = g.targetButton.x + g.targetButton.w - width, y = g.targetButton.y + g.targetButton.h + 7;
            const double listY = y + 52;
            g.targetMenu = {x, y, width, listY - y + 34 * rows + 8};
            g.targets.resize(count + 1);
            g.targets[0] = {x + 8, y + 8, width - 16, 36};
            for (int i = 0; i < count; ++i)
                g.targets[i + 1] = {x + 8 + i / rowsPerColumn * columnW, listY + i % rowsPerColumn * 34, columnW, 34};
        }
    }
    const double my = kSelH - 12 - 16 - 46;
    g.light = {24, my, 96, 46};
    g.dark = {120, my, 96, 46};
    const double by = g.hero.y + g.hero.h - 28 - 46;
    g.shuffle = {g.hero.x + 28, by, 156, 46};
    g.fav = {g.shuffle.x + g.shuffle.w + 10, by, 46, 46};
    g.folder = {g.fav.x + 56, by, 46, 46};
    if (sel.multi && sel.onlineProvider.empty() && !sel.randomPanel) { g.fit = {g.folder.x + 56, by, 46, 46}; g.edit = {g.fit.x + 56, by, 46, 46}; }
    g.navBottom = my - 10;
    double y = 92 - sel.navScroll;
    bool seenDir = false, seenOnline = false;
    for (size_t i = 0; i < sel.cats.size(); i++) {
        const std::string& k = sel.cats[i].second;
        if (k.rfind("dir:", 0) == 0 && !seenDir) { seenDir = true; g.labels.push_back({y + 6, "FOLDERS"}); y += 32; }
        if (k.rfind("online:", 0) == 0 && !seenOnline) { seenOnline = true; g.labels.push_back({y + 6, "ONLINE"}); y += 32; }
        const double rowH = isDirCat(k) && dirDepth(sel, k) > 0 ? 34 : 40;
        g.nav.push_back({24, y, 192, rowH});
        y += rowH + (rowH < 40 ? 2 : 4);
    }
    g.navMax = std::max(0.0, y + sel.navScroll - g.navBottom);
    if (kpChipsShown(sel)) {
        g.kpChips = kpLayoutChips(sel, left);
    } else {
        auto chipW = [](const std::string& label) { return 28.0 + 7.4 * label.size(); };
        const double cy = g.hero.y + g.hero.h - 28 - 34;
        g.chipLabelY = cy - 18;
        double x = g.hero.x + 28;
        if (sel.onlineProvider == "wallhaven") {
            g.sortLabelX = x;
            for (const auto& [label, id] : kWallhavenSorts) { g.sortChips.push_back({x, cy, chipW(label), 34}); x += chipW(label) + 6; }
            x += 20;
        }
        const double ry = sel.multi && !g.sortChips.empty() ? cy - 62 : cy;  // (no room for both beside the small screen)
        if (ry != cy) x = g.hero.x + 28;
        g.resLabelX = x;
        g.resLabelY = ry - 18;
        for (int i = 0; i < 3; i++) { g.resChips.push_back({x, ry, chipW(kOnlineResLabels[i]), 34}); x += chipW(kOnlineResLabels[i]) + 6; }
    }
    g.keyCard = {kMainX + (kMainW - 620) / 2.0, double(kHeadY), 620, 428};
    g.keyInput = {g.keyCard.x + 40, g.keyCard.y + 228, g.keyCard.w - 80, 52};
    g.keyEye = {g.keyInput.x + g.keyInput.w - 46, g.keyInput.y + 8, 36, 36};
    g.keySave = {g.keyCard.x + g.keyCard.w / 2 - 164, g.keyCard.y + 318, 160, 46};
    g.keyOpen = {g.keyCard.x + g.keyCard.w / 2 + 4, g.keyCard.y + 318, 160, 46};
    g.dlgCard = {(kSelW - 480) / 2.0, (kSelH - 432) / 2.0, 480, 432};
    g.dlgPreview = {g.dlgCard.x + 40, g.dlgCard.y + 36, 400, 225};
    g.dlgCancel = {g.dlgCard.x + 40, g.dlgCard.y + 358, 190, 46};
    g.dlgOk = {g.dlgCard.x + 250, g.dlgCard.y + 358, 190, 46};
    g.change = {double(kMainX + kMainW - 150), double(kHeadY - 8), 150, 32};
    g.retry = {kMainX + kMainW / 2.0 - 60, double(kGridTop + 56), 120, 40};
    return g;
}

void layoutSelector(App& app) {
    Selector& sel = app.sel;
    sel.chipRects.clear();
    sel.panelH = kSelH;
    sel.gridY = kGridTop;
}

Rect tileDlBtn(const Rect& t, int which) { return {t.x + t.w - 8 - 34 - (which == 0 ? 42.0 : 0.0), t.y + t.h - 8 - 34, 34, 34}; }

constexpr int kOne = 100, kSeveral = 101, kTileFit = 102, kTileEdit = 103, kMiniTile = 110;  // hoverBtn of the banner's buttons and of the tiles of its small screen
constexpr int kKpChip = 200, kKpButton = 300;  // hoverBtn of the chips and of the buttons of a Kpopping / YouTube tile
struct SelHit { int tile = -1, chip = -1, mode = -1, nav = -1, btn = -1; };

SelHit selectorHit(const Selector& sel, double x, double y) {
    SelHit h;
    const SelGeom g = selGeom(sel);
    if (!sel.confirmPath.empty()) {
        if (g.dlgOk.contains(x, y)) h.btn = 15;
        else if (g.dlgCancel.contains(x, y)) h.btn = 14;
        return h;
    }
    if (g.targetButton.w > 0 && g.targetButton.contains(x, y)) { h.btn = 39; return h; }
    if (sel.wallpaperMenuOpen && g.targetMenu.w > 0 && g.targetMenu.contains(x, y)) {
        h.btn = 40;
        for (size_t i = 0; i < g.targets.size(); ++i)
            if (g.targets[i].w > 0 && g.targets[i].contains(x, y)) { h.btn = 41 + static_cast<int>(i); break; }
        return h;
    }
    if (g.one.contains(x, y)) h.btn = kOne;
    else if (g.several.contains(x, y)) h.btn = kSeveral;
    else if (g.fit.contains(x, y)) h.btn = kTileFit;
    else if (g.edit.contains(x, y)) h.btn = kTileEdit;
    else if (sel.multi) for (size_t i = 0; i < sel.miniTiles.size(); i++) if (sel.miniTiles[i].second.contains(x, y)) h.btn = kMiniTile + static_cast<int>(i);
    if (h.btn >= 0) return h;
    if (g.light.contains(x, y)) h.mode = 0;
    else if (g.dark.contains(x, y)) h.mode = 1;
    const bool online = !sel.onlineProvider.empty();
    if (online && sel.keyPanel) {
        if (g.keyEye.contains(x, y)) h.btn = 9;
        else if (g.keySave.contains(x, y)) h.btn = 7;
        else if (g.keyOpen.contains(x, y)) h.btn = 8;
    } else if (kpChipsShown(sel)) {
        for (size_t i = 0; i < g.kpChips.size(); i++) if (sel.chips[i].type != "sep" && g.kpChips[i].contains(x, y)) h.btn = kKpChip + static_cast<int>(i);
        if (h.btn < 0 && sel.onlineState == 2 && sel.files.empty() && g.retry.contains(x, y)) h.btn = 10;
    } else if (online) {
        for (size_t i = 0; i < g.sortChips.size(); i++) if (g.sortChips[i].contains(x, y)) h.btn = 20 + static_cast<int>(i);
        for (size_t i = 0; i < g.resChips.size(); i++) if (g.resChips[i].contains(x, y)) h.btn = 30 + static_cast<int>(i);
        if (h.btn < 0 && providerNeedsKey(sel.onlineProvider) && g.change.contains(x, y)) h.btn = 6;
        else if (h.btn < 0 && sel.onlineState == 2 && sel.files.empty() && g.retry.contains(x, y)) h.btn = 10;
    }
    if (h.btn >= 0) {}
    else if (g.close.contains(x, y)) h.btn = 5;
    else if (g.pick.contains(x, y)) h.btn = 4;
    else if (online || sel.randomPanel) {}
    else if (g.shuffle.contains(x, y)) h.btn = 0;
    else if (g.fav.contains(x, y)) h.btn = 1;
    else if (g.folder.contains(x, y)) h.btn = 2;
    for (size_t i = 0; i < g.nav.size(); i++)
        if (g.nav[i].contains(x, y) && y >= g.navTop && y <= g.navBottom) h.nav = static_cast<int>(i);
    for (size_t i = 0; i < sel.chipRects.size(); i++)
        if (sel.chipRects[i].contains(x, y)) h.chip = static_cast<int>(i);
    if (y >= sel.gridY && y < sel.gridY + kGridH)
        for (auto [idx, end] = tilesSeen(sel); idx < end; idx++) {
            const Rect t = tileRect(sel, idx);
            if (!t.contains(x, y)) continue;
            h.tile = idx;
            if (isFolderTile(sel.files[idx]) || isLayoutTile(sel.files[idx])) {}
            else if (isKpop(sel.onlineProvider)) {
                if (const OnlineItem* item = onlineItemFor(sel, sel.files[idx])) {
                    const auto buttons = kpButtons(sel, *item, t);
                    for (size_t b = 0; b < buttons.size(); b++) if (buttons[b].rect.contains(x, y)) h.btn = kKpButton + static_cast<int>(b);
                }
            } else if (isOnlineTile(sel.files[idx])) {
                if (tileDlBtn(t, 0).contains(x, y)) h.btn = 11;
                else if (tileDlBtn(t, 1).contains(x, y)) h.btn = 12;
            } else if (Rect{t.x + t.w - 38, t.y + 8, 30, 30}.contains(x, y)) h.btn = 3;
            else if (tileDlBtn(t, 1).contains(x, y)) h.btn = 13;
        }
    return h;
}

void refreshWallpaperTargets(App& app) {
    auto& sel = app.sel;
    sel.wallpaperTargets.clear();
    for (const auto& output : app.outputs)
        if (wallpaperTargetAvailable(app, output->connector))
            sel.wallpaperTargets.push_back(output->connector);
    std::sort(sel.wallpaperTargets.begin(), sel.wallpaperTargets.end());
    if (std::find(sel.wallpaperTargets.begin(), sel.wallpaperTargets.end(), sel.wallpaperTarget) == sel.wallpaperTargets.end())
        sel.wallpaperTarget.clear();
    if (sel.wallpaperTargets.empty()) sel.wallpaperMenuOpen = false;
}

void drawPreviewStrip(App& app);
// 08c_picker_sets.inc
void selectorTileSync(App& app);
std::string setKey(const CollageSpec& set);
CollageSpec setOf(const App& app, const std::string& key);
CollageSpec wholeSet(CollageSpec set, const std::string& wallpaper);
CollageSpec layoutSet(const CollageSpec& now, size_t index);
void applySet(App& app, const std::string& connector, const CollageSpec& set);
void applyLayout(App& app, const std::string& connector, size_t index);
void setMulti(App& app, const std::string& connector, bool on);
cairo_surface_t* miniPicture(App& app, const std::string& path, bool& missing);
void paintSet(cairo_t* cr, double w, double h, double screenH, const CollageSpec& set, const std::string& wallpaper, const std::function<cairo_surface_t*(const std::string&)>& picture, const Color& blank);
void drawSelector(App& app) {
    Selector& sel = app.sel;
    if (!sel.open() || !sel.configured) return;
    if (sel.rendering.defer([&app] { drawSelector(app); })) return;
    if (sel.full) { pickerDraw(app); return; }
    if (sel.previewing) { drawPreviewStrip(app); return; }
    const int W = kSelW, H = kSelH;
    hidpi::PopupBuffer frame;
    if (!frame.begin(&sel.rendering, app.cfg.renderOptimizations, app.shm, W, H, sel.scale.factor(), "end4pC-selector")) return;
    cairo_t* cr = mkcr(frame.pixels().surface);

    const bool grown = sel.anim.phase != kPopOpen;
    const double rev = std::max(0.0, sel.anim.reveal);
    if (grown) popGroupBegin(cr);
    cairo_t* const windowCr = cr;
    const bool fromPicture = grown && sel.animPicture;
    if (grown && !sel.animPicture) {
        sel.animPicture = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, W, H);
        cr = mkcr(sel.animPicture);
    }
    if (!grown && sel.animPicture) { cairo_surface_destroy(sel.animPicture); sel.animPicture = nullptr; }
    if (!fromPicture) {
    refreshWallpaperTargets(app);
    selectorTileSync(app);
    const std::string wallpaper = selectorWallpaper(app);
    const SelGeom G = selGeom(sel);
    const CollageSpec set = collageForOutput(app, sel.wallpaperTarget);
    sel.shownNow = wallpaper;
    std::vector<std::string> inUse = {wallpaper};
    if (sel.multi) {
        const CollageSpec whole = wholeSet(set, wallpaperForOutput(app, sel.wallpaperTarget));
        inUse = collageImagePaths(whole);
        inUse.push_back(setKey(whole));
    }
    const Color white{1, 1, 1};

    roundedRect(cr, 0, 0, W, H, kSelRadius);
    setSource(cr, app.color("surface"), app.cfg.barOpacity / 100.0);
    cairo_fill(cr);
    roundedRect(cr, 0.5, 0.5, W - 1, H - 1, kSelRadius);
    setSource(cr, app.color("outline_variant"), 0.5);
    cairo_set_line_width(cr, 1);
    cairo_stroke(cr);

    PangoLayout* layout = pango_cairo_create_layout(cr);
    auto text = [&](const std::string& t, const char* fontName, double x, double y, const Color& c, double a = 1.0, double maxW = -1) {
        PangoFontDescription* fdesc = pango_font_description_from_string(fontName);
        pango_layout_set_font_description(layout, fdesc);
        pango_layout_set_width(layout, maxW > 0 ? static_cast<int>(maxW * PANGO_SCALE) : -1);
        pango_layout_set_ellipsize(layout, maxW > 0 ? PANGO_ELLIPSIZE_END : PANGO_ELLIPSIZE_NONE);
        pango_layout_set_text(layout, t.c_str(), -1);
        int w = 0, h = 0;
        pango_layout_get_pixel_size(layout, &w, &h);
        setSource(cr, c, a);
        cairo_move_to(cr, x, y);
        pango_cairo_show_layout(cr, layout);
        pango_font_description_free(fdesc);
        return w;
    };
    auto textW = [&](const std::string& t, const char* fontName) {
        PangoFontDescription* fdesc = pango_font_description_from_string(fontName);
        pango_layout_set_font_description(layout, fdesc);
        pango_layout_set_width(layout, -1);
        pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_NONE);
        pango_layout_set_text(layout, t.c_str(), -1);
        int w = 0, h = 0;
        pango_layout_get_pixel_size(layout, &w, &h);
        pango_font_description_free(fdesc);
        return std::pair<int, int>(w, h);
    };
    auto cover = [&](cairo_surface_t* img, double x, double y, double w, double h) {
        const double iw = cairo_image_surface_get_width(img), ih = cairo_image_surface_get_height(img), sc = std::max(w / iw, h / ih);
        cairo_save(cr);
        cairo_rectangle(cr, x, y, w, h);
        cairo_clip(cr);
        cairo_translate(cr, x + (w - iw * sc) / 2, y + (h - ih * sc) / 2);
        cairo_scale(cr, sc, sc);
        cairo_set_source_surface(cr, img, 0, 0);
        cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_GOOD);
        cairo_paint(cr);
        cairo_restore(cr);
    };

    roundedRect(cr, 12, 12, 216, H - 24, 24);
    setSource(cr, app.color("surface_container"), 0.7);
    cairo_fill(cr);
    constexpr double kShapeBox = 44;
    shapePath(cr, app.cfg.selectorShape, 28, 26, kShapeBox);
    setSource(cr, app.color("secondary_container"));
    cairo_fill(cr);
    drawIcon(cr, "gallery", 28 + (kShapeBox - 24) / 2.0, 26 + (kShapeBox - 24) / 2.0, 24, app.color("on_secondary_container"));
    text("Wallpapers", kSelTitleFont, 84, 27, app.color("on_surface"));
    text(std::to_string(sel.allFiles.size()) + " images", kSelSmallFont, 84, 50, app.color("on_surface_variant"));
    cairo_save(cr);
    cairo_rectangle(cr, 0, G.navTop, kMainX - 12, G.navBottom - G.navTop);
    cairo_clip(cr);
    for (const auto& [ly, lt] : G.labels) text(lt, "Sans Bold 8", 38, ly, app.color("on_surface_variant"), 0.8);
    const bool navSliding = sel.navAnim.moving() && !G.nav.empty();
    if (navSliding) {
        const double pos = sel.navAnim.drawPos(static_cast<int>(G.nav.size()), 40, 0);
        const size_t i0 = static_cast<size_t>(std::clamp(static_cast<int>(std::floor(pos)), 0, static_cast<int>(G.nav.size()) - 1));
        const size_t i1 = std::min(i0 + 1, G.nav.size() - 1);
        const double f = std::clamp(pos - static_cast<double>(i0), 0.0, 1.0);
        roundedRect(cr, G.nav[i0].x, G.nav[i0].y + (G.nav[i1].y - G.nav[i0].y) * f, G.nav[i0].w, G.nav[i0].h, 20);
        setSource(cr, app.color("secondary_container"));
        cairo_fill(cr);
    }
    std::vector<std::string> picked;  // (the folders Shuffle picks from, while they are being chosen)
    if (sel.randomPanel) for (const KpChip& c : sel.chips) if (c.on && isDirCat(c.type) && c.type.size() > 4) picked.push_back(c.type);
    for (size_t i = 0; i < G.nav.size(); i++) {
        const Rect& r = G.nav[i];
        const bool on = navSliding ? std::fabs(sel.navAnim.pos - static_cast<double>(i)) < 0.5 : static_cast<int>(i) == sel.cat;
        const std::string& kind = sel.cats[i].second;
        if (on && !navSliding) {
            roundedRect(cr, r.x, r.y, r.w, r.h, 20);
            setSource(cr, app.color("secondary_container"));
            cairo_fill(cr);
        } else if (!on && sel.hoverNav == static_cast<int>(i)) {
            roundedRect(cr, r.x, r.y, r.w, r.h, 20);
            setSource(cr, app.color("on_surface"), 0.08);
            cairo_fill(cr);
        }
        const Color ink = app.color(on ? "on_secondary_container" : "on_surface_variant");
        const char* ic = kind == "all" ? "gallery" : kind == "fav" ? "star" : kind == "recent" ? "history" : kind == "sets" ? "layers" : kind == "layouts" ? "widget" : kind.rfind("online:", 0) == 0 ? "global" : "folder";
        const bool dir = isDirCat(kind), kids = dir && sel.dirKids.count(kind.substr(4));
        const int depth = dir ? dirDepth(sel, kind) : 0;
        const double iy = r.y + (r.h - 20) / 2, in = 16 * std::min(depth, 5), tx = depth ? 40 + in : 46;
        for (int d = 0; d < std::min(depth, 5); d++) {  // (a line down from every folder it is in)
            cairo_rectangle(cr, r.x + 23.5 + 16 * d, r.y - 2, 1, r.h + 4);
            setSource(cr, app.color("outline"), 0.55);
            cairo_fill(cr);
        }
        if (dir && sel.randomPanel) {
            const bool ticked = std::find(picked.begin(), picked.end(), kind) != picked.end();
            const bool some = std::any_of(picked.begin(), picked.end(), [&](const std::string& p) { return p.rfind(kind + "/", 0) == 0; });
            if (ticked || some) drawIcon(cr, ticked ? "check-circle" : "minus-circle", r.x + 14 + in, iy + (depth ? 1 : 0), depth ? 18 : 20, app.color("primary"), ticked);
            else {
                cairo_new_path(cr);
                cairo_arc(cr, r.x + (depth ? 23 : 24) + in, iy + 10, depth ? 7 : 8, 0, 2 * M_PI);
                setSource(cr, ink, 0.6);
                cairo_set_line_width(cr, 1.5);
                cairo_stroke(cr);
            }
        } else drawIcon(cr, ic, r.x + 14 + in, iy + (depth ? 2 : 0), depth ? 16 : 20, ink, on);
        if (kids) drawIcon(cr, g_openDirs.count(kind.substr(4)) ? "alt-arrow-down" : "alt-arrow-right", r.x + r.w - 28, r.y + (r.h - 16) / 2, 16, ink);
        text(sel.cats[i].first, "Sans 10", r.x + tx, r.y + (r.h - 18) / 2, app.color(on ? "on_secondary_container" : "on_surface"), 1.0, r.w - tx - (kids ? 28 : 8));
    }
    if (G.navMax > 0) {  // a thin bar says the list goes on
        const double trackH = G.navBottom - G.navTop, thumbH = std::max(24.0, trackH * trackH / (trackH + G.navMax));
        roundedRect(cr, kMainX - 20, G.navTop + (trackH - thumbH) * sel.navScroll / G.navMax, 3, thumbH, 1.5);
        setSource(cr, app.color("outline"), 0.5);
        cairo_fill(cr);
    }
    cairo_restore(cr);

    roundedRect(cr, G.search.x, G.search.y, G.search.w, G.search.h, 22);
    setSource(cr, app.color("surface_container_high"));
    cairo_fill(cr);
    drawIcon(cr, "magnifer", G.search.x + 16, G.search.y + 13, 18, app.color("on_surface_variant"));
    if (sel.query.empty()) {
        text(sel.onlineProvider.empty() ? "Search wallpapers by name…" : "Search " + providerLabel(sel.onlineProvider) + (isKpop(sel.onlineProvider) ? "…" : "… and press Enter"), "Sans 10", G.search.x + 46, G.search.y + 13, app.color("on_surface_variant"), 0.8);
    } else {
        textsel::Field qf(sel.query, sel.qCur, sel.qAnc);
        const double tx0 = G.search.x + 46, maxW = G.search.w - (G.targetButton.w > 0 ? 160 + G.targetButton.w : 160);
        const auto xAt = [&](size_t i) { return std::min(maxW, static_cast<double>(textW(sel.query.substr(0, i), "Sans 10").first)); };
        if (qf.hasSel()) {
            const double x0 = xAt(qf.lo()), x1 = xAt(qf.hi());
            roundedRect(cr, tx0 + x0 - 1, G.search.y + 8, x1 - x0 + 2, G.search.h - 16, 7);
            setSource(cr, app.color("primary"), 0.35);
            cairo_fill(cr);
        }
        text(sel.query, "Sans 10", tx0, G.search.y + 13, app.color("on_surface"), 1.0, maxW);
        setSource(cr, app.color("primary"));
        cairo_rectangle(cr, tx0 + 1 + xAt(qf.caret), G.search.y + 11, 1.5, 22);
        cairo_fill(cr);
    }
    {
        const std::string cnt = sel.onlineProvider.empty() || sel.onlineState != 1 ? std::to_string(sel.files.size() - std::count_if(sel.files.begin(), sel.files.end(), isFolderTile)) + (sel.files.size() - std::count_if(sel.files.begin(), sel.files.end(), isFolderTile) == 1 ? " result" : " results") : "Loading…";
        const auto [cw, ch] = textW(cnt, kSelSmallFont);
        text(cnt, kSelSmallFont, (G.targetButton.w > 0 ? G.targetButton.x : G.search.x + G.search.w) - 18 - cw, G.search.y + (G.search.h - ch) / 2.0, app.color("on_surface_variant"));
    }

    {
        const Rect& h = G.hero;
        const bool hasOverrides = defaultPreviewHasOverrides(app);
        // The layers (base, picture, shade) go into a group and the rounded shape cuts it once: clipping every layer to the curve
        // blended each one separately at the edge pixels, and the unshaded picture showed through as a fringe of light dots.
        cairo_save(cr);
        cairo_rectangle(cr, h.x, h.y, h.w, h.h);
        cairo_clip(cr);
        cairo_push_group(cr);
        setSource(cr, app.color("surface_container_highest"));
        cairo_paint(cr);
        cairo_surface_t* big = heroFor(app);
        if (hasOverrides || sel.multi) big = blurredSelectorHero(sel, big);
        else if (!big) {
            const auto it = sel.thumbs.find(wallpaper);
            big = it != sel.thumbs.end() ? it->second : nullptr;
        }
        if (big) cover(big, h.x, h.y, h.w, h.h);
        cairo_pattern_t* shade = cairo_pattern_create_linear(h.x, 0, h.x + h.w * 0.7, 0);
        cairo_pattern_add_color_stop_rgba(shade, 0, 0, 0, 0, 0.78);
        cairo_pattern_add_color_stop_rgba(shade, 0.55, 0, 0, 0, 0.38);
        cairo_pattern_add_color_stop_rgba(shade, 1, 0, 0, 0, 0.0);
        cairo_set_source(cr, shade);
        cairo_paint(cr);
        cairo_pattern_destroy(shade);
        cairo_pop_group_to_source(cr);
        roundedRect(cr, h.x, h.y, h.w, h.h, 28);
        cairo_fill(cr);
        cairo_restore(cr);

        const double tx = h.x + 28;
        const bool ytUp = sel.onlineProvider == "youtube" && !sel.kpPlaying.empty();
        const double textR = sel.multi ? G.view.x - 20 : h.x + h.w - 28;
        for (const auto& [r, label, id, on] : {std::tuple{G.one, "Single", kOne, !sel.multi}, std::tuple{G.several, "Multiple", kSeveral, sel.multi}}) {
            if (id == kOne) { roundedRect(cr, r.x, r.y, G.several.x + G.several.w - r.x, r.h, 14); setSource(cr, white, 0.16); cairo_fill(cr); }
            if (on || sel.hoverBtn == id) { roundedRect(cr, r.x, r.y, r.w, r.h, 14); if (on) setSource(cr, app.color("primary")); else setSource(cr, white, 0.14); cairo_fill(cr); }
            const auto [lw, lh] = textW(label, "Sans Bold 9");
            text(label, "Sans Bold 9", r.x + (r.w - lw) / 2.0, r.y + (r.h - lh) / 2.0, on ? app.color("on_primary") : white);
        }
        std::string badge = ytUp ? "Playing now" : hasOverrides ? "Default wallpaper" : "Now using";
        if (sel.multi) {
            const auto tiles = collageTiles(withBarInsets(set, *app.bars.front(), app), 1600, 900);
            const auto at = std::find_if(tiles.begin(), tiles.end(), [&](const CollageTile& t) { return t.id == sel.tile; });
            badge = "Tile " + std::to_string(at - tiles.begin() + 1) + " of " + std::to_string(tiles.size()) + (at != tiles.end() && at->random ? "  ·  random" : "");
        }
        const double badgeX = G.several.x + G.several.w + 14;
        cairo_arc(cr, badgeX + 4, h.y + 40, 4, 0, 2 * M_PI);
        setSource(cr, app.color("primary"));
        cairo_fill(cr);
        text(badge, "Sans Bold 9", badgeX + 16, h.y + 32, white, 0.95);
        double chipsTop = h.y + h.h;  // (many chips push the name away)
        if (kpChipsShown(sel)) for (const Rect& c : G.kpChips) if (c.w > 0) chipsTop = std::min(chipsTop, c.y);
        const std::string title = ytUp ? sel.kpPlaying : wallpaper.empty() ? "No wallpaper" : baseName(wallpaper, true);
        if (chipsTop > h.y + 106) text(title, sel.multi ? "Sans Bold 20" : "Sans Bold 26", tx, h.y + 72, white, 1.0, textR - tx);
        std::string detail;
        if (sel.heroW > 0) detail = std::to_string(sel.heroW) + " × " + std::to_string(sel.heroH);
        else if (!wallpaper.empty() && access(wallpaper.c_str(), R_OK) != 0) detail = "The file was moved or deleted: choose another picture.";
        if (kpChipsShown(sel)) detail = sel.onlineProvider.empty() ? sel.kpStatus + (sel.dirKids.empty() || sel.kpStatus.empty() ? "" : "  ·  Tick folders on the left") : ytUp ? "YouTube" : detail;
        else if (!wallpaper.empty()) detail += (detail.empty() ? "" : "  ·  ") + baseName(dirName(wallpaper), false);
        if (chipsTop > h.y + 130) text(detail, "Sans 10", tx, h.y + 112, white, 0.78, textR - tx);
        if (sel.multi && sel.onlineProvider.empty() && !sel.randomPanel && !hasOverrides) text("Click a tile on the small screen, then its picture below.", "Sans 10", tx, h.y + 140, white, 0.9, textR - tx);
        if (sel.multi) {  // the small screen: what is on the desktop, tile by tile
            const Rect& v = G.view;
            const double screenH = 1080, k = v.h / screenH;
            const CollageSpec shown = withBarInsets(set, *app.bars.front(), app);
            bool missing = false;
            cairo_save(cr);
            roundedRect(cr, v.x, v.y, v.w, v.h, 14);
            cairo_clip(cr);
            cairo_translate(cr, v.x, v.y);
            paintSet(cr, v.w, v.h, screenH, shown, wallpaperForOutput(app, sel.wallpaperTarget), [&](const std::string& p) { return miniPicture(app, p, missing); }, app.color("surface_container_highest"));
            cairo_restore(cr);
            roundedRect(cr, v.x + 0.5, v.y + 0.5, v.w - 1, v.h - 1, 14);
            setSource(cr, white, 0.3);
            cairo_set_line_width(cr, 1);
            cairo_stroke(cr);
            sel.miniTiles.clear();
            for (const CollageTile& t : collageTiles(shown, static_cast<int>(std::ceil(v.w / k)), static_cast<int>(screenH))) {
                const Rect r{v.x + t.rect.x * k, v.y + t.rect.y * k, t.rect.w * k, t.rect.h * k};
                const bool chosen = t.id == sel.tile, hot = sel.hoverBtn == kMiniTile + static_cast<int>(sel.miniTiles.size());
                sel.miniTiles.push_back({t.id, r});
                if (!chosen && !hot) continue;
                collageRoundRectPath(cr, {r.x, r.y, r.w, r.h}, std::min({set.radius * k + 1, r.w / 2, r.h / 2}));
                if (chosen) setSource(cr, app.color("primary")); else setSource(cr, white, 0.7);
                cairo_set_line_width(cr, chosen ? 3.5 : 2);
                cairo_stroke(cr);
            }
        }
        if (hasOverrides && !kpChipsShown(sel)) {
            text("Some connected monitors use their own wallpaper.", "Sans Bold 11", tx, h.y + 145, white, 1, h.w - 56);
            text("Changing the default keeps those assignments.", "Sans 10", tx, h.y + 168, white, 0.9, h.w - 56);
        }

        if (!sel.onlineProvider.empty() || sel.randomPanel) {
            auto chip = [&](const Rect& r, const std::string& label, bool on, bool hot) {
                roundedRect(cr, r.x, r.y, r.w, r.h, r.h / 2);
                if (on) setSource(cr, app.color("primary"));
                else setSource(cr, Color{0, 0, 0}, hot ? 0.62 : 0.42);
                cairo_fill(cr);
                if (!on) {
                    roundedRect(cr, r.x + 0.5, r.y + 0.5, r.w - 1, r.h - 1, (r.h - 1) / 2);
                    setSource(cr, white, hot ? 0.30 : 0.14);
                    cairo_set_line_width(cr, 1);
                    cairo_stroke(cr);
                }
                const char* font = r.h < 30 ? "Sans Bold 9" : "Sans Bold 10";
                const auto [lw, lh] = textW(label, font);
                text(label, font, r.x + std::max(10.0, (r.w - lw) / 2.0), r.y + (r.h - lh) / 2.0, on ? app.color("on_primary") : white, 1.0, r.w - 18);
            };
            if (kpChipsShown(sel)) {
                for (size_t i = 0; i < G.kpChips.size(); i++)
                    if (G.kpChips[i].w > 0 && sel.chips[i].type != "sep") chip(G.kpChips[i], sel.chips[i].label, sel.chips[i].on, sel.hoverBtn == kKpChip + static_cast<int>(i));
            } else if (!sel.keyPanel) {
                if (!G.sortChips.empty()) text("ORDER", "Sans Bold 8", G.sortLabelX + 4, G.chipLabelY, white, 0.75);
                for (size_t i = 0; i < G.sortChips.size(); i++) chip(G.sortChips[i], kWallhavenSorts[i].first, kWallhavenSorts[i].second == sel.onlineSort, sel.hoverBtn == 20 + static_cast<int>(i));
                text("SIZE", "Sans Bold 8", G.resLabelX + 4, G.resLabelY, white, 0.75);
                for (int i = 0; i < 3; i++) chip(G.resChips[i], kOnlineResLabels[i], i == sel.onlineRes, sel.hoverBtn == 30 + i);
            }
        } else {
        const bool shuffleHot = sel.hoverBtn == 0;
        roundedRect(cr, G.shuffle.x, G.shuffle.y, G.shuffle.w, G.shuffle.h, 23);
        setSource(cr, app.color(shuffleHot ? "primary_fixed_dim" : "primary"));
        cairo_fill(cr);
        drawIcon(cr, "shuffle", G.shuffle.x + 22, G.shuffle.y + 13, 20, app.color("on_primary"), true);
        text("Shuffle", "Sans Bold 11", G.shuffle.x + 54, G.shuffle.y + 13, app.color("on_primary"));
        const bool isFav = !wallpaper.empty() && isFavourite(sel, wallpaper);
        bool whole = false;
        for (const CollageTile& t : collageTiles(set, 100, 100)) if (t.id == sel.tile) whole = t.fit;
        for (const auto& [r, id, icon, on] : {std::tuple{G.fav, 1, "star", isFav}, std::tuple{G.folder, 2, "folder_open", false}, std::tuple{G.fit, kTileFit, "minimize-square-minimalistic", whole}, std::tuple{G.edit, kTileEdit, "gallery-edit", false}}) {
            if (r.w <= 0) continue;
            cairo_arc(cr, r.x + r.w / 2, r.y + r.h / 2, r.w / 2, 0, 2 * M_PI);
            setSource(cr, white, sel.hoverBtn == id ? 0.30 : 0.18);
            cairo_fill(cr);
            drawIcon(cr, icon, r.x + 13, r.y + 13, 20, on ? app.color("primary") : white, on);
        }
        }

        cairo_arc(cr, G.pick.x + G.pick.w / 2, G.pick.y + G.pick.h / 2, G.pick.w / 2, 0, 2 * M_PI);
        setSource(cr, Color{0, 0, 0}, sel.hoverBtn == 4 ? 0.62 : 0.42);
        cairo_fill(cr);
        cairo_arc(cr, G.pick.x + G.pick.w / 2, G.pick.y + G.pick.h / 2, G.pick.w / 2 - 0.5, 0, 2 * M_PI);
        setSource(cr, white, sel.hoverBtn == 4 ? 0.30 : 0.14);
        cairo_set_line_width(cr, 1);
        cairo_stroke(cr);
        drawIcon(cr, "pipette", G.pick.x + (G.pick.w - 22) / 2.0, G.pick.y + (G.pick.h - 22) / 2.0, 22, white);
    }

    {
        const bool hot = sel.hoverBtn == 5;
        const Color base = app.color("surface_container_highest"), err = app.color("error");
        cairo_new_sub_path(cr);
        cairo_arc(cr, G.close.x + G.close.w / 2, G.close.y + G.close.h / 2, G.close.w / 2, 0, 2 * M_PI);
        setSource(cr, hot ? Color{err.r * 0.3 + base.r * 0.7, err.g * 0.3 + base.g * 0.7, err.b * 0.3 + base.b * 0.7} : base);
        cairo_fill(cr);
        drawIcon(cr, "close-circle", G.close.x + 9, G.close.y + 9, 22, hot ? err : app.color("on_surface_variant"));
    }

    {
        roundedRect(cr, G.light.x, G.light.y, G.light.w * 2, G.light.h, 23);
        setSource(cr, app.color("surface_container_high"));
        cairo_fill(cr);
        const double hx = G.light.x + (G.dark.x - G.light.x) * sel.modeT;
        roundedRect(cr, hx + 4, G.light.y + 4, G.light.w - 8, G.light.h - 8, 19);
        setSource(cr, app.color("primary"));
        cairo_fill(cr);
        for (int m = 0; m < 2; m++) {
            const Rect& r = m == 0 ? G.light : G.dark;
            const double closeness = m == 0 ? 1 - sel.modeT : sel.modeT;
            if (sel.hoverMode == m && closeness < 0.5) {
                roundedRect(cr, r.x + 4, r.y + 4, r.w - 8, r.h - 8, 19);
                setSource(cr, app.color("on_surface"), 0.08);
                cairo_fill(cr);
            }
            const Color on = app.color("on_primary"), off = app.color("on_surface_variant");
            const Color ink{off.r + (on.r - off.r) * closeness, off.g + (on.g - off.g) * closeness, off.b + (on.b - off.b) * closeness};
            const std::string label = m == 0 ? "Light" : "Dark";
            const auto [lw, lh] = textW(label, "Sans Bold 10");
            const double cx = r.x + (r.w - (20 + 8 + lw)) / 2.0;
            drawIcon(cr, m == 0 ? "light_mode" : "dark_mode", cx, r.y + (r.h - 20) / 2.0, 20, ink, closeness > 0.5);
            text(label, "Sans Bold 10", cx + 28, r.y + (r.h - lh) / 2.0, ink);
        }
    }

    const bool onlineList = !sel.onlineProvider.empty();
    {
        const std::string& kind = sel.cats[std::clamp(sel.cat, 0, static_cast<int>(sel.cats.size()) - 1)].second;
        const std::string name = kind == "all" ? "All wallpapers" : kind == "fav" ? "Favorites" : kind == "recent" ? "Recently used" : kind == "sets" ? "Sets of wallpapers used before" : kind == "layouts" ? "Layouts for multiple wallpapers" : sel.cats[sel.cat].first;
        const std::string shown = sel.browse.empty() ? name : baseName(sel.browse, false);
        const int nameW = text(shown, "Sans Bold 13", kMainX + 4, kHeadY + 2, app.color("on_surface"));
        if (isKpop(sel.onlineProvider) && sel.hoverTile >= 0 && sel.hoverTile < static_cast<int>(sel.files.size()))  // (the tile has no room for a whole title)
            if (const OnlineItem* item = onlineItemFor(sel, sel.files[sel.hoverTile])) text(item->title, "Sans 10", kMainX + 20 + nameW, kHeadY + 5, app.color("on_surface_variant"), 1.0, kMainW - nameW - 40);
        if (onlineList && providerNeedsKey(sel.onlineProvider) && !sel.keyPanel) {
            roundedRect(cr, G.change.x, G.change.y, G.change.w, G.change.h, 16);
            setSource(cr, app.color("surface_container_high"));
            cairo_fill(cr);
            if (sel.hoverBtn == 6) { roundedRect(cr, G.change.x, G.change.y, G.change.w, G.change.h, 16); setSource(cr, app.color("on_surface"), 0.08); cairo_fill(cr); }
            drawIcon(cr, "key", G.change.x + 14, G.change.y + 6, 20, app.color("on_surface_variant"));
            text("Change API key", "Sans Bold 9", G.change.x + 42, G.change.y + 8, app.color("on_surface_variant"));
        }
        {
            const bool isErr = !sel.onlineError.empty() && !sel.files.empty();
            const std::string msg = isErr ? sel.onlineError : sel.onlineNote;
            if (msg != sel.msgShown) { sel.msgShown = msg; sel.msgAt = std::chrono::steady_clock::now(); }
            const double age = std::chrono::duration<double>(std::chrono::steady_clock::now() - sel.msgAt).count();
            if (!msg.empty() && age >= 4.0) { sel.onlineNote.clear(); if (isErr) sel.onlineError.clear(); sel.msgShown.clear(); }
            else if (!msg.empty()) {
                const double alpha = std::clamp((4.0 - age) / 0.5, 0.0, 1.0);
                const double right = onlineList && providerNeedsKey(sel.onlineProvider) && !sel.keyPanel ? G.change.x - 12 : kMainX + kMainW - 4;
                const auto [mw, mh] = textW(msg, "Sans 10");
                const double bw = std::min<double>(mw + 28, right - kMainX - 200), bx = right - bw, by = kHeadY - 8;
                roundedRect(cr, bx, by, bw, 32, 16);
                setSource(cr, isErr ? app.color("error_container") : app.color("secondary_container"), alpha);
                cairo_fill(cr);
                text(msg, "Sans 10", bx + 14, by + (32 - mh) / 2.0, isErr ? app.color("on_error_container") : app.color("on_secondary_container"), alpha, bw - 28);
            }
        }
    }
    if (onlineList && sel.keyPanel) {
        const Rect& c = G.keyCard;
        roundedRect(cr, c.x, c.y, c.w, c.h, 28);
        setSource(cr, app.color("surface_container"));
        cairo_fill(cr);
        cairo_arc(cr, c.x + c.w / 2, c.y + 46, 28, 0, 2 * M_PI);
        setSource(cr, app.color("secondary_container"));
        cairo_fill(cr);
        drawIcon(cr, "key", c.x + c.w / 2 - 14, c.y + 32, 28, app.color("on_secondary_container"), true);
        const std::string pname = providerLabel(sel.onlineProvider);
        {
            const std::string title = pname + " needs an API key";
            const auto [tw, th] = textW(title, "Sans Bold 16");
            text(title, "Sans Bold 16", c.x + (c.w - tw) / 2.0, c.y + 88, app.color("on_surface"));
            (void)th;
        }
        const bool unsplash = sel.onlineProvider == "unsplash";
        const std::string steps = unsplash
            ? "1.  Open unsplash.com/developers and sign in.\n2.  Create a new application and accept the terms.\n3.  Copy the Access Key and paste it below."
            : "1.  Open pexels.com/api and sign in.\n2.  Ask for a free API key.\n3.  Copy it and paste it below.";
        {
            std::istringstream lines(steps);
            std::string ln;
            for (int i = 0; std::getline(lines, ln); i++) text(ln, "Sans 10", c.x + 56, c.y + 128 + i * 25, app.color("on_surface_variant"), 1.0, c.w - 112);
        }
        const Rect& in = G.keyInput;
        roundedRect(cr, in.x, in.y, in.w, in.h, 26);
        setSource(cr, app.color("surface_container_highest"));
        cairo_fill(cr);
        roundedRect(cr, in.x + 1, in.y + 1, in.w - 2, in.h - 2, 25);
        setSource(cr, app.color(sel.keyMsg.empty() ? "primary" : "error"), 0.9);
        cairo_set_line_width(cr, 2);
        cairo_stroke(cr);
        drawIcon(cr, "lock", in.x + 18, in.y + 15, 22, app.color("on_surface_variant"));
        if (sel.keyInput.empty()) {
            text("Paste your key here", "Sans 11", in.x + 52, in.y + 15, app.color("on_surface_variant"), 0.8);
        } else {
            std::string shown;
            if (sel.keyReveal) shown = sel.keyInput;
            else for (size_t i = 0; i < sel.keyInput.size(); i++) shown += "•";
            const int tw = text(shown, "Sans 11", in.x + 52, in.y + 15, app.color("on_surface"), 1.0, in.w - 52 - 60);
            setSource(cr, app.color("primary"));
            cairo_rectangle(cr, in.x + 53 + tw, in.y + 13, 1.5, 26);
            cairo_fill(cr);
        }
        if (sel.hoverBtn == 9) {
            cairo_arc(cr, G.keyEye.x + 18, G.keyEye.y + 18, 18, 0, 2 * M_PI);
            setSource(cr, app.color("on_surface"), 0.10);
            cairo_fill(cr);
        }
        drawIcon(cr, sel.keyReveal ? "eye-closed" : "eye", G.keyEye.x + 8, G.keyEye.y + 8, 20, app.color("on_surface_variant"));
        if (!sel.keyMsg.empty()) text(sel.keyMsg, "Sans 10", in.x + 18, in.y + in.h + 8, app.color("error"), 1.0, in.w - 36);
        const bool canSave = !sel.keyInput.empty() && !sel.keySaving;
        roundedRect(cr, G.keySave.x, G.keySave.y, G.keySave.w, G.keySave.h, 23);
        if (canSave) setSource(cr, app.color(sel.hoverBtn == 7 ? "primary_fixed_dim" : "primary"));
        else setSource(cr, app.color("on_surface"), 0.12);
        cairo_fill(cr);
        {
            const std::string lab = sel.keySaving ? "Saving…" : "Save key";
            const auto [lw, lh] = textW(lab, "Sans Bold 11");
            text(lab, "Sans Bold 11", G.keySave.x + (G.keySave.w - lw) / 2.0, G.keySave.y + (G.keySave.h - lh) / 2.0, canSave ? app.color("on_primary") : app.color("on_surface"), canSave ? 1.0 : 0.38);
        }
        roundedRect(cr, G.keyOpen.x, G.keyOpen.y, G.keyOpen.w, G.keyOpen.h, 23);
        setSource(cr, app.color("secondary_container"), sel.hoverBtn == 8 ? 1.0 : 0.7);
        cairo_fill(cr);
        {
            const auto [lw, lh] = textW("Open the site", "Sans Bold 11");
            text("Open the site", "Sans Bold 11", G.keyOpen.x + (G.keyOpen.w - lw) / 2.0, G.keyOpen.y + (G.keyOpen.h - lh) / 2.0, app.color("on_secondary_container"));
        }
        {
            const std::string note = "Saved in your system keyring (GNOME Keyring, KWallet…), never in a file.";
            const auto [nw, nh] = textW(note, "Sans 9");
            const double nx = c.x + (c.w - (nw + 24)) / 2.0, ny = c.y + 392;
            (void)nh;
            drawIcon(cr, "lock-keyhole", nx, ny, 16, app.color("on_surface_variant"), false);
            text(note, "Sans 9", nx + 22, ny + 1, app.color("on_surface_variant"));
        }
    } else if (sel.files.empty()) {
        const std::string& kind = sel.cats[std::clamp(sel.cat, 0, static_cast<int>(sel.cats.size()) - 1)].second;
        std::string msg = !sel.query.empty() && !onlineList ? "Nothing matches “" + sel.query + "”"
                        : kind == "fav" ? "No favorites yet: the star on a wallpaper adds it here."
                        : kind == "recent" ? "Wallpapers you apply show up here."
                        : kind == "sets" ? "Multiple wallpapers you use together show up here."
                        : onlineList ? (sel.onlineState == 1 ? kpSearching(sel) : sel.onlineState == 2 ? sel.onlineError : isKpop(sel.onlineProvider) && !sel.kpStatus.empty() ? sel.kpStatus : "Nothing found. Try another search.")
                        : "No wallpapers in " + app.cfg.wallpaperDir;
        text(msg, "Sans 11", kMainX + 4, sel.gridY + 24, app.color(onlineList && sel.onlineState == 2 ? "error" : "on_surface_variant"));
        if (onlineList && sel.onlineState == 2) {
            roundedRect(cr, G.retry.x, G.retry.y, G.retry.w, G.retry.h, 20);
            setSource(cr, app.color("secondary_container"), sel.hoverBtn == 10 ? 1.0 : 0.7);
            cairo_fill(cr);
            const auto [rw, rh] = textW("Try again", "Sans Bold 10");
            text("Try again", "Sans Bold 10", G.retry.x + (G.retry.w - rw) / 2.0, G.retry.y + (G.retry.h - rh) / 2.0, app.color("on_secondary_container"));
        }
    }
    cairo_save(cr);  // (the lowest row may be cut)
    cairo_rectangle(cr, kMainX - 6, sel.gridY - 6, kMainW + 12, kGridH + 12);
    cairo_clip(cr);
        for (auto [idx, end] = tilesSeen(sel); idx < end; idx++) {
            const Rect t = tileRect(sel, idx);
            cairo_save(cr);
            cairo_rectangle(cr, t.x, t.y, t.w, t.h);
            cairo_clip(cr);
            cairo_push_group(cr);
            const bool folderTile = isFolderTile(sel.files[idx]);
            if (folderTile) {
                const bool up = sel.files[idx].rfind("up:", 0) == 0;
                setSource(cr, app.color("surface_container_high"));
                cairo_paint(cr);
                drawIcon(cr, up ? "alt-arrow-left" : "folder-with-files", t.x + (t.w - 48) / 2.0, t.y + 22, 48, app.color(up ? "on_surface_variant" : "primary"));
                const std::string name = up ? "Back" : baseName(folderTilePath(sel.files[idx]), false);
                const auto cnt = sel.folderCount.find(sel.files[idx]);
                const auto [nw, nh] = textW(name, "Sans Bold 10");
                text(name, "Sans Bold 10", t.x + std::max(10.0, (t.w - nw) / 2.0), t.y + 78, app.color("on_surface"), 1.0, t.w - 20);
                if (!up && cnt != sel.folderCount.end()) {
                    const std::string n = std::to_string(cnt->second) + (cnt->second == 1 ? " image" : " images");
                    const auto [cw, ch] = textW(n, kSelSmallFont);
                    text(n, kSelSmallFont, t.x + (t.w - cw) / 2.0, t.y + 78 + nh + 4, app.color("on_surface_variant"));
                }
            } else if (cairo_surface_t* th = thumbFor(app, sel.files[idx])) {
                cover(th, t.x, t.y, t.w, t.h);
            } else {
                setSource(cr, app.color("surface_container_highest"));
                cairo_paint(cr);
                drawIcon(cr, "gallery", t.x + (t.w - 28) / 2.0, t.y + (t.h - 28) / 2.0, 28, app.color("on_surface_variant"));
            }
            const bool hot = sel.hoverTile == idx;
            if (hot && folderTile) {
                setSource(cr, app.color("on_surface"), 0.10);
                cairo_paint(cr);
            } else if (hot) {
                setSource(cr, app.color("on_surface"), 0.10);
                cairo_paint(cr);
                cairo_pattern_t* fade = cairo_pattern_create_linear(0, t.y + t.h - 46, 0, t.y + t.h);
                cairo_pattern_add_color_stop_rgba(fade, 0, 0, 0, 0, 0);
                cairo_pattern_add_color_stop_rgba(fade, 1, 0, 0, 0, 0.7);
                cairo_set_source(cr, fade);
                cairo_paint(cr);
                cairo_pattern_destroy(fade);
                const OnlineItem* oi = isOnlineTile(sel.files[idx]) ? onlineItemFor(sel, sel.files[idx]) : nullptr;
                const bool isSet = isSetTile(sel.files[idx]), isLayout = isLayoutTile(sel.files[idx]);
                std::string label = isSet || isLayout ? std::to_string(collageTiles(isSet ? setOf(app, sel.files[idx]) : layoutSet(set, static_cast<size_t>(std::atoi(sel.files[idx].c_str() + 7))), 100, 100).size()) + " wallpapers"
                                  : oi ? (!oi->title.empty() ? oi->title : oi->author) : baseName(sel.files[idx], true);
                if (oi && !oi->author.empty() && !oi->title.empty()) label = oi->author + " · " + oi->title;
                text(label, "Sans 9", t.x + 12, t.y + t.h - 24, white, 0.95, std::max(1.0, oi ? t.w - 24 - 92 : t.w - 24 - 46));
                if (oi && isKpop(sel.onlineProvider)) {
                    const auto buttons = kpButtons(sel, *oi, t);
                    for (size_t b = 0; b < buttons.size(); b++) {
                        const Rect& r = buttons[b].rect;
                        const bool bh = sel.hoverBtn == kKpButton + static_cast<int>(b);
                        cairo_arc(cr, r.x + r.w / 2, r.y + r.h / 2, r.w / 2, 0, 2 * M_PI);
                        if (bh) setSource(cr, app.color("primary"));
                        else setSource(cr, Color{0, 0, 0}, 0.66);
                        cairo_fill(cr);
                        drawIcon(cr, buttons[b].icon, r.x + (r.w - 18) / 2, r.y + (r.h - 18) / 2, 18, bh ? app.color("on_primary") : white, bh);
                    }
                    oi = nullptr;  // (it has no download / use buttons)
                } else
                if (!oi && !isLayout) {
                    const Rect r = tileDlBtn(t, 1);
                    const bool bh = sel.hoverBtn == 13;
                    cairo_arc(cr, r.x + r.w / 2, r.y + r.h / 2, r.w / 2, 0, 2 * M_PI);
                    setSource(cr, bh ? app.color("error") : Color{0, 0, 0}, bh ? 0.95 : 0.6);
                    cairo_fill(cr);
                    drawIcon(cr, "trash-bin-minimalistic", r.x + 7, r.y + 7, 20, bh ? app.color("on_error") : white);
                }
                if (oi) {
                    for (int b = 0; b < 2; b++) {
                        const Rect r = tileDlBtn(t, b);
                        const bool bh = sel.hoverBtn == 11 + b;
                        cairo_arc(cr, r.x + r.w / 2, r.y + r.h / 2, r.w / 2, 0, 2 * M_PI);
                        if (b == 1) setSource(cr, app.color(bh ? "primary_fixed_dim" : "primary"));
                        else setSource(cr, Color{0, 0, 0}, bh ? 0.82 : 0.6);
                        cairo_fill(cr);
                        if (b == 0) { cairo_arc(cr, r.x + r.w / 2, r.y + r.h / 2, r.w / 2 - 0.5, 0, 2 * M_PI); setSource(cr, white, 0.25); cairo_set_line_width(cr, 1); cairo_stroke(cr); }
                        drawIcon(cr, b == 0 ? "download-minimalistic" : "gallery-check", r.x + 7, r.y + 7, 20, b == 0 ? white : app.color("on_primary"), b == 1);
                    }
                }
            }
            const OnlineItem* oit = isOnlineTile(sel.files[idx]) ? onlineItemFor(sel, sel.files[idx]) : nullptr;
            if (oit && sel.downloading.count(sel.onlineProvider + ":" + oit->id)) {
                setSource(cr, Color{0, 0, 0}, 0.58);
                cairo_paint(cr);
                const auto [dw, dh] = textW("Downloading…", "Sans Bold 10");
                text("Downloading…", "Sans Bold 10", t.x + (t.w - dw) / 2.0, t.y + (t.h - dh) / 2.0, white);
            }
            if (oit && !hot && !oit->badges.empty()) {
                double bx = t.x + 8;
                std::istringstream badges(oit->badges);
                for (std::string b; std::getline(badges, b, '|');) {
                    if (b == "Saved" && std::find(inUse.begin(), inUse.end(), oit->file) != inUse.end()) b = "In use";
                    const auto [bw, bh] = textW(b, "Sans Bold 8");
                    const bool strong = b == "Saved" || b == "In use" || b == "My playlist" || b == "Up next";
                    roundedRect(cr, bx, t.y + 8, bw + 14, 20, 10);
                    if (strong) setSource(cr, app.color("primary"));
                    else setSource(cr, Color{0, 0, 0}, 0.6);
                    cairo_fill(cr);
                    text(b, "Sans Bold 8", bx + 7, t.y + 8 + (20 - bh) / 2.0, strong ? app.color("on_primary") : white);
                    bx += bw + 18;
                }
            }
            if (oit && !hot && oit->flags.find('c') != std::string::npos) { setSource(cr, Color{0, 0, 0}, 0.35); cairo_paint(cr); }  // an autoplay video in Up next
            cairo_pop_group_to_source(cr);
            roundedRect(cr, t.x, t.y, t.w, t.h, 18);
            cairo_fill(cr);
            cairo_restore(cr);
            const bool plain = !oit && !folderTile && !isLayoutTile(sel.files[idx]);
            const bool fav = plain && isFavourite(sel, sel.files[idx]);
            if (plain && (hot || fav)) {
                const bool starHot = hot && sel.hoverBtn == 3;
                cairo_arc(cr, t.x + t.w - 23, t.y + 23, 15, 0, 2 * M_PI);
                setSource(cr, Color{0, 0, 0}, starHot ? 0.62 : 0.42);
                cairo_fill(cr);
                drawIcon(cr, "star", t.x + t.w - 33, t.y + 13, 20, fav ? app.color("primary") : white, fav);
            }
            if (sel.kbFocus && idx == sel.focusIdx) {
                roundedRect(cr, t.x - 4, t.y - 4, t.w + 8, t.h + 8, 22);
                setSource(cr, app.color("tertiary"));
                cairo_set_line_width(cr, 2.5);
                cairo_stroke(cr);
            }
            if (std::find(inUse.begin(), inUse.end(), oit && !oit->file.empty() ? oit->file : sel.files[idx]) != inUse.end()) {
                roundedRect(cr, t.x + 1.5, t.y + 1.5, t.w - 3, t.h - 3, 17);
                setSource(cr, app.color("primary"));
                cairo_set_line_width(cr, 3);
                cairo_stroke(cr);
            }
        }

    cairo_restore(cr);
    if (const int last = maxScrollRow(sel); last > 0 && sel.overGrid) {
        const auto& rows = gridOf(sel).rows;
        const double all = rows.back().y + rows.back().h, thumbH = std::max(24.0, kGridH * kGridH / all);
        const double thumbY = sel.gridY + (kGridH - thumbH) * sel.scrollRow / last;
        roundedRect(cr, kSelW - 12, thumbY, 4, thumbH, 2);
        setSource(cr, app.color("outline"), 0.7);
        cairo_fill(cr);
    }

    if (!sel.confirmPath.empty()) {
        roundedRect(cr, 0, 0, W, H, kSelRadius);
        setSource(cr, Color{0, 0, 0}, 0.58);
        cairo_fill(cr);
        const Rect& c = G.dlgCard;
        roundedRect(cr, c.x, c.y, c.w, c.h, 28);
        setSource(cr, app.color("surface_container_high"));
        cairo_fill(cr);
        cairo_save(cr);
        cairo_rectangle(cr, G.dlgPreview.x, G.dlgPreview.y, G.dlgPreview.w, G.dlgPreview.h);
        cairo_clip(cr);
        cairo_push_group(cr);
        setSource(cr, app.color("surface_container_highest"));
        cairo_paint(cr);
        if (cairo_surface_t* th = thumbFor(app, sel.confirmPath)) cover(th, G.dlgPreview.x, G.dlgPreview.y, G.dlgPreview.w, G.dlgPreview.h);
        cairo_pop_group_to_source(cr);
        roundedRect(cr, G.dlgPreview.x, G.dlgPreview.y, G.dlgPreview.w, G.dlgPreview.h, 18);
        cairo_fill(cr);
        cairo_restore(cr);
        const std::string name = baseName(sel.confirmPath, false);
        const auto [tw, th2] = textW("Move to trash?", "Sans Bold 15");
        text("Move to trash?", "Sans Bold 15", c.x + (c.w - tw) / 2.0, c.y + 278, app.color("on_surface"));
        (void)th2;
        const auto [nw, nh] = textW(name, "Sans 10");
        text(name, "Sans 10", c.x + std::max(40.0, (c.w - std::min<double>(nw, c.w - 80)) / 2.0), c.y + 308, app.color("on_surface_variant"), 1.0, c.w - 80);
        (void)nh;
        {
            const std::string hint = "You can restore it from the trash.";
            const auto [hw, hh] = textW(hint, "Sans 9");
            text(hint, "Sans 9", c.x + (c.w - hw) / 2.0, c.y + 330, app.color("on_surface_variant"), 0.8);
            (void)hh;
        }
        roundedRect(cr, G.dlgCancel.x, G.dlgCancel.y, G.dlgCancel.w, G.dlgCancel.h, 23);
        setSource(cr, app.color("secondary_container"), sel.hoverBtn == 14 ? 1.0 : 0.7);
        cairo_fill(cr);
        {
            const auto [lw, lh] = textW("Cancel", "Sans Bold 11");
            text("Cancel", "Sans Bold 11", G.dlgCancel.x + (G.dlgCancel.w - lw) / 2.0, G.dlgCancel.y + (G.dlgCancel.h - lh) / 2.0, app.color("on_secondary_container"));
        }
        roundedRect(cr, G.dlgOk.x, G.dlgOk.y, G.dlgOk.w, G.dlgOk.h, 23);
        setSource(cr, app.color("error"), sel.hoverBtn == 15 ? 1.0 : 0.88);
        cairo_fill(cr);
        {
            const auto [lw, lh] = textW("Move to trash", "Sans Bold 11");
            const double cx = G.dlgOk.x + (G.dlgOk.w - (22 + 8 + lw)) / 2.0;
            drawIcon(cr, "trash-bin-minimalistic", cx, G.dlgOk.y + (G.dlgOk.h - 22) / 2.0, 22, app.color("on_error"));
            text("Move to trash", "Sans Bold 11", cx + 30, G.dlgOk.y + (G.dlgOk.h - lh) / 2.0, app.color("on_error"));
        }
    }

    if (G.targetButton.w > 0) {
        const Rect& button = G.targetButton;
        roundedRect(cr, button.x, button.y, button.w, button.h, 18);
        setSource(cr, app.color(sel.wallpaperMenuOpen || sel.hoverBtn == 39 ? "secondary_container" : "surface_container_high"));
        cairo_fill(cr);
        const Color ink = app.color(sel.wallpaperMenuOpen || sel.hoverBtn == 39 ? "on_secondary_container" : "on_surface");
        drawIcon(cr, "monitor", button.x + 11, button.y + 9, 18, ink);
        const std::string target = sel.wallpaperTarget.empty() ? "All monitors" : sel.wallpaperTarget;
        text(target, "Sans Bold 10", button.x + 37, button.y + 9, ink, 1, button.w - 68);
        drawIcon(cr, sel.wallpaperMenuOpen ? "alt-arrow-up" : "alt-arrow-down", button.x + button.w - 27, button.y + 9, 18, ink);
    }
    if (!G.targets.empty()) {
        const Rect& menu = G.targetMenu;
        roundedRect(cr, menu.x, menu.y, menu.w, menu.h, 18);
        setSource(cr, app.color("surface_container_high"));
        cairo_fill(cr);
        for (size_t i = 0; i < G.targets.size(); ++i) {
            const Rect& row = G.targets[i];
            const bool selected = i == 0 ? sel.wallpaperTarget.empty() : sel.wallpaperTarget == sel.wallpaperTargets[i - 1];
            const bool hot = sel.hoverBtn == 41 + static_cast<int>(i);
            if (selected || hot) {
                roundedRect(cr, row.x, row.y, row.w, row.h, 14);
                setSource(cr, app.color("secondary_container"));
                cairo_fill(cr);
            }
            const Color ink = app.color(selected || hot ? "on_secondary_container" : "on_surface");
            if (selected) drawIcon(cr, "check-circle", row.x + 12, row.y + 8, 18, ink);
            text(i == 0 ? "All monitors (default)" : sel.wallpaperTargets[i - 1], "Sans 10",
                 row.x + 40, row.y + 9, ink, 1, row.w - 52);
        }
    }

    {
        const char* tip = sel.hoverBtn == 4 ? "Pick a color" : sel.hoverBtn == 2 ? "Open the folder" : sel.hoverBtn == 1 ? (!wallpaper.empty() && isFavourite(sel, wallpaper) ? "Remove from favorites" : "Add to favorites")
                        : sel.hoverBtn == 11 ? "Download" : sel.hoverBtn == 12 ? "Download and use as wallpaper" : sel.hoverBtn == 13 ? "Move to trash" : nullptr;
        Rect tileBtn{};
        std::string kpTip;
        if (sel.hoverBtn >= kKpButton && sel.hoverTile >= 0 && sel.hoverTile < static_cast<int>(sel.files.size()))
            if (const OnlineItem* item = onlineItemFor(sel, sel.files[sel.hoverTile])) {
                const auto buttons = kpButtons(sel, *item, tileRect(sel, sel.hoverTile));
                if (const size_t b = static_cast<size_t>(sel.hoverBtn - kKpButton); b < buttons.size()) { kpTip = buttons[b].tip; tileBtn = buttons[b].rect; tip = kpTip.c_str(); }
            }
        if (sel.hoverBtn == 0) tip = sel.multi ? "New pictures for the random tiles (all, if none is). Right-click: choose folders" : "Right-click: choose folders and file types";
        if (sel.hoverBtn == 13 && sel.hoverTile >= 0 && isSetTile(sel.files[sel.hoverTile])) tip = "Remove from the list";
        if (sel.hoverBtn == kTileFit) tip = "Whole picture or filling the tile";
        if (sel.hoverBtn == kTileEdit) tip = "Edit the tiles on the desktop";
        if ((sel.hoverBtn == 11 || sel.hoverBtn == 12 || sel.hoverBtn == 13) && sel.hoverTile >= 0) {
            tileBtn = tileDlBtn(tileRect(sel, sel.hoverTile), sel.hoverBtn == 13 ? 1 : sel.hoverBtn - 11);
        }
        const Rect* anchor = sel.hoverBtn == kTileFit ? &G.fit : sel.hoverBtn == kTileEdit ? &G.edit : sel.hoverBtn == 5 ? &G.close : sel.hoverBtn == 4 ? &G.pick : sel.hoverBtn == 2 ? &G.folder : (sel.hoverBtn >= 11 && sel.hoverBtn <= 13) || sel.hoverBtn >= kKpButton ? &tileBtn : sel.hoverBtn == 0 ? &G.shuffle : &G.fav;
        if (tip) bubbleShow(sel.bubble, std::string("btn") + std::to_string(sel.hoverBtn) + tip, tip, anchor->x, anchor->y, anchor->w, anchor->h, kSelW, kSelH);
        else bubbleHide(sel.bubble);
        const Color bg = app.color("inverse_surface"), fg = app.color("inverse_on_surface");
        sel.bubbleMoving = bubbleDraw(cr, sel.bubble, {bg.r, bg.g, bg.b}, {fg.r, fg.g, fg.b});
    }

    g_object_unref(layout);
    }
    if (grown) {
        if (cr != windowCr) { cairo_destroy(cr); cr = windowCr; }
        cairo_set_source_surface(cr, sel.animPicture, 0, 0);
        cairo_paint(cr);
        if (rev > 0.001) popGroupEnd(cr, rev, W / 2.0, H / 2.0, sel.anim.phase == kPopOut ? 1.0 : std::min(1.0, rev * 8));
        else cairo_pattern_destroy(cairo_pop_group(cr));
    }
    cairo_destroy(cr);
    wl_buffer* buffer = frame.finish(app.shm, &kBufferListener);
    if (!buffer) return;
    updateBlurRegion(app, sel.surface, sel.blur, W, H, [&](cairo_t* m) {
        if (grown && rev <= 0.001) return;
        const auto panel = [&] { roundedRect(m, 0, 0, W, H, kSelRadius); cairo_fill(m); };
        if (grown) popPaintGrown(m, rev, W / 2.0, H / 2.0, 1.0, panel);
        else panel();
    });
    frame.present(&sel.rendering, sel.surface, buffer, sel.scale);
}

void kpEndPreview(App& app, bool keep);
void closeSelector(App& app) {
    Selector& sel = app.sel;
    if (!sel.open()) return;
    if (sel.previewing) kpEndPreview(app, false);
    sel.randomPanel = false;
    sel.chips.clear();
    sel.kpPlaying.clear();
    dropCatcher(app);
    if (sel.layer) zwlr_layer_surface_v1_destroy(sel.layer);
    releaseBlurSurface(sel.blur);
    hidpi::detach(sel.scale);
    sel.rendering.clear();
    wl_surface_destroy(sel.surface);
    for (auto& [path, surf] : sel.thumbs)
        if (surf) cairo_surface_destroy(surf);
    clearSelectorHero(sel);
    if (sel.animPicture) cairo_surface_destroy(sel.animPicture);
    sel.animPicture = nullptr;
    sel.heroPath.clear();
    sel.surface = nullptr;
    sel.layer = nullptr;
    sel.configured = false;
    sel.anim = PopAnim{};
    sel.thumbs.clear();
    for (auto& [path, img] : sel.minis) if (img) cairo_surface_destroy(img);
    sel.minis.clear();
    sel.requested.clear();
    sel.jobs.clear();
    sel.allFiles.clear();
    sel.files.clear();
    sel.onlineItems.clear();
    sel.onlineProvider.clear();
    ++sel.onlineGen;
    std::fill(sel.keyInput.begin(), sel.keyInput.end(), '\0');
    sel.keyInput.clear();
    sel.keyPanel = sel.keyReveal = sel.keySaving = false;
    sel.confirmPath.clear();
    if (sel.full) pickerClear();
    sel.full = false;
    sel.hoverTile = sel.hoverChip = sel.hoverMode = sel.hoverNav = sel.hoverBtn = -1;
    sel.kbFocus = false;
    app.repeatKey = 0;
    app.onSelector = false;
    malloc_trim(0);
    updateCursor(app);
}

void onSelectorConfigure(void* d, zwlr_layer_surface_v1* layer, uint32_t serial, uint32_t w, uint32_t h) {
    auto* app = static_cast<App*>(d);
    if (app->sel.full) pickerConfigure(static_cast<int>(w), static_cast<int>(h));
    zwlr_layer_surface_v1_ack_configure(layer, serial);
    if (!app->sel.configured) app->sel.anim.animStart = std::chrono::steady_clock::now();
    app->sel.configured = true;
    drawSelector(*app);
}
void onSelectorClosed(void* d, zwlr_layer_surface_v1*) { closeSelector(*static_cast<App*>(d)); }
const zwlr_layer_surface_v1_listener kSelectorListener = {onSelectorConfigure, onSelectorClosed};

void kpOpenCategory(App& app);
void openSelector(App& app, const std::string& connector = {}) {
    Selector& sel = app.sel;
    if (sel.open()) return;
    sel.tile = 0;
    sel.full = app.cfg.pickerStyle != "grid" && !g_pickerGrid && g_kpWant.empty();
    g_pickerGrid = false;
    closeLauncher(app);
    closeNotifPanel(app);
    const std::string root = expandHome(app.cfg.wallpaperDir);
    sel.allFiles = collectWallpapers(root);
    sel.cats.clear();
    sel.cats.push_back({"All", "all"});
    sel.cats.push_back({"Favorites", "fav"});
    sel.cats.push_back({"Recent", "recent"});
    sel.cats.push_back({"Sets", "sets"});
    sel.cats.push_back({"Layouts", "layouts"});
    sel.videoOnly.clear();
    const std::string videoRoot = expandHome(app.cfg.videoDir);
    {
        std::vector<std::string> videos;
        for (const std::string& f : collectWallpapersDeep(videoRoot)) if (isVideoPath(f)) videos.push_back(f);
        if (!videos.empty()) sel.cats.push_back({"Videos", "videos"});
        for (const std::string& f : videos)
            if (std::find(sel.allFiles.begin(), sel.allFiles.end(), f) == sel.allFiles.end()) { sel.allFiles.push_back(f); sel.videoOnly.insert(f); }
    }
    for (const std::string& dir : wallpaperFolders(root))
        for (const auto& f : collectWallpapersDeep(dir)) sel.allFiles.push_back(f);
    sel.dirKids.clear();
    if (sel.full || app.cfg.selectorFolders == "sidebar") readFolderTree(sel, root);
    for (const auto& [id, name] : kOnlineProviders) sel.cats.push_back({name, "online:" + id});
    sortNewestFirst(sel.allFiles);
    readAspects(sel.allFiles);
    sel.favs = readPathList(wpListFile("wallpaper-favorites.txt"));
    sel.recents = readPathList(wpListFile("wallpaper-recent.txt"));
    sel.cat = 0;
    sel.wallpaperMenuOpen = false;
    sel.wallpaperTarget.clear();
    refreshWallpaperTargets(app);
    if (std::find(sel.wallpaperTargets.begin(), sel.wallpaperTargets.end(), connector) != sel.wallpaperTargets.end())
        sel.wallpaperTarget = connector;
    if (const Bar* bar = mainBar(app); bar && bar->wpW > 0 && bar->wpH > 0) sel.screenAspect = std::clamp(double(bar->wpW) / bar->wpH, 0.5, 3.6);
    selectorTileSync(app);
    sel.navScroll = 0;
    sel.navAnim.snap(0);
    sel.query.clear();
    loadOnlinePrefs(sel);
    sel.onlineProvider.clear();
    sel.onlineItems.clear();
    sel.keyPanel = sel.keyReveal = sel.keySaving = false;
    sel.onlineState = 0;
    sel.onlineError.clear();
    sel.modeT = sel.modeTarget = app.cfg.colorMode == "dark" ? 1 : 0;
    layoutSelector(app);
    layoutFolderRows(app);
    rebuildSelectorList(app);
    sel.kbFocus = false;
    if (const auto at = std::find(sel.files.begin(), sel.files.end(), selectorWallpaper(app)); at != sel.files.end()) {
        sel.focusIdx = static_cast<int>(at - sel.files.begin());
        showTile(sel, sel.focusIdx);
    }
    sel.surface = wl_compositor_create_surface(app.compositor);
    attachScale(app, sel.scale, sel.surface, [&app] { drawSelector(app); });
    wl_output* selectedOutput = nullptr;
    if (!sel.wallpaperTarget.empty())
        for (const auto& output : app.outputs)
            if (output->connector == connector) { selectedOutput = output->output; break; }
    sel.layer = zwlr_layer_shell_v1_get_layer_surface(app.layerShell, sel.surface, selectedOutput, ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY, sel.full ? "end4pC-picker" : "end4pC-selector");
    zwlr_layer_surface_v1_set_size(sel.layer, sel.full ? 0 : kSelW, sel.full ? 0 : kSelH);
    if (sel.full) zwlr_layer_surface_v1_set_anchor(sel.layer, ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP | ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM | ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT | ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
    zwlr_layer_surface_v1_set_exclusive_zone(sel.layer, -1);
    zwlr_layer_surface_v1_set_keyboard_interactivity(sel.layer, ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_ON_DEMAND);
    zwlr_layer_surface_v1_add_listener(sel.layer, &kSelectorListener, &app);
    sel.anim = PopAnim{};
    sel.anim.overshoot = 1.1;
    if (sel.full) popStartQuick(sel.anim, 0.28, 0.16);
    else popStart(sel.anim);
    wl_surface_commit(sel.surface);
    if (connector.empty() && !sel.full) kpOpenCategory(app);
}

void retractSelector(App& app) {
    Selector& sel = app.sel;
    if (!sel.open() || popIsOut(sel.anim)) return;
    if (sel.previewing) { closeSelector(app); return; }
    if (!sel.configured) { closeSelector(app); return; }
    popRetract(sel.anim, std::chrono::steady_clock::now());
    sel.hoverTile = sel.hoverChip = sel.hoverMode = sel.hoverNav = sel.hoverBtn = -1;
    sel.overGrid = false;
    drawSelector(app);
}

void toggleSelector(App& app, const std::string& connector) {
    Selector& sel = app.sel;
    if (!sel.open()) { openSelector(app, connector); return; }
    if (popIsOut(sel.anim)) {
        popReverse(sel.anim, std::chrono::steady_clock::now());
        drawSelector(app);
    } else retractSelector(app);
}

void selectorMotion(App& app);
void tickSelector(App& app, std::chrono::steady_clock::time_point now) {
    Selector& sel = app.sel;
    if (!sel.open() || !sel.configured) return;
    const int before = sel.anim.phase;
    bool moving = false;
    if (popTick(sel.anim, now, moving)) { closeSelector(app); return; }
    if (moving || before != sel.anim.phase || pickerMoving(app)) drawSelector(app);
    if (before == kPopIn && sel.anim.phase == kPopOpen) selectorMotion(app);
    if (now >= sel.kpTypeAt && isKpop(sel.onlineProvider)) { onlineSearch(app); drawSelector(app); }
    if (sel.onlineProvider == "youtube" && !sel.previewing && now >= sel.kpPollAt) {  // what plays, and Up next as it changes
        sel.kpPollAt = now + std::chrono::seconds(2);
        if (sel.onlineState != 1) kpRun({"do", "youtube", "poll", "", sel.onlineQuery}, "youtube");
    }
}
std::chrono::steady_clock::time_point selectorWake(const App& app) {
    if (!app.sel.open() || !app.sel.configured) return std::chrono::steady_clock::time_point::max();
    if (pickerMoving(app)) return std::chrono::steady_clock::now() + std::chrono::milliseconds(6);  // (drawn once for each frame of the monitor)
    const auto wake = std::min(popWake(app.sel.anim.phase, app.sel.anim.settleAt, std::chrono::steady_clock::now()), app.sel.kpTypeAt);
    return app.sel.onlineProvider == "youtube" && !app.sel.previewing ? std::min(wake, app.sel.kpPollAt) : wake;
}

void stopYoutube();
void rememberWallpaper(App& app, const std::string& wallpaper) {
    Selector& sel = app.sel;
    std::vector<std::string> rec = sel.open() ? sel.recents : readPathList(wpListFile("wallpaper-recent.txt"));
    rec.erase(std::remove(rec.begin(), rec.end(), wallpaper), rec.end());
    rec.insert(rec.begin(), wallpaper);
    if (rec.size() > kMaxRecents) rec.resize(kMaxRecents);
    writePathList(wpListFile("wallpaper-recent.txt"), rec);
    if (sel.open()) sel.recents = rec;
}

void applyWallpaperDestination(App& app, const std::string& wallpaper, const WallpaperDestination& destination) {
    if (wallpaper.empty()) return;
    if (destination.tile) {
        if (isVideoPath(wallpaper)) app.sel.onlineError = "A video plays over the whole screen: choose Single first.";
        else editCollageTile(app, destination.connector, destination.tile, [&](CollageNode& n) { setTilePicture(n, wallpaper); if (destination.fit >= 0) n.fit = destination.fit; });
        return;
    }
    if (wallpaper == app.wallpaper || !destination.connector.empty()) stopYoutube();
    if (destination.connector.empty()) { applyTheme(app, wallpaper); return; }
    if (!app.cfg.perMonitorWallpapers) return;
    Selector& sel = app.sel;
    sel.onlineError.clear();
    sel.onlineNote.clear();
    if (isVideoPath(wallpaper)) {
        sel.onlineError = "Choose All monitors to play a video.";
    } else if (wallpaper.find_first_of("\r\n") != std::string::npos ||
               !gdk_pixbuf_get_file_info(wallpaper.c_str(), nullptr, nullptr)) {
        sel.onlineError = "This wallpaper could not be read.";
    } else if (!setMonitorWallpaper(app, destination.connector, wallpaper)) {
        sel.onlineError = "Could not save the monitor wallpaper.";
    } else {
        rememberWallpaper(app, wallpaper);
        if (access((stateDir() + "/video-wallpaper.txt").c_str(), F_OK) == 0)
            sel.onlineNote = "Saved for this monitor. It appears when the shared video stops.";
    }
}

std::mutex g_stillLock;
std::pair<std::string, std::string> g_stillMade;  // a video and its first frame ("": it cannot be read), from the thread
std::string g_stillFor;                            // the video that waits for it
void applyTheme(App& app, const std::string& wallpaper) {
    if (wallpaper.empty()) return;
    // Multiple wallpapers: the wallpaper is the picture of the starred tile (collageSync makes it that).
    if (app.cfg.collage && wallpaper != app.wallpaper && !isVideoPath(wallpaper) && wallpaper.find("/end4pC/video-stills/") == std::string::npos) {
        editCollageTile(app, "", app.cfg.collagePrimary, [&](CollageNode& n) { const bool random = n.random; setTilePicture(n, wallpaper); n.random = random; });
        return;
    }
    // The still picture of the playing video (dark/light switch and the like re-apply app.wallpaper): the palette changes, the video stays.
    if (wallpaper.find("/end4pC/video-stills/") != std::string::npos) {
        changeWallpaper(app, wallpaper);
        runPalette(app, wallpaper, true);
        return;
    }
    if (wallpaper != app.wallpaper) stopYoutube();  // (the same one again: only the colours change, the video plays on)
    g_stillFor = isVideoPath(wallpaper) ? wallpaper : "";
    if (!g_stillFor.empty()) {  // its first frame, on a thread: it takes a moment the first time
        std::thread([wallpaper] {
            const std::string still = videoStill(wallpaper);
            { const std::lock_guard lock(g_stillLock); g_stillMade = {wallpaper, still}; }
            (void)!write(g_wpWakeWrite, "x", 1);
        }).detach();
        return;
    }
    rememberWallpaper(app, wallpaper);
    videoLeave(app, true);
    changeWallpaper(app, wallpaper);
    runPalette(app, wallpaper, true);
}

// The still of the video chosen in applyTheme is there. The shell paints it and builds the palette from it, and mpvpaper plays the video over it when the
// transition has ended (videoStep).
void collectVideoStill(App& app) {
    std::pair<std::string, std::string> made;
    { const std::lock_guard lock(g_stillLock); made.swap(g_stillMade); }
    const auto& [video, still] = made;
    if (video.empty() || video != g_stillFor) return;
    g_stillFor.clear();
    if (still.empty()) {
        app.sel.onlineError = "This video could not be read.";
        drawSelector(app);
        return;
    }
    rememberWallpaper(app, video);
    pid_t player = 0;
    std::string playing;
    std::getline(std::ifstream(videoRememberedPath()), playing);
    const int fd = videoPlayer(player);
    if (fd >= 0) close(fd);
    if (fd < 0 || app.videoOld || still != app.wallpaper || playing != video) {  // (the same one again plays on)
        videoLeave(app, false);
        changeWallpaper(app, still);
        app.videoNext = video;
        std::ofstream(videoRememberedPath(), std::ios::trunc) << video << "\n";
    }
    runPalette(app, still, true);
}

void toggleFavourite(App& app, const std::string& path) {
    Selector& sel = app.sel;
    if (path.empty()) return;
    auto it = std::find(sel.favs.begin(), sel.favs.end(), path);
    if (it != sel.favs.end()) sel.favs.erase(it);
    else sel.favs.insert(sel.favs.begin(), path);
    writePathList(wpListFile("wallpaper-favorites.txt"), sel.favs);
    if (sel.cat >= 0 && sel.cat < static_cast<int>(sel.cats.size()) && sel.cats[sel.cat].second == "fav") {
        const int keep = sel.scrollRow;
        rebuildSelectorList(app);
        sel.scrollRow = std::clamp(keep, 0, maxScrollRow(sel));
    }
}

void selectorMotion(App& app);

void askTrash(App& app, const std::string& path) {
    Selector& sel = app.sel;
    if (path.empty() || isOnlineTile(path) || isLayoutTile(path)) return;
    if (isSetTile(path)) {  // (only the card goes, not the pictures)
        std::erase(sel.recents, path);
        std::erase(sel.favs, path);
        writePathList(wpListFile("wallpaper-recent.txt"), sel.recents);
        writePathList(wpListFile("wallpaper-favorites.txt"), sel.favs);
        const int keep = sel.scrollRow;
        rebuildSelectorList(app);
        sel.scrollRow = std::clamp(keep, 0, maxScrollRow(sel));
        return;
    }
    const std::vector<std::string> onTiles = collageImagePaths(collageNow(app));
    sel.onlineNote.clear();
    sel.onlineError.clear();
    if (path == app.wallpaper || (app.cfg.collage && std::find(onTiles.begin(), onTiles.end(), path) != onTiles.end()) || std::any_of(app.monitorWallpapers.begin(), app.monitorWallpapers.end(),
        [&](const auto& assignment) { return assignment.second == path; })) { sel.onlineError = "That is the wallpaper in use: choose another one first."; return; }
    sel.confirmPath = path;
    sel.hoverBtn = -1;
}

void doTrash(App& app) {
    Selector& sel = app.sel;
    const std::string path = sel.confirmPath;
    sel.confirmPath.clear();
    if (path.empty()) return;
    const std::string cache = thumbCachePath(path);
    captureArgv({"gio", "trash", path});
    if (access(path.c_str(), F_OK) == 0) { sel.onlineError = "It could not be moved to the trash."; return; }
    const auto drop = [&](std::vector<std::string>& v) { v.erase(std::remove(v.begin(), v.end(), path), v.end()); };
    drop(sel.allFiles);
    if (std::find(sel.favs.begin(), sel.favs.end(), path) != sel.favs.end()) { drop(sel.favs); writePathList(wpListFile("wallpaper-favorites.txt"), sel.favs); }
    if (std::find(sel.recents.begin(), sel.recents.end(), path) != sel.recents.end()) { drop(sel.recents); writePathList(wpListFile("wallpaper-recent.txt"), sel.recents); }
    if (auto it = sel.thumbs.find(path); it != sel.thumbs.end()) { if (it->second) cairo_surface_destroy(it->second); sel.thumbs.erase(it); }
    std::remove(cache.c_str());
    const int keep = sel.scrollRow;
    rebuildSelectorList(app);
    sel.scrollRow = std::clamp(keep, 0, maxScrollRow(sel));
    sel.onlineNote = "Moved to trash: " + baseName(path, false);
}

void selectorMotion(App& app);
// Opens a folder tile (or goes up with the "up:" one): the grid shows that folder.
void openFolderTile(App& app, const std::string& key) {
    Selector& sel = app.sel;
    const std::string prev = sel.browse;
    sel.browse = folderTilePath(key);
    const std::string& cat = sel.cats[std::clamp(sel.cat, 0, static_cast<int>(sel.cats.size()) - 1)].second;
    const std::string top = cat == "all" ? expandHome(app.cfg.wallpaperDir) : cat.rfind("dir:", 0) == 0 ? cat.substr(4) : "";
    if (sel.browse == top) sel.browse.clear();
    rebuildSelectorList(app);
    if (key.rfind("up:", 0) == 0) {  // coming back: the folder we left is the one selected
        for (size_t i = 0; i < sel.files.size(); i++)
            if (sel.files[i] == "folder:" + prev) { sel.focusIdx = static_cast<int>(i); break; }
    }
    if (!sel.kbFocus) selectorMotion(app);  // (the pointer now rests over another tile: it gets the hover and the next click)
    drawSelector(app);
}

// g_kpWant: open on this one; the category looked at last: the picker opens on it again when it is Kpopping or YouTube
void selectCategory(App& app, int idx);
void kpOpenCategory(App& app) {
    const std::string want = !g_kpWant.empty() ? g_kpWant : youtubeUp() ? "online:youtube" : g_kpLast == "online:kpopping" || g_kpLast == "online:youtube" ? g_kpLast : "";
    g_kpWant.clear();
    for (size_t i = 0; i < app.sel.cats.size(); i++) if (!want.empty() && app.sel.cats[i].second == want) selectCategory(app, static_cast<int>(i));
}
void selectCategory(App& app, int idx) {
    Selector& sel = app.sel;
    if (idx < 0 || idx >= static_cast<int>(sel.cats.size())) return;
    if (idx != sel.cat) sel.navAnim.select(idx);
    sel.cat = idx;
    sel.browse.clear();
    sel.randomPanel = false;
    g_kpLast = sel.cats[idx].second;
    sel.onlineError.clear();
    sel.onlineNote.clear();
    const std::string& kind = sel.cats[idx].second;
    if (kind.rfind("online:", 0) == 0) {
        onlineStart(app, kind.substr(7));
        return;
    }
    ++sel.onlineGen;
    sel.onlineProvider.clear();
    sel.onlineItems.clear();
    sel.onlineState = 0;
    sel.keyPanel = false;
    std::fill(sel.keyInput.begin(), sel.keyInput.end(), '\0');
    sel.keyInput.clear();
    sel.query.clear();
    rebuildSelectorList(app);
}

void randomRun(const std::vector<std::string>& args);
void chooseSelectorWallpaper(App& app, const std::string& path) {
    auto& sel = app.sel;
    if (isSetTile(path)) { applySet(app, sel.wallpaperTarget, setOf(app, path)); return; }
    if (isLayoutTile(path)) { applyLayout(app, sel.wallpaperTarget, static_cast<size_t>(std::atoi(path.c_str() + 7))); return; }
    selectorTileSync(app);
    WallpaperDestination destination;
    if (app.cfg.perMonitorWallpapers && !isVideoPath(path)) destination.connector = sel.wallpaperTarget;
    if (sel.tile) destination = {sel.wallpaperTarget, sel.tile};
    sel.wallpaperMenuOpen = false;
    if (const auto* online = onlineItemFor(sel, path)) onlineDownload(app, *online, true, std::move(destination));
    else if (!isOnlineTile(path)) applyWallpaperDestination(app, path, destination);
    if (sel.tile && g_te.surface && !isVideoPath(path)) retractSelector(app);  // (back to the tiles on the desktop)
}

// Shuffle: another wallpaper, or new pictures for the random tiles (shortcut: a monitor's own layout only gets one for the chosen tile, teach wallpaper_random.py `collage monitor`).
void selectorShuffle(App& app) {
    selectorTileSync(app);
    randomRun({app.sel.multi ? collageShared(app, app.sel.wallpaperTarget) ? "tiles" : "one" : "pick"});
}

void chooseWallpaperTarget(App& app, int option) {
    Selector& sel = app.sel;
    if (option < 0 || option > static_cast<int>(sel.wallpaperTargets.size())) return;
    sel.wallpaperTarget = option == 0 ? "" : sel.wallpaperTargets[option - 1];
    sel.wallpaperMenuOpen = false;
}

void openSelectorDestination(App& app, const std::string& connector) {
    Selector& sel = app.sel;
    if (!sel.open()) { openSelector(app, connector); return; }
    if (popIsOut(sel.anim)) popReverse(sel.anim, std::chrono::steady_clock::now());
    sel.wallpaperTarget = connector;
    sel.wallpaperMenuOpen = false;
    drawSelector(app);
}

void kpClick(App& app);
void kpStripClick(App& app);
void randomRun(const std::vector<std::string>& args);
// A row of the sidebar. A folder opens and unfolds, its arrow (or a second click) only folds or unfolds; while Shuffle's folders are chosen a click ticks it.
void navClick(App& app) {
    Selector& sel = app.sel;
    const std::string key = sel.cats[sel.hoverNav].second, dir = isDirCat(key) ? key.substr(4) : "";
    const bool kids = !dir.empty() && sel.dirKids.count(dir);
    const Rect r = selGeom(sel).nav[sel.hoverNav];
    const bool arrow = kids && app.pointerX >= r.x + r.w - 36;
    if (!dir.empty() && sel.randomPanel && !arrow) { randomRun({"chip", key, sel.browse}); return; }
    if (arrow || (kids && sel.hoverNav == sel.cat)) { if (!g_openDirs.erase(dir)) g_openDirs.insert(dir); }
    else {
        selectCategory(app, sel.hoverNav);
        if (kids) g_openDirs.insert(dir);
    }
    if (!kids) return;
    layoutFolderRows(app);
    sel.navScroll = std::clamp(sel.navScroll, 0.0, selGeom(sel).navMax);
    selectorMotion(app);
}
void selectorClick(App& app) {
    Selector& sel = app.sel;
    // While it holds the keyboard, Hyprland sends every pointer event to this surface, even outside the panel
    // (coordinates just fall outside it). A click out there is a click "away": close, like any popup.
    if (popIsOut(sel.anim)) return;
    if (sel.full) { pickerClick(app); return; }
    if (sel.previewing) { kpStripClick(app); return; }
    if (app.pointerX < 0 || app.pointerY < 0 || app.pointerX >= kSelW || app.pointerY >= kSelH) {
        retractSelector(app);
        return;
    }
    if (sel.anim.phase != kPopOpen) return;
    if (sel.hoverBtn >= kKpChip || (sel.hoverTile >= 0 && isKpop(sel.onlineProvider))) { kpClick(app); return; }
    if (!sel.confirmPath.empty()) {
        const SelGeom g = selGeom(sel);
        if (sel.hoverBtn == 15) doTrash(app);
        else if (sel.hoverBtn == 14 || !g.dlgCard.contains(app.pointerX, app.pointerY)) sel.confirmPath.clear();
        selectorMotion(app);
        drawSelector(app);
        return;
    }
    const SelHit monitorHit = selectorHit(sel, app.pointerX, app.pointerY);
    if (monitorHit.btn == 39) {
        sel.wallpaperMenuOpen = !sel.wallpaperMenuOpen;
        drawSelector(app);
        return;
    }
    if (sel.wallpaperMenuOpen) {
        if (monitorHit.btn >= 40) {
            if (monitorHit.btn > 40) chooseWallpaperTarget(app, monitorHit.btn - 41);
            drawSelector(app);
            return;
        }
        sel.wallpaperMenuOpen = false;
    }
    {
        const SelGeom sg = selGeom(sel);
        if (!sel.query.empty() && !sel.keyPanel && sg.search.contains(app.pointerX, app.pointerY) && app.pointerX < (sg.targetButton.w > 0 ? sg.targetButton.x - 120 : sg.search.x + sg.search.w - 120)) {
            textsel::Field f(sel.query, sel.qCur, sel.qAnc);
            const bool shift = app.xkbState && xkb_state_mod_name_is_active(app.xkbState, XKB_MOD_NAME_SHIFT, XKB_STATE_MODS_EFFECTIVE) > 0;
            const int n = sel.qClicks.press(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(), app.pointerX, app.pointerY);
            textsel::applyClick(f, textsel::indexAtXInFont(sel.query, "Sans 10", app.pointerX - (sg.search.x + 46)), n, shift);
            sel.qDragInfo = textsel::beginDrag(f, n);
            sel.qDrag = true;
            drawSelector(app);
            return;
        }
    }
    if (sel.hoverBtn == 13 && sel.hoverTile >= 0) {
        askTrash(app, sel.files[sel.hoverTile]);
    } else if (sel.hoverBtn == 3 && sel.hoverTile >= 0) {
        toggleFavourite(app, sel.files[sel.hoverTile]);
    } else if ((sel.hoverBtn == 11 || sel.hoverBtn == 12) && sel.hoverTile >= 0) {
        if (sel.hoverBtn == 12) chooseSelectorWallpaper(app, sel.files[sel.hoverTile]);
        else if (const OnlineItem* oi = onlineItemFor(sel, sel.files[sel.hoverTile])) onlineDownload(app, *oi, false);
    } else if (sel.hoverTile >= 0 && isFolderTile(sel.files[sel.hoverTile])) {
        openFolderTile(app, sel.files[sel.hoverTile]);
    } else if (sel.hoverTile >= 0) {
        chooseSelectorWallpaper(app, sel.files[sel.hoverTile]);
    } else if (sel.hoverMode >= 0) {
        const std::string want = sel.hoverMode == 0 ? "light" : "dark";
        if (app.cfg.colorMode != want) {
            app.cfg.colorMode = want;
            sel.modeTarget = sel.hoverMode;
            saveConfig(app);
            applyTheme(app, app.wallpaper);
        }
    } else if (sel.hoverNav >= 0) {
        navClick(app);
    } else if (sel.hoverBtn >= 20 && sel.hoverBtn < 30) {
        const size_t i = static_cast<size_t>(sel.hoverBtn - 20);
        if (i < kWallhavenSorts.size() && kWallhavenSorts[i].second != sel.onlineSort) { sel.onlineSort = kWallhavenSorts[i].second; saveOnlinePrefs(sel); onlineSearch(app); }
    } else if (sel.hoverBtn >= 30 && sel.hoverBtn < 33) {
        if (sel.hoverBtn - 30 != sel.onlineRes) { sel.onlineRes = sel.hoverBtn - 30; saveOnlinePrefs(sel); onlineSearch(app); }
    } else if (sel.hoverBtn == 6) {
        sel.keyPanel = true;
        sel.keyMsg.clear();
        sel.files.clear();
    } else if (sel.hoverBtn == 7) {
        onlineSaveKey(app);
    } else if (sel.hoverBtn == 8) {
        runDetached({"xdg-open", sel.onlineProvider == "unsplash" ? "https://unsplash.com/developers" : "https://www.pexels.com/api/"});
    } else if (sel.hoverBtn == 9) {
        sel.keyReveal = !sel.keyReveal;
    } else if (sel.hoverBtn == 10) {
        onlineFetch(app, 1, false);
    } else if (sel.hoverBtn == kOne || sel.hoverBtn == kSeveral) {
        if (sel.multi != (sel.hoverBtn == kSeveral)) setMulti(app, sel.wallpaperTarget, !sel.multi);
        sel.hoverBtn = -1;
        selectorTileSync(app);
        selectorMotion(app);
    } else if (sel.hoverBtn >= kMiniTile && sel.hoverBtn < kMiniTile + static_cast<int>(sel.miniTiles.size())) {
        sel.tile = sel.miniTiles[sel.hoverBtn - kMiniTile].first;
    } else if (sel.hoverBtn == kTileFit) {
        editCollageTile(app, sel.wallpaperTarget, sel.tile, [](CollageNode& n) { n.fit = !n.fit; n.fx = n.fy = 0.5; n.zoom = 1; });
    } else if (sel.hoverBtn == kTileEdit) {
        const std::string connector = sel.wallpaperTarget;
        retractSelector(app);
        openTileEdit(app, connector);
        return;
    } else if (sel.hoverBtn == 0) {
        selectorShuffle(app);
    } else if (sel.hoverBtn == 5) {
        retractSelector(app);
        return;
    } else if (sel.hoverBtn == 4) {
        closeSelector(app);
        pickAccent();
        return;
    } else if (sel.hoverBtn == 1) {
        toggleFavourite(app, selectorWallpaper(app));
    } else if (sel.hoverBtn == 2 && !selectorWallpaper(app).empty()) {
        runDetached({"xdg-open", dirName(selectorWallpaper(app)).c_str()});
    }
    drawSelector(app);
}

void kpStripMotion(App& app);
void selectorMotion(App& app) {
    Selector& sel = app.sel;
    if (sel.full && !popIsOut(sel.anim)) { pickerMotion(app); return; }
    if (sel.anim.phase != kPopOpen) return;
    if (sel.previewing) { kpStripMotion(app); return; }
    if (sel.qDrag) {
        const SelGeom sg = selGeom(sel);
        const double left = sg.search.x + 46, right = (sg.targetButton.w > 0 ? sg.targetButton.x : sg.search.x + sg.search.w) - 120;
        textsel::Field f(sel.query, sel.qCur, sel.qAnc);
        size_t at = textsel::indexAtXInFont(sel.query, "Sans 10", std::clamp(app.pointerX, left, right) - left);
        if (app.pointerX < left - 4) at = std::min(at, textsel::prevChar(sel.query, f.caret));
        else if (app.pointerX > right + 4) at = std::max(at, textsel::nextChar(sel.query, f.caret));
        textsel::drag(f, at, sel.qDragInfo);
        drawSelector(app);
        return;
    }
    const SelHit h = selectorHit(sel, app.pointerX, app.pointerY);
    const bool overGrid = Rect{double(kSelW - 28), double(sel.gridY), 26.0, double(kGridH)}.contains(app.pointerX, app.pointerY);
    if (h.tile == sel.hoverTile && h.chip == sel.hoverChip && h.mode == sel.hoverMode && h.nav == sel.hoverNav && h.btn == sel.hoverBtn && overGrid == sel.overGrid) return;
    sel.overGrid = overGrid;
    sel.hoverTile = h.tile;
    sel.hoverChip = h.chip;
    sel.hoverMode = h.mode;
    sel.hoverNav = h.nav;
    sel.hoverBtn = h.btn;
    sel.kbFocus = false;
    drawSelector(app);
    updateCursor(app);
}

void selectorScroll(App& app, int rows) {
    Selector& sel = app.sel;
    if (sel.full && !popIsOut(sel.anim)) { pickerScroll(app, rows); return; }
    if (sel.anim.phase != kPopOpen || sel.previewing) return;
    const SelGeom sg = selGeom(sel);
    if (sel.wallpaperMenuOpen && selGeom(sel).targetMenu.contains(app.pointerX, app.pointerY)) return;
    if (app.pointerX < kMainX - 8 && app.pointerY >= sg.navTop && app.pointerY <= sg.navBottom) {  // over the sidebar: scrolls its list
        const double next = std::clamp(sel.navScroll + rows * 44.0, 0.0, sg.navMax);
        if (next != sel.navScroll) { sel.navScroll = next; selectorMotion(app); drawSelector(app); }
        return;
    }
    const int next = std::clamp(sel.scrollRow + rows, 0, maxScrollRow(sel));
    if (next == sel.scrollRow) { if (rows > 0) onlineMaybeMore(app); return; }
    sel.scrollRow = next;
    selectorMotion(app);
    drawSelector(app);
    onlineMaybeMore(app);
}
