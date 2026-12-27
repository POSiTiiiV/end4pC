// Dashboard > Shelf: files, links and texts parked for a while. They come by drag and drop (on the closed notch too) or with Ctrl+V and leave by
// dragging them out. Only paths are kept (state folder, shelf.txt): the files themselves are never copied, moved or deleted.
struct ShelfItem { Dropped::Kind kind; std::string value; bool selected = false; };
struct ShelfFile { bool missing = false, dir = false, regular = false; int64_t size = 0; time_t mtime = 0; };  // what the disk says about a path
struct Shelf {
    std::vector<ShelfItem> items, undo;
    bool loaded = false, looking = false, over = false, pressed = false, dropped = false;
    std::map<std::string, ShelfFile> files;
    std::map<std::string, cairo_surface_t*> thumbs;  // null: it has none
    Clock::time_point undoAt{}, lookAt{}, closeAt{}, saidAt{};
    int said = -1;  // the button that answers for a moment ("Copied")
    double scroll = 0, pressX = 0, pressY = 0;
    int shares = 0;
    // drag and drop
    wl_data_device_manager* ddm = nullptr;
    wl_data_device* device = nullptr;
    std::map<wl_data_offer*, std::set<std::string>> offers;
    wl_data_offer* offer = nullptr;       // over one of our surfaces now
    uint32_t offerSerial = 0, action = 0;
    std::string mime;
    wl_surface *under = nullptr, *icon = nullptr;
    wl_data_source* source = nullptr;     // what is being dragged out
    std::map<wl_data_source*, std::pair<std::string, std::string>> payloads;  // the addresses and the text of a drag, until its target has read them
};
Shelf g_shelf;
enum { ShPaste = 1, ShCopy, ShClear, ShRemove, ShUndo, ShItem = 1000 };
enum { ShBody = 0, ShCheck, ShDrop, ShFolder, ShPath, ShPhone };
constexpr double kShW = 780, kShH = 364, kShTop = 52, kShCw = 186, kShCh = 150, kShGap = 12, kShThumbW = kShCw - 16, kShThumbH = 88;
constexpr size_t kShMax = 500, kShThumbs = 120;  // shortcut: only the first 120 have a picture (240 KB each), load what is in sight if shelves get that long

std::string shelfPath() { return stateDir() + "/shelf.txt"; }
void shelfLoad() {
    if (std::exchange(g_shelf.loaded, true)) return;
    std::ifstream in(shelfPath());
    for (std::string line; std::getline(in, line) && g_shelf.items.size() < kShMax;) {
        const size_t sp = line.find(' ');
        if (sp == std::string::npos) continue;
        const std::string kind = line.substr(0, sp), value = percentDecode(line.substr(sp + 1));
        if (kind == "file" && !value.empty() && value[0] == '/') g_shelf.items.push_back({Dropped::File, value});
        else if (kind == "link" && value.rfind("http", 0) == 0 && value.find("//") != std::string::npos) g_shelf.items.push_back({Dropped::Link, value});
        else if (kind == "text") g_shelf.items.push_back({Dropped::Text, value});
    }
}
void shelfSave() {
    std::string out;
    for (const ShelfItem& i : g_shelf.items) out += (i.kind == Dropped::File ? "file " : i.kind == Dropped::Link ? "link " : "text ") + uriEncode(i.value).substr(7) + "\n";
    if (!notes_ui::makeDirs(stateDir()) || !notes_ui::writeFileAtomic(shelfPath(), out)) std::fprintf(stderr, "shelf: cannot write %s\n", shelfPath().c_str());
}

