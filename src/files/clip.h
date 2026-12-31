// The clipboard of Files. Files that are copied or cut can be pasted in any program (Dolphin, Nautilus, a browser, a chat), and theirs can be pasted here,
// with "cut" understood on both sides. A picture or a text on the clipboard can be pasted as a new file. Included once by window.h, before dnd.h.
#pragma once

const char* const kUriList = "text/uri-list";
const char* const kGnomeFiles = "x-special/gnome-copied-files";     // "copy" or "cut", then the addresses
const char* const kKdeCut = "application/x-kde-cutselection";       // "1" when the files were cut

// Hands `data` to the program at the other end. A slow or abandoned reader must not block the Wayland event loop.
void sendData(int fd, std::string text) {
    const int flags = fcntl(fd, F_GETFL);
    if (flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0) { close(fd); return; }
    std::thread([fd, data = std::move(text)] {
        const auto deadline = Clock::now() + std::chrono::seconds(10);
        for (size_t done = 0; done < data.size();) {
            const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now()).count();
            if (left <= 0) break;
            const ssize_t n = write(fd, data.data() + done, data.size() - done);
            if (n < 0 && errno == EINTR) continue;
            if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
                pollfd p{fd, POLLOUT, 0};
                const int ready = poll(&p, 1, static_cast<int>(left));
                if (ready > 0 && (p.revents & POLLOUT) && !(p.revents & (POLLERR | POLLHUP))) continue;
                if (ready < 0 && errno == EINTR) continue;
                break;
            }
            if (n <= 0) break;
            done += static_cast<size_t>(n);
        }
        close(fd);
    }).detach();
}

std::string clipData(const std::string& mime) {
    if (mime == kKdeCut) return g.clipCut ? "1" : "0";
    std::string out = mime == kGnomeFiles ? g.clipCut ? "cut" : "copy" : "";
    for (const std::string& path : g.clip) {
        if (mime == kUriList) out += uriEncode(path) + "\r\n";
        else out += (out.empty() ? "" : "\n") + (mime == kGnomeFiles ? uriEncode(path) : path);
    }
    return out;
}
void dropClip() { g.clip.clear(); g.cutPaths.clear(); g.dirty = true; }
const wl_data_source_listener kClipListener = {
    [](void*, wl_data_source*, const char*) {},
    [](void*, wl_data_source* source, const char* mime, int32_t fd) { if (source == g.clipSource) sendData(fd, clipData(mime)); else close(fd); },
    [](void*, wl_data_source* source) {  // something else was copied
        if (source == g.clipSource) { g.clipSource = nullptr; dropClip(); }
        wl_data_source_destroy(source);
    },
    [](void*, wl_data_source*) {}, [](void*, wl_data_source*) {}, [](void*, wl_data_source*, uint32_t) {}};

void clearClipboard() {
    if (g.dd) wl_data_device_set_selection(g.dd, nullptr, g.inputSerial);
    if (g.clipSource) wl_data_source_destroy(std::exchange(g.clipSource, nullptr));
    dropClip();
}
void copySelection(bool cut) {
    auto paths = selectedPaths();
    if (paths.empty()) return;
    g.clip = std::move(paths);
    g.clipCut = cut;
    g.cutPaths = cut ? std::set<std::string>(g.clip.begin(), g.clip.end()) : std::set<std::string>{};
    if (g.ddm && g.dd) {
        g.clipSource = wl_data_device_manager_create_data_source(g.ddm);  // (the one before is told that it is over, and goes)
        wl_data_source_add_listener(g.clipSource, &kClipListener, nullptr);
        for (const char* mime : {kUriList, kGnomeFiles, kKdeCut, "text/plain;charset=utf-8", "text/plain", "UTF8_STRING"}) wl_data_source_offer(g.clipSource, mime);
        wl_data_device_set_selection(g.dd, g.clipSource, g.inputSerial);
    }
    say(std::to_string(g.clip.size()) + " · " + (cut ? i18n::tr("Ready to move") : i18n::tr("Ready to copy")));
}

// What the clipboard of another program holds that can be pasted here: "" for nothing.
std::string clipOffers() {
    const auto offer = g.offers.find(g.selOffer);
    if (!g.selOffer || offer == g.offers.end()) return "";
    for (const char* mime : {kGnomeFiles, kUriList, "image/png", "image/jpeg", "image/webp", "image/gif", "image/svg+xml", "text/plain;charset=utf-8", "UTF8_STRING", "text/plain"})
        if (offer->second.mimes.count(mime)) return mime;
    return "";
}
bool clipHasFiles() { const std::string mime = clipOffers(); return !g.clip.empty() || mime == kGnomeFiles || mime == kUriList; }
bool canPaste() { return !inTrash() && !showsRecent() && (!g.clip.empty() || !clipOffers().empty()); }

std::shared_ptr<Fd> receiveClip(const char* mime) {
    int fds[2];
    if (!g.selOffer || pipe2(fds, O_CLOEXEC) != 0) return nullptr;
    wl_data_offer_receive(g.selOffer, mime, fds[1]);
    close(fds[1]);
    wl_display_flush(g.display);
    return std::make_shared<Fd>(fds[0]);
}
void pasteTo(const std::string& folder, Op link) {
    if (inTrash() || showsRecent()) return;
    if (!g.clip.empty()) {
        if (link == Op::Link) { work(Op::Link, g.clip, folder, "Create Link"); return; }
        work(g.clipCut ? Op::Move : Op::Copy, g.clip, folder, g.clipCut ? "Move" : "Copy");
        if (g.clipCut) clearClipboard();
        return;
    }
    const std::string mime = clipOffers();
    if (mime.empty()) return;
    if (mime == kGnomeFiles || mime == kUriList) {
        Job j{Op::PasteFiles, {}, folder, {}};
        j.undo.label = "Paste";
        j.data = receiveClip(mime.c_str());
        if (mime == kUriList && g.offers[g.selOffer].mimes.count(kKdeCut)) j.action = receiveClip(kKdeCut);
        if (j.data) g.worker.submit(std::move(j));
        return;
    }
    const size_t slash = mime.find('/');
    const std::string ext = mime.rfind("image/", 0) != 0 ? "txt" : mime == "image/svg+xml" ? "svg" : mime == "image/jpeg" ? "jpg" : mime.substr(slash + 1);
    openDialog(Dlg::PasteData, std::string(i18n::tr(ext == "txt" ? "Pasted text" : "Pasted image")) + "." + ext, folder);
}
void pasteData(const std::string& name) {
    const std::string mime = clipOffers();
    Job j{Op::PasteData, {}, (fs::path(g.dialogTarget) / name).string(), {}};
    j.undo.label = "Paste";
    if (!mime.empty()) j.data = receiveClip(mime.c_str());
    if (j.data) g.worker.submit(std::move(j));
}
void clipOffered(wl_data_offer* offer) {
    if (g.selOffer && g.selOffer != offer) { g.offers.erase(g.selOffer); wl_data_offer_destroy(g.selOffer); }
    g.selOffer = offer;
    g.dirty = true;
}
// A window that closes takes its clipboard with it, so copied files are handed to wl-copy (files that were cut are not: they would come back as copies).
void keepClip() {
    if (g.clipSource && !g.clipCut && !g.clip.empty()) g.worker.copyText(clipData(kUriList), kUriList);
}
