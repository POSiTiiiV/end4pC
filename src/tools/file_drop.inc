// Files dragged onto the window from another program (Files, Dolphin): the page that is shown takes them (ToolPage::takesFiles, dropFiles).
// They are always copies as far as the other program is told: nothing is moved.
struct FileDrop {
    std::map<wl_data_offer*, bool> offers;  // what other programs offer (drags and the clipboard), and whether it is a list of files
    wl_data_offer* over = nullptr;          // the drag over the window
    uint32_t serial = 0;
    bool ok = false;                        // ...can be dropped now
    wl_data_offer* reading = nullptr;       // what was dropped, while its list arrives
    ToolPage* page = nullptr;
    int fd = -1;
    std::string data;
    Clock::time_point since;
} fileDrop;

void forgetOffer(wl_data_offer*& offer) {
    if (!offer) return;
    fileDrop.offers.erase(offer);
    wl_data_offer_destroy(offer);
    offer = nullptr;
}
void answerDrag() {
    if (!fileDrop.over) return;
    const auto it = fileDrop.offers.find(fileDrop.over);
    const bool ok = it != fileDrop.offers.end() && it->second && fileDrop.fd < 0 && !g.tabMenu && g.switchT >= 1 && cur().takesFiles();
    if (ok != fileDrop.ok) g.dirty = true;
    fileDrop.ok = ok;
    wl_data_offer_accept(fileDrop.over, fileDrop.serial, ok ? "text/uri-list" : nullptr);
    const uint32_t action = ok ? WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY : WL_DATA_DEVICE_MANAGER_DND_ACTION_NONE;
    if (wl_data_offer_get_version(fileDrop.over) >= 3) wl_data_offer_set_actions(fileDrop.over, action, action);
}
void endDrag() {
    forgetOffer(fileDrop.over);
    if (fileDrop.ok) g.dirty = true;
    fileDrop.ok = false;
}
void finishDrop(bool whole) {
    close(fileDrop.fd);
    fileDrop.fd = -1;
    if (whole && wl_data_offer_get_version(fileDrop.reading) >= 3) wl_data_offer_finish(fileDrop.reading);
    forgetOffer(fileDrop.reading);
    std::vector<std::string> paths;
    if (whole) for (const Dropped& d : parseDropped(fileDrop.data)) if (d.kind == Dropped::File) paths.push_back(d.value);
    fileDrop.data.clear();
    fileDrop.page->dropFiles(paths);
    g.dirty = true;
}
void readDrop() {
    char buf[4096];
    while (true) {
        const ssize_t n = read(fileDrop.fd, buf, sizeof buf);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0 && errno == EAGAIN) {
            if (Clock::now() - fileDrop.since > std::chrono::seconds(5)) finishDrop(false);  // (the other program hangs)
            return;
        }
        if (n <= 0) { finishDrop(n == 0); return; }
        fileDrop.data.append(buf, static_cast<size_t>(n));
        if (fileDrop.data.size() > (1u << 20)) { finishDrop(false); return; }
    }
}

const wl_data_offer_listener kDataOfferListener = {
    [](void*, wl_data_offer* offer, const char* mime) { if (!std::strcmp(mime, "text/uri-list")) fileDrop.offers[offer] = true; },
    [](void*, wl_data_offer*, uint32_t) {},
    [](void*, wl_data_offer*, uint32_t) {},
};
const wl_data_device_listener kDataDeviceListener = {
    .data_offer = [](void*, wl_data_device*, wl_data_offer* offer) {
        fileDrop.offers[offer] = false;
        wl_data_offer_add_listener(offer, &kDataOfferListener, nullptr);
    },
    .enter = [](void*, wl_data_device*, uint32_t serial, wl_surface*, wl_fixed_t, wl_fixed_t, wl_data_offer* offer) {
        fileDrop.over = offer;
        fileDrop.serial = serial;
        answerDrag();
    },
    .leave = [](void*, wl_data_device*) { endDrag(); },
    .motion = [](void*, wl_data_device*, uint32_t, wl_fixed_t, wl_fixed_t) { answerDrag(); },
    .drop = [](void*, wl_data_device*) {
        int fds[2];
        if (!fileDrop.ok || pipe2(fds, O_CLOEXEC | O_NONBLOCK) != 0) { endDrag(); return; }
        wl_data_offer_receive(fileDrop.over, "text/uri-list", fds[1]);
        close(fds[1]);
        fileDrop.fd = fds[0];
        fileDrop.since = Clock::now();
        fileDrop.page = &cur();
        fileDrop.reading = std::exchange(fileDrop.over, nullptr);
        endDrag();
    },
    .selection = [](void*, wl_data_device*, wl_data_offer* offer) { forgetOffer(offer); },  // (the clipboard: read with wl-paste)
};

void drawDropTarget(cairo_t* cr) {
    if (!fileDrop.ok) return;
    const Rect r = contentRect();
    rrect(cr, r.x + 2, r.y + 2, r.w - 4, r.h - 4, 26);
    src(cr, g.color("primary"), 0.14);
    cairo_fill_preserve(cr);
    src(cr, g.color("primary"));
    cairo_set_line_width(cr, 4);
    cairo_stroke(cr);
}