cairo_surface_t* shelfThumb(const std::string& path) {  // (in a thread)
    if (cairo_surface_t* s = ::loadCover(path, static_cast<int>(kShThumbW * 2), static_cast<int>(kShThumbH * 2))) return s;
    gchar* uri = g_filename_to_uri(path.c_str(), nullptr, nullptr);  // a video or a document that a file manager has already made a picture of
    if (!uri) return nullptr;
    gchar* md5 = g_compute_checksum_for_string(G_CHECKSUM_MD5, uri, -1);
    cairo_surface_t* s = nullptr;
    for (const char* size : {"/large/", "/x-large/", "/normal/"})
        if (!s) s = ::loadCover(std::string(g_get_user_cache_dir()) + "/thumbnails" + size + md5 + ".png", static_cast<int>(kShThumbW * 2), static_cast<int>(kShThumbH * 2));
    g_free(md5);
    g_free(uri);
    return s;
}
// Asks the disk about every file of the shelf in a thread (a network folder can be slow): is it there, how big, and its picture.
void shelfLook() {
    Shelf& S = g_shelf;
    S.lookAt = Clock::now();
    if (S.looking) return;
    std::vector<std::pair<std::string, time_t>> ask;  // the path, and the time of the picture there is already
    for (const ShelfItem& i : S.items) if (i.kind == Dropped::File) ask.emplace_back(i.value, S.thumbs.count(i.value) ? S.files[i.value].mtime : -1);
    if (ask.empty()) return;
    S.looking = true;
    std::thread([ask] {
        for (size_t k = 0; k < ask.size(); k++) {
            const auto& [path, seen] = ask[k];
            ShelfFile f;
            struct stat st{};
            f.missing = stat(path.c_str(), &st) != 0;
            f.dir = !f.missing && S_ISDIR(st.st_mode);
            f.regular = !f.missing && S_ISREG(st.st_mode);
            f.size = st.st_size;
            f.mtime = f.missing ? 0 : st.st_mtime;
            const bool draw = k < kShThumbs && f.regular && f.mtime != seen;
            cairo_surface_t* thumb = draw ? shelfThumb(path) : nullptr;
            dashPost([path = path, f, draw, thumb](App&) {
                Shelf& S = g_shelf;
                if (!g_dash.showing) { if (thumb) cairo_surface_destroy(thumb); return; }  // (closed in the meantime)
                ShelfFile& was = S.files[path];
                if (draw || was.missing != f.missing || was.size != f.size) g_dash.dirty = true;
                was = f;
                if (!draw) return;
                cairo_surface_t*& slot = S.thumbs[path];
                if (slot) cairo_surface_destroy(slot);
                slot = thumb;
            });
        }
        dashPost([](App&) { g_shelf.looking = false; });
    }).detach();
}
void shelfAdd(const std::vector<Dropped>& what) {
    Shelf& S = g_shelf;
    shelfLoad();
    for (const Dropped& d : what) {
        const std::string value = d.kind == Dropped::File ? d.value : notes_ui::validUtf8(d.value);
        std::erase_if(S.items, [&](const ShelfItem& i) { return i.kind == d.kind && i.value == value; });
        if (S.items.size() < kShMax) S.items.insert(S.items.begin() + std::min<std::ptrdiff_t>(&d - what.data(), std::ssize(S.items)), {d.kind, value});
    }
    if (what.empty()) return;
    S.scroll = 0;
    S.undo.clear();
    shelfSave();
    shelfLook();
    g_dash.dirty = true;
}
void shelfSay(int id) { g_shelf.said = id; g_shelf.saidAt = Clock::now(); g_dash.dirty = true; }
void shelfPaste() {
    std::thread([] {
        const std::string got = captureArgv({"sh", "-c", "if wl-paste -l | grep -qx text/uri-list; then wl-paste -n -t text/uri-list; else wl-paste -n -t text; fi"});
        const std::vector<Dropped> what = got.size() < (1u << 20) ? parseDropped(got) : std::vector<Dropped>{};
        dashPost([what](App&) { if (what.empty()) shelfSay(ShPaste); else shelfAdd(what); });
    }).detach();
}

std::string shelfName(const ShelfItem& i) {
    if (i.kind == Dropped::File) return notes_ui::validUtf8(std::filesystem::path(i.value).filename().string());
    if (i.kind == Dropped::Text) return notes_ui::validUtf8(i.value.substr(0, 400));
    const std::string rest = i.value.substr(i.value.find("//") + 2);
    return rest.rfind("www.", 0) == 0 ? rest.substr(4) : rest;
}
std::vector<const ShelfItem*> shelfPicked() {  // the selection; without one, everything
    std::vector<const ShelfItem*> out;
    for (const ShelfItem& i : g_shelf.items) if (i.selected) out.push_back(&i);
    if (out.empty()) for (const ShelfItem& i : g_shelf.items) out.push_back(&i);
    return out;
}
int shelfSelected() { return static_cast<int>(std::count_if(g_shelf.items.begin(), g_shelf.items.end(), [](const ShelfItem& i) { return i.selected; })); }
// As addresses (for a file manager) and as plain text (for everything else).
std::pair<std::string, std::string> shelfPayload(const std::vector<const ShelfItem*>& items) {
    std::string uris, text;
    for (const ShelfItem* i : items) {
        if (i->kind == Dropped::File && g_shelf.files[i->value].missing) continue;
        if (i->kind != Dropped::Text) uris += (i->kind == Dropped::File ? uriEncode(i->value) : i->value) + "\r\n";
        text += (text.empty() ? "" : "\n") + i->value;
    }
    return {uris, text};
}
void shelfCopy() {
    const auto items = shelfPicked();
    const std::pair<std::string, std::string> data = shelfPayload(items);
    const std::string &uris = data.first, &text = data.second;
    shelfSay(ShCopy);
    if (std::all_of(items.begin(), items.end(), [](const ShelfItem* i) { return i->kind == Dropped::File; })) {  // (a file manager pastes the files)
        if (!uris.empty()) std::thread([uris] { captureArgv({"sh", "-c", "exec wl-copy -t text/uri-list >/dev/null"}, uris); }).detach();
    } else copyToClipboard(text);
}
template <class F> void shelfRemove(F which) {
    Shelf& S = g_shelf;
    S.undo = S.items;
    S.undoAt = Clock::now();
    S.said = -1;
    std::erase_if(S.items, which);
    shelfSave();
}

