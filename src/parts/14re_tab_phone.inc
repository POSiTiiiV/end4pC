// Dashboard > Phone: the phones paired with KDE Connect. Battery and network, files and the clipboard to it, its files, ringing it, and its
// notifications. scripts/phone.py does the talking.
struct PhoneInfo { std::string id, name, net; bool near = false, charging = false; int battery = -1, bars = -1; };
struct PhoneNote { std::string phone, id, app, title, text; bool canGo = false; };
struct DashPhone {
    std::vector<PhoneInfo> list;
    std::vector<PhoneNote> notes;
    std::string chosen;  // the id of the one that shows
    bool read = false;
    int first = 0;       // the first notification in sight
    int said = 0;        // the button that has something to say, and what
    std::string saying;
    std::chrono::steady_clock::time_point next{}, saidUntil{};
    std::future<std::string> job;
};
DashPhone g_phone;
constexpr double kPhW = 780, kPhH = 316, kPhLeft = 300, kPhRow = 62, kPhNotesY = 124;
constexpr int kPhRows = 3;
enum { PhFiles = 1, PhClip, PhBrowse, PhRing, PhOther, PhSetup, PhNote = 100, PhGone = 200 };

std::string phoneScript() { return assetsDir() + "/../scripts/phone.py"; }
const PhoneInfo* phoneNow() {
    for (const PhoneInfo& p : g_phone.list) if (p.id == g_phone.chosen) return &p;
    return g_phone.list.empty() ? nullptr : &g_phone.list.front();
}
void phoneSay(int id, const char* what, int ms = 2500) {
    g_phone.said = id;
    g_phone.saying = i18n::tr(what);
    g_phone.saidUntil = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
    g_dash.dirty = true;
}
std::vector<const PhoneNote*> phoneNotes() {
    std::vector<const PhoneNote*> out;
    const PhoneInfo* p = phoneNow();
    for (const PhoneNote& n : g_phone.notes) if (p && n.phone == p->id) out.push_back(&n);
    return out;
}