// A QR code to a server that has only this file and ends with the card.
void shelfSend(const std::string& path) {
    int in[2], out[2];
    if (pipe2(in, O_CLOEXEC) != 0) return;
    if (pipe2(out, O_CLOEXEC) != 0) { close(in[0]); close(in[1]); return; }
    const std::string script = assetsDir() + "/../scripts/share_file.py";
    const pid_t pid = fork();
    if (pid == 0) {
        childSignalReset();
        dup2(in[0], STDIN_FILENO);
        dup2(out[1], STDOUT_FILENO);
        dup2(open("/dev/null", O_RDWR), STDERR_FILENO);
        execlp("python3", "python3", "-I", script.c_str(), path.c_str(), nullptr);
        _exit(127);
    }
    close(in[0]);
    close(out[1]);
    if (pid < 0) { close(in[1]); close(out[0]); return; }
    const int id = ++g_shelf.shares, hold = in[1];
    std::thread([id, hold, from = out[0], name = notes_ui::validUtf8(std::filesystem::path(path).filename().string())] {
        std::string url;
        char c;
        while (read(from, &c, 1) == 1 && c != '\n') url += c;
        dashPost([id, hold, url, name](App& app) {
            if (url.empty() || id != g_shelf.shares) {
                close(hold);
                if (url.empty()) runDetached({"notify-send", "-a", "end4pC", i18n::tr("Send to phone"), i18n::tr("This computer is not in a network")});
                return;
            }
            openQrCard(app, url);
            if (!app.qr.surface) { close(hold); return; }
            app.qr.share = hold;
            app.qr.name = name;
            retractIslandCard(app);
        });
        while (read(from, &c, 1) > 0) {}
        close(from);
        dashPost([id](App& app) { if (id == g_shelf.shares && app.qr.share >= 0) closeQrCard(app); });  // (its time is over)
    }).detach();
}

// ---- drag and drop ------------------------------------------------------------------------------------------------------------------------
void shelfDragEnd(App& app) {
    Shelf& S = g_shelf;
    S.source = nullptr;
    if (S.icon) { wl_surface_destroy(S.icon); S.icon = nullptr; }
    g_dash.dnd = false;
    g_dash.dirty = true;
    syncCatcher(app);
}
void onShelfSourceSend(void*, wl_data_source* source, const char* mime, int32_t fd) {
    const auto it = g_shelf.payloads.find(source);
    if (it == g_shelf.payloads.end()) { close(fd); return; }
    std::thread([fd, data = std::strcmp(mime, "text/uri-list") == 0 ? it->second.first : it->second.second] {  // (a slow reader must not stop the shell)
        fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
        const auto end = Clock::now() + std::chrono::seconds(10);
        for (size_t done = 0; done < data.size() && Clock::now() < end;) {
            pollfd p{fd, POLLOUT, 0};
            if (poll(&p, 1, 1000) > 0 && (p.revents & (POLLERR | POLLHUP))) break;
            const ssize_t n = write(fd, data.data() + done, data.size() - done);
            if (n > 0) done += static_cast<size_t>(n);
            else if (errno != EAGAIN && errno != EINTR) break;
        }
        close(fd);
    }).detach();
}
void onShelfSourceDone(void* d, wl_data_source* source) {  // taken, or let go where nothing takes it
    if (source == g_shelf.source) shelfDragEnd(*static_cast<App*>(d));
    g_shelf.payloads.erase(source);
    wl_data_source_destroy(source);
}
const wl_data_source_listener kShelfSource = {[](void*, wl_data_source*, const char*) {}, onShelfSourceSend, onShelfSourceDone,
    [](void* d, wl_data_source* source) { if (source == g_shelf.source) shelfDragEnd(*static_cast<App*>(d)); }, onShelfSourceDone, [](void*, wl_data_source*, uint32_t) {}};

void shelfDragOut(App& app, const ShelfItem& item) {
    Shelf& S = g_shelf;
    if (!S.device || S.source || !app.ic.surface) return;
    const auto items = item.selected ? shelfPicked() : std::vector<const ShelfItem*>{&item};
    auto data = shelfPayload(items);
    if (data.second.empty()) return;
    S.source = wl_data_device_manager_create_data_source(S.ddm);
    wl_data_source_add_listener(S.source, &kShelfSource, &app);
    if (!data.first.empty()) wl_data_source_offer(S.source, "text/uri-list");
    for (const char* mime : {"text/plain;charset=utf-8", "text/plain", "UTF8_STRING"}) wl_data_source_offer(S.source, mime);
    if (wl_data_source_get_version(S.source) >= 3) wl_data_source_set_actions(S.source, WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY);  // (never a move: the file stays where it is)
    S.payloads[S.source] = std::move(data);

    S.icon = wl_compositor_create_surface(app.compositor);
    const std::string label = items.size() == 1 ? shelfName(item) : std::to_string(items.size()) + " " + i18n::tr("items");
    hidpi::Frame f;
    if (hidpi::begin(f, 236, 58, 1, "end4pC-shelf-drag")) {
        cairo_t* cr = mkcr(f.surface);
        PangoLayout* L = pango_cairo_create_layout(cr);
        DashCtx X{app, cr, L, 236, 58};
        const double w = std::min(222.0, clkTextWidth(L, label, 13, true) + 56.0);
        X.card(14, 14, w, 44, "primary", 22);
        drawIcon(cr, items.size() > 1 ? "documents" : item.kind == Dropped::File ? "file" : item.kind == Dropped::Link ? "link" : "text", 27, 26, 20, app.color("on_primary"));
        dashLine(X, label, 13, true, 54, 36, w - 54, "on_primary");
        g_object_unref(L);
        cairo_destroy(cr);
        if (wl_buffer* b = hidpi::buffer(f, app.shm)) {
            wl_buffer_add_listener(b, &kBufferListener, nullptr);
            wl_surface_attach(S.icon, b, 0, 0);
            wl_surface_damage(S.icon, 0, 0, 236, 58);
        }
    }
    wl_data_device_start_drag(S.device, S.source, app.ic.surface, S.icon, g_dash.serial);
    wl_surface_commit(S.icon);
    g_dash.dnd = true;
    g_dash.dragId = app.ic.pressed = app.ic.hover = -1;  // (the compositor keeps the release of the button for itself)
    S.pressed = false;
    syncCatcher(app);
}

// Something is dragged over the bar or the card: over the notch the dashboard opens on this tab, over the card it can be dropped.
void shelfOver(App& app, double x, double y) {
    Shelf& S = g_shelf;
    if (!S.offer) return;
    bool ok = false;
    if (!S.source && !S.mime.empty()) {
        if (Bar* bar = barForSurface(app, S.under)) {
            toBarCoords(*bar, x, y);
            if (hitTest(*bar, x, y) == HitIsland) {
                if (!dashShows("shelf") || popIsOut(app.ic.anim)) dashOpen(app, "shelf", bar);
                ok = dashShows("shelf");
            }
        } else if (app.ic.surface && S.under == app.ic.surface) {
            if (app.ic.exp.contains(x, y) && !dashShows("shelf")) dashOpen(app, "shelf", nullptr);
            ok = app.ic.exp.contains(x, y) && dashShows("shelf");
        }
    }
    if (ok) S.closeAt = {};
    if (ok != S.over) g_dash.dirty = true;
    S.over = ok;
    if (ok && !g_dash.dnd) { g_dash.dnd = true; syncCatcher(app); }
    wl_data_offer_accept(S.offer, S.offerSerial, ok ? S.mime.c_str() : nullptr);
    if (wl_data_offer_get_version(S.offer) >= 3) {
        const uint32_t action = ok ? WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY : WL_DATA_DEVICE_MANAGER_DND_ACTION_NONE;
        wl_data_offer_set_actions(S.offer, action, action);
    }
}
void shelfForget(wl_data_offer* offer) {
    if (!offer) return;
    g_shelf.offers.erase(offer);
    wl_data_offer_destroy(offer);
}
void shelfLeft() {
    Shelf& S = g_shelf;
    S.offer = nullptr;
    S.under = nullptr;
    if (std::exchange(S.over, false)) g_dash.dirty = true;
    if (S.source || !g_dash.dnd) return;
    S.closeAt = Clock::now() + std::chrono::milliseconds(700);  // (the drag went on somewhere else: the card it opened goes too. The way from the notch to the card is a leave as well)
}
void onShelfDrop(void*, wl_data_device*) {
    Shelf& S = g_shelf;
    wl_data_offer* offer = S.offer;
    if (!offer) return;
    int fds[2];
    if (!S.over || pipe2(fds, O_CLOEXEC) != 0) { shelfForget(offer); shelfLeft(); return; }
    wl_data_offer_receive(offer, S.mime.c_str(), fds[1]);
    close(fds[1]);
    S.offer = nullptr;
    S.over = false;
    S.dropped = true;
    std::thread([fd = fds[0], offer, finish = S.action != 0] {
        std::string data;
        char buf[8192];
        const auto end = Clock::now() + std::chrono::seconds(10);
        for (pollfd p{fd, POLLIN, 0}; Clock::now() < end && data.size() < (1u << 20);) {
            if (poll(&p, 1, 500) <= 0) continue;
            const ssize_t n = read(fd, buf, sizeof buf);
            if (n <= 0) break;
            data.append(buf, static_cast<size_t>(n));
        }
        close(fd);
        const std::vector<Dropped> what = data.size() < (1u << 20) ? parseDropped(data) : std::vector<Dropped>{};
        dashPost([what, offer, finish](App& app) {
            if (finish && wl_data_offer_get_version(offer) >= 3) wl_data_offer_finish(offer);
            shelfForget(offer);
            g_dash.dnd = g_shelf.dropped = false;
            shelfAdd(what);
            syncCatcher(app);
        });
    }).detach();
    g_dash.dirty = true;
}
const wl_data_offer_listener kShelfOffer = {
    [](void*, wl_data_offer* o, const char* mime) { g_shelf.offers[o].insert(mime); }, [](void*, wl_data_offer*, uint32_t) {},
    [](void*, wl_data_offer* o, uint32_t action) { if (o == g_shelf.offer) g_shelf.action = action; }};