void phoneTile(DashCtx& X, int id, const char* icon, const char* name, double x, double w) {
    const bool said = g_phone.said == id;
    X.hit(id, x, 0, w, 108);
    X.card(x, 0, w, 108, said ? "primary_container" : X.hot(id) ? "surface_container_highest" : "surface_container_high", X.down(id) ? 18 : 26);
    shapePath(X.cr, id == PhRing ? "Cookie9Sided" : "Circle", x + w / 2 - 25, 14, 50);
    setSource(X.cr, X.app.color(said ? "primary" : "secondary_container"));
    cairo_fill(X.cr);
    drawIcon(X.cr, icon, x + w / 2 - 12, 27, 24, X.app.color(said ? "on_primary" : "on_secondary_container"), true);
    X.textIn(said ? g_phone.saying : i18n::tr(name), 12, true, x + 6, 84, said ? "on_primary_container" : "on_surface", w - 12, 1, 1);
}
void dashPhonePaint(DashCtx& X) {
    DashPhone& P = g_phone;
    const PhoneInfo* p = phoneNow();
    if (!p) {
        X.card(0, 0, kPhW, kPhH, "surface_container_high", 28);
        if (!P.read) return;
        dashEmpty(X, "smartphone", i18n::tr("No phone yet"), i18n::tr("Pair your phone in KDE Connect and it shows up here"), 0, kPhW, kPhH / 2 - 24);
        const double w = clkTextWidth(X.L, i18n::tr("Open KDE Connect"), 13, true) + 48;
        dashPill(X, PhSetup, "link", i18n::tr("Open KDE Connect"), (kPhW - w) / 2, kPhH - 62, 40, true);
        return;
    }
    X.card(0, 0, kPhLeft, kPhH, "surface_container_high", 28);
    const double cx = kPhLeft / 2, cy = 112;
    const bool low = p->near && p->battery >= 0 && p->battery <= 15 && !p->charging;
    homeRing(X, cx, cy, 78, 13, p->near && p->battery > 0 ? p->battery / 100.0 : 0, X.app.color(low ? "error" : "primary"), X.app.color("surface_container_highest"));
    const bool known = p->near && p->battery >= 0;
    drawIcon(X.cr, "smartphone", cx - (known ? 14 : 22), cy - (known ? 34 : 22), known ? 28 : 44, X.app.color(p->near ? "on_surface" : "on_surface_variant"), true);
    if (known) X.text(std::to_string(p->battery) + "%", 24, true, cx - 60, cy + 16, low ? "error" : "primary", 1, 120, 1);
    X.textIn(p->name, 18, true, 20, 226, "on_surface", kPhLeft - 40, 1, 1);
    std::string state = i18n::tr(p->near ? (p->charging ? "Charging" : "Connected") : "Out of reach");
    if (p->near && p->net != "-") state += "  ·  " + p->net;
    X.textIn(state, 13, false, 20, 250, "on_surface_variant", kPhLeft - 40, 1, 1);
    if (p->near && p->bars >= 0) for (int i = 0; i < 4; i++) {  // the bars of its mobile network
        const double h = 6 + i * 4;
        roundedRect(X.cr, cx - 17 + i * 9, 288 - h, 6, h, 2.5);
        setSource(X.cr, X.app.color(i < p->bars ? "primary" : "outline"), i < p->bars ? 1 : 0.4);
        cairo_fill(X.cr);
    }
    if (P.list.size() > 1) dashIconButton(X, PhOther, "refresh", kPhLeft - 46, 12, 34);

    const double x = kPhLeft + 16, w = kPhW - x;
    if (!p->near) {
        X.card(x, 0, w, kPhH, "surface_container_high", 28);
        dashEmpty(X, "link-broken", i18n::tr("Out of reach"), i18n::tr("Same Wi-Fi, or Tailscale on, and KDE Connect open on the phone"), x, w, kPhH / 2);
        return;
    }
    const double tw = (w - 24) / 4;
    phoneTile(X, PhFiles, "file-send", "Send files", x, tw);
    phoneTile(X, PhClip, "clipboard", "Send clipboard", x + (tw + 8), tw);
    phoneTile(X, PhBrowse, "folder-open", "Its files", x + 2 * (tw + 8), tw);
    phoneTile(X, PhRing, "bell-bing", "Ring it", x + 3 * (tw + 8), tw);

    const auto notes = phoneNotes();
    const int n = static_cast<int>(notes.size());
    P.first = std::clamp(P.first, 0, std::max(0, n - kPhRows));
    if (!n) {
        X.card(x, kPhNotesY, w, kPhH - kPhNotesY, "surface_container_high", 26);
        drawIcon(X.cr, "bell-off", x + w / 2 - 14, kPhNotesY + 58, 28, X.app.color("on_surface_variant"), true);
        X.text(i18n::tr("No notifications on the phone"), 13, false, x, kPhNotesY + 108, "on_surface_variant", 1, w, 1);
    }
    for (int k = P.first; k < std::min(n, P.first + kPhRows); k++) {
        const PhoneNote& note = *notes[static_cast<size_t>(k)];
        const double y = kPhNotesY + (k - P.first) * (kPhRow + 3);
        const bool hot = X.hot(PhNote + k) || X.hot(PhGone + k);
        X.hit(PhNote + k, x, y, w, kPhRow);
        X.card(x, y, w, kPhRow, hot ? "surface_container_highest" : "surface_container_high", 20);
        const double right = hot && note.canGo ? 60 : 20;
        const int aw = X.textIn(note.app, 11, true, x + 18, y + 16, "primary", 150);
        if (k == P.first + kPhRows - 1 && n > P.first + kPhRows) X.text("+" + std::to_string(n - k - 1), 11, true, x + 28 + aw, y + 16, "on_surface_variant");
        dashLine(X, note.title == "-" ? note.text : note.text == "-" ? note.title : note.title + "  ·  " + note.text, 13, false, x + 18, y + 39, w - 18 - right, "on_surface");
        if (hot && note.canGo) dashIconButton(X, PhGone + k, "close-circle", x + w - 48, y + (kPhRow - 34) / 2, 34);
    }
}