const wl_data_device_listener kShelfDevice = {
    [](void*, wl_data_device*, wl_data_offer* o) { g_shelf.offers[o]; wl_data_offer_add_listener(o, &kShelfOffer, nullptr); },
    [](void* d, wl_data_device*, uint32_t serial, wl_surface* surface, wl_fixed_t x, wl_fixed_t y, wl_data_offer* o) {
        Shelf& S = g_shelf;
        S.offer = o;
        S.offerSerial = serial;
        S.action = 0;
        S.under = surface;
        S.mime.clear();
        for (const char* mime : {"UTF8_STRING", "text/plain", "text/plain;charset=utf-8", "text/uri-list"}) if (o && S.offers[o].count(mime)) S.mime = mime;
        shelfOver(*static_cast<App*>(d), wl_fixed_to_double(x), wl_fixed_to_double(y));
    },
    [](void*, wl_data_device*) { shelfForget(g_shelf.offer); if (!g_shelf.dropped) shelfLeft(); },
    [](void* d, wl_data_device*, uint32_t, wl_fixed_t x, wl_fixed_t y) { shelfOver(*static_cast<App*>(d), wl_fixed_to_double(x), wl_fixed_to_double(y)); },
    onShelfDrop,
    [](void*, wl_data_device*, wl_data_offer* o) { shelfForget(o); }};  // (the clipboard is read with wl-paste)
void shelfDndBind(App& app, wl_data_device_manager* ddm) {
    Shelf& S = g_shelf;
    if (ddm) S.ddm = ddm;
    if (!S.ddm || !app.seat || S.device) return;
    S.device = wl_data_device_manager_get_data_device(S.ddm, app.seat);
    wl_data_device_add_listener(S.device, &kShelfDevice, &app);
}

// ---- the tab --------------------------------------------------------------------------------------------------------------------------------
double shelfMaxScroll() { return std::max(0.0, std::ceil(g_shelf.items.size() / 4.0) * (kShCh + kShGap) - kShGap - (kShH - kShTop)); }
const char* shelfFileIcon(const ShelfItem& i, const ShelfFile& f) {
    if (f.missing) return "file-corrupted";
    if (f.dir) return "folder";
    const std::string ext = lowerCopy(std::filesystem::path(i.value).extension().string());
    const auto is = [&](const char* list) { return !ext.empty() && std::strstr(list, (ext + " ").c_str()); };
    return is(".mp3 .flac .ogg .opus .m4a .wav ") ? "music-note" : is(".mp4 .mkv .webm .mov .avi ") ? "video-library" : is(".zip .7z .tar .gz .xz .zst .rar ") ? "archive"
         : is(".png .jpg .jpeg .webp .gif .svg .avif .bmp ") ? "gallery" : is(".c .cpp .h .py .js .ts .rs .go .sh .json .html .css .lua .toml .yaml ") ? "code-file" : is(".pdf .txt .md .odt .docx .doc ") ? "document-text" : "file";
}
void shelfCard(DashCtx& X, size_t k, double x, double y) {
    Shelf& S = g_shelf;
    const ShelfItem& i = S.items[k];
    const int id = ShItem + static_cast<int>(k) * 10;
    const bool hot = !S.source && X.app.ic.hover >= id && X.app.ic.hover < id + 10, picking = shelfSelected() > 0;
    const auto hit = [&](int part, double hx, double hy, double w, double h) {  // (only what the list shows of it)
        const double top = std::max(hy, kShTop), bottom = std::min(hy + h, kShH);
        if (bottom > top) X.hit(id + part, hx, top, w, bottom - top);
    };
    hit(ShBody, x, y, kShCw, kShCh);
    X.card(x, y, kShCw, kShCh, i.selected ? "secondary_container" : hot ? "surface_container_highest" : "surface_container_high", 24);
    const ShelfFile f = i.kind == Dropped::File ? S.files[i.value] : ShelfFile{};
    const double tx = x + 8, ty = y + 8;
    const char* tone = i.kind == Dropped::Link ? "primary_container" : i.kind == Dropped::Text ? "tertiary_container" : f.missing ? "error_container" : "secondary_container";
    const std::string ink = std::string("on_") + tone;
    const auto thumb = S.thumbs.find(i.value);
    cairo_save(X.cr);
    roundedRect(X.cr, tx, ty, kShThumbW, kShThumbH, 18);
    cairo_clip(X.cr);
    if (i.kind == Dropped::File && !f.missing && thumb != S.thumbs.end() && thumb->second) {
        cairo_translate(X.cr, tx, ty);
        cairo_scale(X.cr, 0.5, 0.5);
        cairo_set_source_surface(X.cr, thumb->second, 0, 0);
        cairo_paint(X.cr);
    } else {
        setSource(X.cr, X.app.color(i.selected && std::strcmp(tone, "secondary_container") == 0 ? "surface_container_high" : tone));
        cairo_paint(X.cr);
        if (i.kind == Dropped::Text) {
            pango_layout_set_width(X.L, static_cast<int>((kShThumbW - 24) * PANGO_SCALE));
            pango_layout_set_height(X.L, -4);
            pango_layout_set_wrap(X.L, PANGO_WRAP_WORD_CHAR);
            pango_layout_set_ellipsize(X.L, PANGO_ELLIPSIZE_END);
            X.text(shelfName(i), 12, false, tx + 12, ty + kShThumbH / 2, ink.c_str());
            pango_layout_set_width(X.L, -1);
            pango_layout_set_height(X.L, -1);
            pango_layout_set_ellipsize(X.L, PANGO_ELLIPSIZE_NONE);
        } else drawIcon(X.cr, i.kind == Dropped::Link ? "link" : shelfFileIcon(i, f), tx + kShThumbW / 2 - 20, ty + kShThumbH / 2 - (hot ? 34 : 20), 40, X.app.color(i.selected ? "on_surface" : ink.c_str()), true);
    }
    cairo_restore(X.cr);
    const char* over = X.hot(id + ShFolder) ? "Show in Fil3s" : X.hot(id + ShPath) ? (i.kind == Dropped::File ? "Copy path" : "Copy") : X.hot(id + ShPhone) ? "Send to phone" : X.hot(id + ShDrop) ? "Remove" : X.hot(id + ShCheck) ? "Select" : nullptr;
    const char* on = i.selected ? "on_secondary_container" : "on_surface";
    std::string name = i.kind == Dropped::Text ? std::string(i18n::tr("Text")) : shelfName(i), sub;
    if (S.said == id + ShPath) sub = i18n::tr("Copied");
    else if (S.said == id + ShPhone) sub = i18n::tr("Sent");
    else if (over) sub = i18n::tr(over);
    else if (i.kind == Dropped::Link) sub = i18n::tr("Link");
    else if (i.kind == Dropped::Text) sub = std::to_string(g_utf8_strlen(i.value.c_str(), static_cast<gssize>(i.value.size()))) + " " + i18n::tr("characters");
    else if (f.missing) sub = i18n::tr("Missing");
    else if (f.dir) sub = i18n::tr("Folder");
    else if (gchar* size = g_format_size(static_cast<guint64>(f.size))) { sub = size; g_free(size); }
    dashLine(X, name, 13, true, x + 14, y + 113, kShCw - 28, on, f.missing ? 0.6 : 1);
    dashLine(X, sub, 12, false, x + 14, y + 132, kShCw - 28, f.missing && !over ? "error" : over ? "primary" : i.selected ? on : "on_surface_variant");
    const auto disc = [&](int part, const char* icon, double cx, double cy, double d, bool filled) {
        hit(part, cx, cy, d, d);
        const bool h = X.hot(id + part);
        roundedRect(X.cr, cx, cy, d, d, d / 2);
        setSource(X.cr, X.app.color(filled ? "primary" : h ? "primary_container" : "surface_container"), filled || h ? 1 : 0.92);
        cairo_fill(X.cr);
        const int sz = static_cast<int>(d * 0.58);
        if (icon) drawIcon(X.cr, icon, cx + (d - sz) / 2, cy + (d - sz) / 2, sz, X.app.color(filled ? "on_primary" : h ? "on_primary_container" : "on_surface"));
    };
    if (hot || picking) {
        disc(ShCheck, nullptr, tx + 6, ty + 6, 24, i.selected);
        if (i.selected) drawIcon(X.cr, "check-read", tx + 10, ty + 10, 16, X.app.color("on_primary"));
        else { roundedRect(X.cr, tx + 12, ty + 12, 12, 12, 6); setSource(X.cr, X.app.color("on_surface_variant"), 0.45); cairo_fill(X.cr); }
    }
    if (!hot) return;
    disc(ShDrop, "trash-bin-minimalistic", tx + kShThumbW - 32, ty + 6, 26, false);
    std::vector<std::pair<int, const char*>> acts;
    if (i.kind == Dropped::File && !f.missing) acts.push_back({ShFolder, "folder-open"});
    acts.push_back({ShPath, "copy"});
    if (f.regular) acts.push_back({ShPhone, "smartphone"});
    double ax = tx + (kShThumbW - acts.size() * 40.0 + 8) / 2;
    for (const auto& [part, icon] : acts) { disc(part, icon, ax, ty + kShThumbH - 38, 32, false); ax += 40; }
}
void dashShelfPaint(DashCtx& X) {
    Shelf& S = g_shelf;
    const int n = static_cast<int>(S.items.size()), sel = shelfSelected();
    const std::string paste = i18n::tr(S.said == ShPaste ? "Nothing to paste" : "Paste");
    if (!n || S.over) {
        X.card(0, 0, kShW, kShH, S.over ? "primary_container" : "surface_container_high", 28);
        dashEmpty(X, S.over ? "inbox-in" : "inbox", i18n::tr(S.over ? "Drop it here" : "Park files here"), i18n::tr(S.over ? "It stays where it is, the shelf only remembers it" : "Drag files, links or text on the notch, or press Ctrl+V"), 0, kShW, kShH / 2 - 14, S.over ? "on_primary_container" : "on_surface");
        if (!S.over) {
            if (!S.undo.empty()) dashPill(X, ShUndo, "undo-left", i18n::tr("Undo"), kShW / 2 - 40, kShH - 72, 40, true);
            else dashPill(X, ShPaste, "clipboard", paste, kShW / 2 - (S.said == ShPaste ? 82 : 44), kShH - 72, 40, false);
        }
        return;
    }
    int64_t bytes = 0;
    for (const ShelfItem& i : S.items) if (i.kind == Dropped::File && S.files[i.value].regular && (!sel || i.selected)) bytes += S.files[i.value].size;
    const std::string count = std::to_string(sel ? sel : n);
    X.text(count, 30, true, 4, 20, "primary");
    std::string rest = i18n::tr(sel ? "selected" : n == 1 ? "item" : "items");
    if (bytes > 0) if (gchar* size = g_format_size(static_cast<guint64>(bytes))) { rest += std::string("  ·  ") + size; g_free(size); }
    X.text(rest, 14, false, 4 + clkTextWidth(X.L, count, 30, true) + 10, 23, "on_surface_variant");
    double x = kShW;
    if (sel) x -= dashPill(X, ShRemove, "trash-bin-minimalistic", i18n::tr("Remove"), x, 0, 40, false, true) + 8;
    else x -= dashPill(X, ShClear, "broom", i18n::tr("Clear"), x, 0, 40, false, true) + 8;
    x -= dashPill(X, ShCopy, "copy", i18n::tr(S.said == ShCopy ? "Copied" : sel ? "Copy" : "Copy all"), x, 0, 40, false, true) + 8;
    x -= dashPill(X, ShPaste, "clipboard", paste, x, 0, 40, false, true) + 8;
    if (!S.undo.empty()) dashPill(X, ShUndo, "undo-left", i18n::tr("Undo"), x, 0, 40, true, true);
    S.scroll = std::clamp(S.scroll, 0.0, shelfMaxScroll());
    cairo_save(X.cr);
    cairo_rectangle(X.cr, 0, kShTop, kShW, kShH - kShTop);
    cairo_clip(X.cr);
    for (size_t k = 0; k < S.items.size(); k++) {
        const double y = kShTop + static_cast<double>(k / 4) * (kShCh + kShGap) - S.scroll;
        if (y + kShCh > kShTop && y < kShH) shelfCard(X, k, static_cast<double>(k % 4) * (kShCw + kShGap), y);
    }
    cairo_restore(X.cr);
}
void shelfOpen(App& app, const ShelfItem& i) {
    if (i.kind == Dropped::Text) copyToClipboard(i.value);
    else if (i.kind == Dropped::File && g_shelf.files[i.value].missing) return;
    else runDetached({"xdg-open", i.value.c_str()});
    if (!g_dash.pinned) retractIslandCard(app);
}
void dashShelfClick(App& app, int id, double, double, uint32_t button) {
    Shelf& S = g_shelf;
    if (id < ShItem && button != 0x110) return;
    if (id == ShPaste) shelfPaste();
    else if (id == ShCopy) shelfCopy();
    else if (id == ShClear) shelfRemove([](const ShelfItem&) { return true; });
    else if (id == ShRemove) shelfRemove([](const ShelfItem& i) { return i.selected; });
    else if (id == ShUndo) { S.items = std::move(S.undo); S.undo.clear(); shelfSave(); shelfLook(); }
    if (id < ShItem || id >= ShItem + 10 * static_cast<int>(S.items.size())) return;
    ShelfItem& i = S.items[static_cast<size_t>((id - ShItem) / 10)];
    const int part = (id - ShItem) % 10;
    if (part == ShCheck || (part == ShBody && (button == 0x111 || dashMod(app, XKB_MOD_NAME_CTRL)))) i.selected = !i.selected;
    else if (button != 0x110) return;
    else if (part == ShBody) shelfOpen(app, i);
    else if (part == ShDrop) shelfRemove([&](const ShelfItem& o) { return &o == &i; });
    else if (part == ShFolder) { openFil3s(i.value); if (!g_dash.pinned) retractIslandCard(app); }
    else if (part == ShPath) { copyToClipboard(i.value); shelfSay(id); }
    else if (part == ShPhone) std::thread([path = i.value, id] {  // straight to a phone that KDE Connect reaches, else with a QR code
        const std::string name = phoneSend("any", {path});
        dashPost([=](App&) { if (name.empty()) shelfSend(path); else shelfSay(id + ShPhone); });
    }).detach();
}
void dashShelfDrag(App& app, int id, double x, double y, bool done) {
    Shelf& S = g_shelf;
    if (!S.pressed) { S.pressX = x; S.pressY = y; }
    S.pressed = !done;
    const size_t k = static_cast<size_t>((id - ShItem) / 10);
    if (id >= ShItem && k < S.items.size() && !done && std::hypot(x - S.pressX, y - S.pressY) > 8) shelfDragOut(app, S.items[k]);
}
bool dashShelfScroll(App&, int, int dir) {
    if (shelfMaxScroll() <= 0) return false;
    g_shelf.scroll = std::clamp(g_shelf.scroll + dir * (kShCh + kShGap) / 2, 0.0, shelfMaxScroll());
    return true;
}
bool dashShelfKey(App& app, uint32_t key) {
    Shelf& S = g_shelf;
    if (!app.xkbState) return false;
    const xkb_keysym_t sym = xkb_keysym_to_lower(xkb_state_key_get_one_sym(app.xkbState, key + 8));
    const bool ctrl = dashMod(app, XKB_MOD_NAME_CTRL);
    if (ctrl && sym == XKB_KEY_v) shelfPaste();
    else if (ctrl && sym == XKB_KEY_c && !S.items.empty()) shelfCopy();
    else if (ctrl && sym == XKB_KEY_a) for (ShelfItem& i : S.items) i.selected = true;
    else if (ctrl && sym == XKB_KEY_z && !S.undo.empty()) dashShelfClick(app, ShUndo, 0, 0, 0x110);
    else if (key == KEY_DELETE && shelfSelected()) dashShelfClick(app, ShRemove, 0, 0, 0x110);
    else if (key == KEY_ESC && shelfSelected()) for (ShelfItem& i : S.items) i.selected = false;
    else return false;
    return true;
}
bool dashShelfTick(App& app) {
    Shelf& S = g_shelf;
    dashMail(app);
    const auto now = Clock::now();
    if (S.closeAt != Clock::time_point{} && now >= S.closeAt) {
        S.closeAt = {};
        g_dash.dnd = false;
        if (g_dash.pinned) syncCatcher(app); else retractIslandCard(app);
        return true;
    }
    if (now - S.lookAt > std::chrono::seconds(3)) shelfLook();
    if (S.said >= 0 && now - S.saidAt > std::chrono::milliseconds(1500)) { S.said = -1; return true; }
    if (!S.undo.empty() && now - S.undoAt > std::chrono::seconds(8)) { S.undo.clear(); return true; }
    return false;
}
void dashShelfShow(App&, bool on) {
    Shelf& S = g_shelf;
    shelfLoad();
    for (ShelfItem& i : S.items) i.selected = false;
    S.said = -1;
    S.closeAt = {};
    if (!on && !S.source) g_dash.dnd = false;
    S.scroll = 0;
    S.pressed = false;
    if (on) { shelfLook(); return; }
    for (auto& [path, s] : S.thumbs) if (s) cairo_surface_destroy(s);
    S.thumbs.clear();
}
const DashTab kDashShelf{"shelf", "inbox", "Shelf", kShW, kShH, dashShelfPaint, dashShelfClick, dashShelfDrag, dashShelfScroll, dashShelfKey, dashShelfTick, dashShelfShow};