// Sends files on a thread; the phone's name comes back, or nothing when no phone took them.
std::string phoneSend(const std::string& id, const std::vector<std::string>& files) {
    std::vector<std::string> cmd = {"python3", "-I", phoneScript(), "send", id};
    cmd.insert(cmd.end(), files.begin(), files.end());
    std::string name = captureArgv(cmd);
    while (!name.empty() && name.back() == '\n') name.pop_back();
    return name;
}
void phoneDo(int button, const char* verb, const std::string& id, const char* done) {
    phoneSay(button, "One moment", 20000);
    std::thread([=] {
        const std::string got = captureArgv({"sh", "-c", "python3 -I \"$0\" \"$1\" \"$2\" && echo ok", phoneScript(), verb, id});
        const bool ok = got.size() >= 3 && got.compare(got.size() - 3, 3, "ok\n") == 0;
        const std::string first = got.substr(0, got.find('\n'));
        dashPost([=](App& app) {
            phoneSay(button, ok ? done : "Did not work");
            if (ok && button == PhBrowse) { openFil3s(first); if (!g_dash.pinned) retractIslandCard(app); }
        });
    }).detach();
}
void dashPhoneClick(App& app, int id, double, double, uint32_t button) {
    DashPhone& P = g_phone;
    if (button != 0x110) return;
    if (id == PhSetup) { runDetached({"kdeconnect-app"}); retractIslandCard(app); return; }
    const PhoneInfo* p = phoneNow();
    if (!p) return;
    const std::string phone = p->id;
    if (id == PhOther) {
        const size_t at = static_cast<size_t>(p - P.list.data());
        P.chosen = P.list[(at + 1) % P.list.size()].id;
        P.first = 0;
    } else if (id == PhFiles) {
        retractIslandCard(app);  // (it would lie over the window that asks)
        std::thread([phone] {
            std::vector<std::string> files;
            std::istringstream in(captureArgv({"zenity", "--file-selection", "--multiple", "--separator=\n", std::string("--title=") + i18n::tr("Send to phone")}));
            for (std::string f; std::getline(in, f);) if (!f.empty()) files.push_back(f);
            if (files.empty()) return;
            const std::string name = phoneSend(phone, files);
            runDetached({"notify-send", "-a", "end4pC", "-i", "smartphone", i18n::tr("Send to phone"), name.empty() ? i18n::tr("The phone is out of reach") : (std::string(i18n::tr("On its way to")) + " " + name).c_str()});
        }).detach();
    } else if (id == PhClip) phoneDo(id, "clipboard", phone, "Sent");
    else if (id == PhBrowse) phoneDo(id, "browse", phone, "Open");
    else if (id == PhRing) {
        if (P.said == PhRing && P.saying == i18n::tr("Click again")) phoneDo(id, "ring", phone, "Ringing");
        else phoneSay(id, "Click again", 3000);
    } else if (id >= PhGone && id < PhGone + 100) {
        const auto notes = phoneNotes();
        const size_t k = static_cast<size_t>(id - PhGone);
        if (k >= notes.size()) return;
        const std::string note = notes[k]->id;
        runDetached({"python3", "-I", phoneScript().c_str(), "dismiss", phone.c_str(), note.c_str()});
        std::erase_if(P.notes, [&](const PhoneNote& n) { return n.phone == phone && n.id == note; });
        P.next = std::chrono::steady_clock::now() + std::chrono::seconds(2);  // (it takes the phone a moment)
    }
}
bool dashPhoneScroll(App&, int, int dir) {
    const int most = static_cast<int>(phoneNotes().size()) - kPhRows;
    if (most <= 0) return false;
    g_phone.first = std::clamp(g_phone.first + dir, 0, most);
    return true;
}
bool dashPhoneTick(App& app) {
    DashPhone& P = g_phone;
    dashMail(app);
    const auto now = std::chrono::steady_clock::now();
    bool draw = false;
    if (P.said && now > P.saidUntil) { P.said = 0; draw = true; }
    if (dashReady(P.job)) {
        std::istringstream in(P.job.get());
        P.list.clear();
        P.notes.clear();
        P.read = true;
        for (std::string line; std::getline(in, line);) {
            std::istringstream l(notes_ui::validUtf8(line));
            std::string f[8];
            for (std::string& v : f) std::getline(l, v, '\t');
            if (f[0] == "device") P.list.push_back({f[1], f[2], f[6], f[3] == "1", f[5] == "1", std::atoi(f[4].c_str()), std::atoi(f[7].c_str())});
            else if (f[0] == "note") P.notes.push_back({f[1], f[2], f[3], f[4], f[5], f[6] == "1"});
        }
        return true;
    }
    if (!P.job.valid() && now >= P.next) {
        P.next = now + std::chrono::seconds(3);
        P.job = dashJob([script = phoneScript()] { return captureArgv({"python3", "-I", script, "list"}); });
    }
    return draw;
}
void dashPhoneShow(App&, bool on) {
    if (!on) return;
    g_phone.first = g_phone.said = 0;
    g_phone.chosen.clear();
    g_phone.next = {};
}
const DashTab kDashPhone{"phone", "smartphone", "Phone", kPhW, kPhH, dashPhonePaint, dashPhoneClick, nullptr, dashPhoneScroll, nullptr, dashPhoneTick, dashPhoneShow};
