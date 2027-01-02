// Dashboard > Controller, and the same in a card of the game overlay: a gamepad in 3D that presses its buttons along (gamepad3d.h), the settings of
// the gamepad service (end4pC-padd, docs/gamepad.md) and the key combinations of the Cosmic Byte Blitz. One state for both, they are never open together.
struct PadUi {
    std::string node;
    int fd = -1;                             // the service's pad, or the real one without the service
    padmap::Mode readAs = padmap::Mode::None, mode = padmap::Mode::None;
    std::string link;
    std::pair<padmap::Mode, std::string> told, found;  // mode and link, as the service says and as /sys does
    std::chrono::steady_clock::time_point wrongSince{};  // not in the mode that was chosen (Xbox or Console)
    bool replug = false;                     // and it will not go there by itself
    bool service = false, bridged = false;   // the service answers; fd is its virtual pad
    padmap::Settings set;
    std::vector<std::string> ask;            // commands for the service that wait
    std::future<std::string> job;
    std::chrono::steady_clock::time_point nextFind{}, nextAsk{}, last{}, sent{};
#ifdef END4PC_HAVE_WALLPAPER_EGL
    std::unique_ptr<pad3d::Renderer> draw;
#endif
    bool tried = false;
    pad3d::Pose pose;
    double yaw = 0, pitch = 0, yaw0 = 0, pitch0 = 0, grabX = 0, grabY = 0;  // where it is being turned to
    bool turned = false, held = false;       // held: something is being dragged
    int pxW = 0, pxH = 0;                    // the picture, in pixels of the screen
    bool match = false, white = false, loaded = false;  // the user's: the model of the mode, the finish of the Blitz
    bool keys = false;                       // the page of the key combinations
    double scroll = 0, scrollMax = 0;
    Rect vibration{}, dead{};                // the sliders, where they were drawn
    double colX = 0;                         // and the settings in the tab
};
PadUi g_pad;
enum { kPadModel = 1, kPadMatch, kPadFinish, kPadPage, kPadPageKeys, kPadHostXbox, kPadHostConsole, kPadVibration, kPadDead, kPadTest, kPadFace, kPadDpad, kPadBridge, kPadCopy, kPadList };
constexpr double kPadColW = 342, kPadColH = 396;

std::string padFile() { return stateDir() + "/gamepad.txt"; }
void padLoad() {
    if (g_pad.loaded) return;
    g_pad.loaded = true;
    std::ifstream f(padFile());
    int match = 0, white = 0;
    if (f >> match >> white) { g_pad.match = match != 0; g_pad.white = white != 0; }
}
void padSave() {
    std::error_code ec;
    std::filesystem::create_directories(stateDir(), ec);
    std::ofstream(padFile(), std::ios::trunc) << g_pad.match << " " << g_pad.white << "\n";
}

// One line to the service, its answer back ("": it is not there). On a thread: while it plugs the pad in again it takes a second.
std::string padSay(const std::string& line) {
    const char* other = std::getenv("END4PC_PAD_SOCKET");  // (tests)
    sockaddr_un a{};
    a.sun_family = AF_UNIX;
    std::snprintf(a.sun_path, sizeof a.sun_path, "%s", other ? other : "/run/end4pC-pad/socket");
    const int s = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (s < 0) return "";
    const timeval wait{4, 0};
    ::setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &wait, sizeof wait);
    std::string out;
    if (::connect(s, reinterpret_cast<sockaddr*>(&a), sizeof a) == 0 && ::send(s, line.data(), line.size(), MSG_NOSIGNAL) > 0) {
        char b[512];
        for (ssize_t n; (n = ::read(s, b, sizeof b)) > 0;) out.append(b, static_cast<size_t>(n));
    }
    ::close(s);
    return out;
}
void padTell(const std::string& key, int value) {
    const std::string v = std::to_string(value);
    if (padmap::set(g_pad.set, key, v)) g_pad.ask.push_back("set " + key + " " + v);
}
void padHeard(const std::string& text) {
    g_pad.service = !text.empty();
    if (text.empty()) return;
    std::istringstream in(text);
    for (std::string k, v; in >> k >> v;) {
        if (k == "link") g_pad.told.second = v;
        else if (k == "mode") { for (const auto m : {padmap::Mode::None, padmap::Mode::Xbox, padmap::Mode::PlayStation, padmap::Mode::Nintendo}) if (v == padmap::name(m)) g_pad.told.first = m; }
        else if (g_pad.ask.empty() && !g_pad.held) padmap::set(g_pad.set, k, v);  // (what was just changed here has not reached it yet)
    }
}

// The pad to read, by what /sys says: opening every input device once a second would stall the shell.
void padForget() {
    if (g_pad.fd >= 0) ::close(g_pad.fd);
    g_pad.fd = -1;
    g_pad.node.clear();
}
void padFind() {
    std::error_code ec;
    std::string virt, real;
    const bool test = std::getenv("END4PC_PAD_SOCKET") != nullptr;  // (only made-up pads, as the service does)
    padmap::Mode mode = padmap::Mode::None;
    std::string link;
    const auto line = [](const std::string& path) { std::ifstream f(path); std::string s; std::getline(f, s); return s; };
    for (const auto& e : std::filesystem::directory_iterator("/sys/class/input", ec)) {
        const std::string name = e.path().filename().string(), dir = e.path().string() + "/device/";
        if (name.rfind("event", 0) != 0) continue;
        if (line(dir + "phys") == (test ? "end4pC-padd-test" : "end4pC-padd")) { virt = "/dev/input/" + name; continue; }
        const padmap::Id* id = padmap::idOf(static_cast<uint16_t>(std::strtoul(line(dir + "id/vendor").c_str(), nullptr, 16)), static_cast<uint16_t>(std::strtoul(line(dir + "id/product").c_str(), nullptr, 16)));
        const std::string label = line(dir + "name");
        if (test && label.rfind("fake pad", 0) != 0) continue;
        if (!id || label.find("Touchpad") != label.npos || label.find("Motion") != label.npos || label.find("IMU") != label.npos || label.find("Keyboard") != label.npos || label.find("Mouse") != label.npos) continue;
        real = "/dev/input/" + name;
        mode = id->mode;
        link = line(dir + "id/bustype") == "0005" ? "bluetooth" : id->link;
    }
    g_pad.found = {mode, link};
    const std::string& node = virt.empty() ? real : virt;
    if (node == g_pad.node) return;
    padForget();
    if (node.empty() || (virt.empty() && mode >= padmap::Mode::Android)) return;
    g_pad.node = node;
    g_pad.fd = ::open(node.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    g_pad.bridged = !virt.empty();
    g_pad.readAs = g_pad.bridged ? padmap::Mode::Xbox : mode;
}

pad3d::Model padModel() {
    if (g_pad.match) {
        if (g_pad.mode == padmap::Mode::Xbox) return pad3d::XboxPad;
        if (g_pad.mode == padmap::Mode::PlayStation) return pad3d::DualShock;
        if (g_pad.mode == padmap::Mode::Nintendo) return pad3d::SwitchPro;
    }
    return g_pad.white ? pad3d::BlitzWhite : pad3d::Blitz;
}

// Towards the buttons as they are; true: there is something new to draw. Called every 16 ms while it shows.
bool padTick(App& app) {
    PadUi& P = g_pad;
    const auto now = std::chrono::steady_clock::now();
    const double dt = std::min(0.1, std::chrono::duration<double>(now - P.last).count());
    P.last = now;
    bool news = false;
    if (dashReady(P.job)) {
        const auto before = std::pair(P.service, padmap::text(P.set));
        padHeard(P.job.get());
        news = before != std::pair(P.service, padmap::text(P.set));
    }
    if (!P.job.valid() && (!P.ask.empty() || now >= P.nextAsk)) {
        std::string say = "status";
        if (!P.ask.empty()) { say = P.ask.front(); P.ask.erase(P.ask.begin()); }
        P.nextAsk = now + std::chrono::seconds(1);
        P.job = dashJob([say] { return padSay(say); });
    }
    if (now >= P.nextFind) {  // (also while one is open: the service may have come or gone)
        P.nextFind = now + std::chrono::milliseconds(1000);
        padFind();
    }
    // The Blitz looks at the computer once, when it gets power, and few ports can switch that off: after a choice the plug has to be pulled.
    const auto before = std::tuple(P.mode, P.link, P.replug);
    std::tie(P.mode, P.link) = P.service && (P.told.first != padmap::Mode::None || P.found.first < padmap::Mode::Android) ? P.told : P.found;
    const bool wrong = P.service && P.link != "bluetooth" && P.mode != padmap::Mode::None && P.mode < padmap::Mode::Android && (P.mode == padmap::Mode::Xbox) != (P.set.host == "xbox");
    if (!wrong) P.wrongSince = now;
    P.replug = now - P.wrongSince > std::chrono::seconds(2);
    news |= before != std::tuple(P.mode, P.link, P.replug);
    padmap::State s;
    if (P.fd >= 0 && !padmap::read(P.fd, P.readAs, s)) padForget();
    if (P.bridged) {  // what the thumbs do, not what the game gets: swapping twice undoes it
        padmap::Settings undo;
        undo.swapFace = P.set.swapFace;
        undo.swapDpad = P.set.swapDpad;
        s = padmap::apply(s, undo);
    }
    pad3d::Pose& p = P.pose;
    const auto ease = [&](float& v, double to, double ms) {
        const double d = to - v;
        if (std::abs(d) < 0.004) { v = static_cast<float>(to); return; }
        v = static_cast<float>(v + d * (1 - std::exp(-dt * 1000 / ms)));
    };
    constexpr std::pair<pad3d::Part, padmap::Button> same[] = {{pad3d::A, padmap::A}, {pad3d::B, padmap::B}, {pad3d::X, padmap::X}, {pad3d::Y, padmap::Y}, {pad3d::LB, padmap::LB}, {pad3d::RB, padmap::RB},
                                                               {pad3d::Back, padmap::Back}, {pad3d::Start, padmap::Start}, {pad3d::Home, padmap::Home}, {pad3d::L3, padmap::L3}, {pad3d::R3, padmap::R3}};
    for (const auto& [part, button] : same) ease(p.press[part], s.button[button], 28);
    ease(p.press[pad3d::Left], s.hx < 0, 28);
    ease(p.press[pad3d::Right], s.hx > 0, 28);
    ease(p.press[pad3d::Up], s.hy < 0, 28);
    ease(p.press[pad3d::Down], s.hy > 0, 28);
    const auto stick = [](int v) { return std::abs(v) < 1200 ? 0.0 : v / 32767.0; };  // (a stick at rest trembles)
    ease(p.lx, stick(s.lx), 18);
    ease(p.ly, stick(s.ly), 18);
    ease(p.rx, stick(s.rx), 18);
    ease(p.ry, stick(s.ry), 18);
    ease(p.lt, s.lt / 255.0, 18);
    ease(p.rt, s.rt / 255.0, 18);
    ease(p.yaw, P.yaw, 60);
    ease(p.pitch, P.pitch, 60);
    p.led = P.mode == padmap::Mode::Xbox ? 3 : P.mode == padmap::Mode::Nintendo ? 0 : P.mode == padmap::Mode::PlayStation ? 1 : P.mode == padmap::Mode::Android ? 2 : -1;
    const Color c = app.color("primary");
    p.accent = {static_cast<float>(c.r), static_cast<float>(c.g), static_cast<float>(c.b)};
#ifdef END4PC_HAVE_WALLPAPER_EGL
    if (!P.tried) { P.tried = true; P.draw = std::make_unique<pad3d::Renderer>(app.display); }
    if (P.draw->ok() && P.pxW > 0) news |= P.draw->update(P.pxW, P.pxH, padModel(), p);
#endif
    return news;
}
void padShow(bool on) {
    padLoad();
    g_pad.nextFind = g_pad.nextAsk = {};
    if (on) return;
    padForget();
#ifdef END4PC_HAVE_WALLPAPER_EGL
    g_pad.draw.reset();
#endif
    g_pad.tried = g_pad.held = false;
    g_pad.yaw = g_pad.pitch = g_pad.scroll = 0;
}

std::string padModeName() {
    switch (g_pad.mode) {
    case padmap::Mode::Xbox: return i18n::tr("Xbox mode");
    case padmap::Mode::PlayStation: return i18n::tr("PS4 mode");
    case padmap::Mode::Nintendo: return i18n::tr("Nintendo mode");
    case padmap::Mode::Android: return i18n::tr("Android mode");
    case padmap::Mode::DInput: return i18n::tr("D-input mode");
    default: return i18n::tr("No controller");
    }
}
std::string padModeNote() {
    if (g_pad.mode == padmap::Mode::None) return i18n::tr(g_pad.bridged ? "Asleep: press HOME, the game keeps it" : "Press HOME to switch it on");
    if (g_pad.mode == padmap::Mode::Android) return i18n::tr("Hold X + HOME for 3 seconds");
    if (g_pad.mode == padmap::Mode::DInput) return i18n::tr("Hold SELECT + HOME for 3 seconds");
    if (g_pad.replug) return i18n::tr(g_pad.link == "dongle" ? "Unplug the dongle and plug it in again" : "Unplug the cable and plug it in again");
    return i18n::tr(g_pad.link == "cable" ? "Cable" : g_pad.link == "dongle" ? "USB dongle" : g_pad.link == "bluetooth" ? "Bluetooth" : "USB");
}

// The model, its mode and its finish.
void padPaintModel(DashCtx& X, double x, double y, double w, double h) {
    PadUi& P = g_pad;
    X.card(x, y, w, h, "surface_container_high", 28);
    const double top = y + 14, foot = y + h - 48, mw = w - 24, mh = h - 104;  // (between the mode and the buttons)
    X.hit(kPadModel, x, y, w, h - 52);
    double sx = 1, sy = 1;
    cairo_surface_get_device_scale(cairo_get_target(X.cr), &sx, &sy);
    P.pxW = static_cast<int>(std::lround(mw * sx));
    P.pxH = static_cast<int>(std::lround(mh * sy));
    cairo_surface_t* pic = nullptr;
#ifdef END4PC_HAVE_WALLPAPER_EGL
    if (P.draw) pic = P.draw->picture();
#endif
    if (pic) {
        cairo_save(X.cr);
        cairo_translate(X.cr, x + 12, y + 54);
        cairo_scale(X.cr, mw / cairo_image_surface_get_width(pic), mh / cairo_image_surface_get_height(pic));
        cairo_set_source_surface(X.cr, pic, 0, 0);
        cairo_paint_with_alpha(X.cr, P.mode == padmap::Mode::None ? 0.55 : 1);
        cairo_restore(X.cr);
    } else if (P.tried) drawIcon(X.cr, "gamepad", x + w / 2 - 48, y + h / 2 - 60, 96, X.app.color("on_surface_variant"));
    const bool on = P.mode != padmap::Mode::None;
    ctRound(X, x + 16, top, 36, 36, 18, on ? "primary" : "surface_container_highest");
    drawIcon(X.cr, P.link == "bluetooth" ? "bluetooth" : P.link == "cable" ? "usb" : "gamepad", x + 24, top + 8, 20, X.app.color(on ? "on_primary" : "on_surface_variant"), on);
    X.textIn(padModeName(), 14, true, x + 62, top + 10, "on_surface", w / 2);
    X.textIn(padModeNote(), 12, false, x + 62, top + 27, "on_surface_variant", w - 80);
    const double used = dashPill(X, kPadMatch, P.match ? "check-circle" : "gamepad", i18n::tr("Model follows the mode"), x + 14, foot, 34, P.match);
    if (padModel() == pad3d::Blitz || padModel() == pad3d::BlitzWhite) dashPill(X, kPadFinish, w - used > 190 ? "palette" : "", i18n::tr(P.white ? "White" : "Black"), x + w - 14, foot, 34, false, true);
}

// Two halves of one choice: M3's connected buttons.
void padChoice(DashCtx& X, double x, double y, double w, int id, const std::array<const char*, 2>& names, int on, double alpha = 1) {
    for (int i = 0; i < 2; i++) {
        const double bw = (w - 4) / 2, bx = x + i * (bw + 4);
        if (alpha == 1) X.hit(id + i, bx, y, bw, 40);
        ctRound(X, bx, y, bw, 40, X.down(id + i) ? 8 : on == i ? 20 : 12, on == i ? "primary" : "secondary_container", alpha);
        ctRound(X, bx, y, bw, 40, on == i ? 20 : 12, "on_surface", X.hot(id + i) && on != i ? 0.08 : 0);
        X.textIn(i18n::tr(names[static_cast<size_t>(i)]), 13, true, bx + 6, y + 20, on == i ? "on_primary" : "on_secondary_container", bw - 12, alpha, 1);
    }
}
void padSlider(DashCtx& X, int id, double x, double y, double w, const char* name, int value, int max, Rect& track, double alpha) {
    X.textIn(i18n::tr(name), 13, true, x, y + 9, "on_surface", w - 60, alpha);
    X.text(std::to_string(value) + "%", 13, false, x, y + 9, "on_surface_variant", alpha, w, 2);
    track = {x, y + 24, w, 16};
    if (alpha == 1) X.hit(id, x - 6, y + 18, w + 12, 28);
    const double hx = x + 2 + (w - 4) * value / max;
    ctRound(X, hx + 6, y + 24, std::max(0.0, x + w - hx - 6), 16, 8, "secondary_container", alpha);
    if (hx - 6 > x) ctRound(X, x, y + 24, hx - 6 - x, 16, 8, "primary", alpha);
    ctRound(X, hx - 2, y + 18, 4, 28, 2, "primary", alpha);
}
void padSwitch(DashCtx& X, int id, double x, double y, double w, const char* name, const char* note, bool on, double alpha) {
    if (alpha == 1) X.hit(id, x, y, w, 42);
    ctRound(X, x + 4, y, w - 8, 42, 14, "on_surface", X.down(id) ? 0.1 : X.hot(id) ? 0.05 : 0);
    X.textIn(i18n::tr(name), 13, true, x + 14, y + 13, "on_surface", w - 84, alpha);
    X.textIn(i18n::tr(note), 11, false, x + 14, y + 30, "on_surface_variant", w - 84, alpha);
    const double sx = x + w - 14 - 42, sy = y + 8;
    ctRound(X, sx, sy, 42, 26, 13, on ? "primary" : "outline", alpha);
    if (!on) ctRound(X, sx + 2, sy + 2, 38, 22, 11, "surface_container_highest", alpha);
    const double r = on ? 9 : 6;
    ctRound(X, (on ? sx + 29 : sx + 13) - r, sy + 13 - r, 2 * r, 2 * r, r, on ? "on_primary" : "outline", alpha);
}

struct PadCombo { const char *what, *keys; };  // keys: "TURBO+↑ Right stick"; no keys: the title of a group
constexpr PadCombo kPadCombos[] = {
    {"Vibration and sticks", nullptr}, {"Vibration stronger or weaker (0, 40, 70, 100%)", "TURBO+Right stick up / down"}, {"Swap A with B and X with Y (3 s)", "TURBO+R3"}, {"Swap D-pad and left stick (3 s)", "START+L3"},
    {"Stick range: circle or square", "L3+TURBO"}, {"Calibrate, 1: switched off, hold both", "CAPTURE+HOME"}, {"2: then press it", "A"}, {"3: circle both sticks, pull both triggers, 3 times", "LT+RT"}, {"4: save", "A"},
    {"Turbo", nullptr}, {"Button fires while it is held", "TURBO+Button"}, {"Button fires by itself: the same again", "TURBO+Button"}, {"Faster or slower (5, 12, 20 a second)", "TURBO+Right stick right / left"}, {"Clear all turbo buttons (5 s)", "TURBO"},
    {"Macro", nullptr}, {"Start recording (3 s), then press up to 22 buttons", "TURBO"}, {"Save the recording", "TURBO"}, {"Play it", "TURBO+TURBO"}, {"Clear it: start recording, then at once", "TURBO"},
    {"Mode on the USB dongle (hold 3 s)", nullptr}, {"Xbox, or Nintendo with \"Console\" on", "X+HOME"}, {"D-input for old games, from Xbox mode", "HOME"}, {"Back to Xbox", "SELECT+HOME"},
    {"Mode on the cable", nullptr}, {"Xbox, or PS4 with \"Console\" on: plug in, then", "HOME"}, {"D-input for old games (3 s)", "HOME"}, {"Steam: switched off, hold it and plug in", "R3"},
    {"Mode on Bluetooth (hold 3 s)", nullptr}, {"PS4, wireless", "TURBO+HOME"}, {"Xbox", "B+HOME"}, {"D-input", "A+HOME"}, {"Gyro", "Y+HOME"},
    {"Mouse and keyboard", nullptr}, {"Mouse: right stick moves, A and B click (5 s)", "CAPTURE+R3"}, {"Keyboard and mouse (3 s)", "TURBO+CAPTURE"},
    {"Power", nullptr}, {"On (1 s), off (5 s), restart (8 s)", "HOME"}, {"Battery: 1 to 4 lights", "TURBO+START"}, {"Factory reset (5 s)", "SELECT+L3+R3"}};

void padPaintKeys(DashCtx& X, double x, double y, double w, double h) {
    PadUi& P = g_pad;
    X.card(x, y, w, h);
    X.hit(kPadList, x, y, w, h);
    double total = 10;
    for (const PadCombo& c : kPadCombos) total += c.keys ? 54 : 36;
    P.scrollMax = std::max(0.0, total - h + 6);
    P.scroll = std::clamp(P.scroll, 0.0, P.scrollMax);
    cairo_save(X.cr);
    roundedRect(X.cr, x, y, w, h, 22);
    cairo_clip(X.cr);
    double at = y + 8 - P.scroll;
    for (const PadCombo& c : kPadCombos) {
        const double rowH = c.keys ? 54 : 36;
        if (at + rowH < y || at > y + h) { at += rowH; continue; }
        if (!c.keys) X.textIn(i18n::tr(c.what), 13, true, x + 16, at + 22, "primary", w - 32);
        else {
            X.textIn(i18n::tr(c.what), 12, false, x + 16, at + 9, "on_surface", w - 32);
            double kx = x + 16;
            std::istringstream in(c.keys);
            bool first = true;
            for (std::string k; std::getline(in, k, '+'); first = false) {
                if (!first) { X.text("+", 12, true, kx, at + 33, "on_surface_variant"); kx += 13; }
                const std::string label = i18n::tr(k.c_str());
                const double kw = std::max(28.0, clkTextWidth(X.L, label, 11.5, true) + 18.0);
                ctRound(X, kx, at + 21, kw, 24, 8, "secondary_container");
                X.text(label, 11.5, true, kx, at + 33, "on_secondary_container", 1, kw, 1);
                kx += kw + 5;
            }
        }
        at += rowH;
    }
    cairo_restore(X.cr);
    if (P.scrollMax > 0) {
        const double bar = std::max(30.0, h * h / total);
        ctRound(X, x + w - 6, y + 14 + (h - 28 - bar) * P.scroll / P.scrollMax, 3, bar, 1.5, "outline", 0.6);
    }
}

std::string padInstallLine() { return "sudo sh " + std::filesystem::path(assetsDir()).parent_path().string() + "/installer/gamepad/install.sh"; }

// The settings or the key combinations, kPadColW x h.
void padPaintColumn(DashCtx& X, double x, double y, double h) {
    PadUi& P = g_pad;
    const double w = kPadColW;
    padChoice(X, x, y, w, kPadPage, {"Settings", "Key combinations"}, P.keys);
    if (P.keys) { padPaintKeys(X, x, y + 48, w, h - 48); return; }
    const double alpha = P.service ? 1 : 0.4, through = P.set.bridge ? alpha : 0.4;  // (the rest works on what goes through the service)
    double cy = y + 48;
    X.card(x, cy, w, 100);
    if (P.service) {
        const bool console = P.set.host == "console";
        padChoice(X, x + 10, cy + 10, w - 20, kPadHostXbox, {"Xbox", "Console"}, console);
        X.textIn(i18n::tr(console ? "Nintendo on the dongle, PS4 on the cable" : "An Xbox controller on dongle and cable"), 12, false, x + 14, cy + 66, "on_surface", w - 28);
        X.textIn(P.replug ? padModeNote() : i18n::tr(console ? "Games still see one Xbox controller" : "What nearly every game expects"), 11, P.replug, x + 14, cy + 83, P.replug ? "primary" : "on_surface_variant", w - 28);
    } else {
        X.textIn(i18n::tr("The settings need the controller service"), 13, true, x + 14, cy + 20, "on_surface", w - 28);
        X.textIn(i18n::tr("Paste the command into a terminal, once"), 12, false, x + 14, cy + 40, "on_surface_variant", w - 28);
        dashPill(X, kPadCopy, "copy", i18n::tr("Copy the command"), x + 12, cy + 56, 34, true);
    }
    cy += 108;
    X.card(x, cy, w, 108);
    padSlider(X, kPadVibration, x + 14, cy + 6, w - 28 - 52, "Vibration", P.set.vibration, 100, P.vibration, through);
    if (through == 1) dashIconButton(X, kPadTest, "smartphone-vibration", x + w - 52, cy + 12, 40);
    padSlider(X, kPadDead, x + 14, cy + 58, w - 28, "Dead zone of the sticks", P.set.deadzone, 50, P.dead, through);
    cy += 116;
    X.card(x, cy, w, y + kPadColH - cy);
    padSwitch(X, kPadBridge, x, cy + 0, w, "Never lose the controller", "Games keep it when it falls asleep", P.set.bridge, alpha);
    padSwitch(X, kPadFace, x, cy + 41, w, "Swap A and B, X and Y", "As on a Nintendo controller", P.set.swapFace, through);
    padSwitch(X, kPadDpad, x, cy + 82, w, "Swap D-pad and left stick", "Handy in 2D games", P.set.swapDpad, through);
}

void padClick(int id) {
    PadUi& P = g_pad;
    switch (id) {
    case kPadModel: if (!P.turned) P.yaw = P.pitch = 0; break;  // (a click puts it back)
    case kPadMatch: P.match = !P.match; padSave(); break;
    case kPadFinish: P.white = !P.white; padSave(); break;
    case kPadPage: P.keys = false; break;
    case kPadPageKeys: P.keys = true; break;
    case kPadHostXbox: case kPadHostConsole: {
        const std::string host = id == kPadHostXbox ? "xbox" : "console";
        if (host != P.set.host) { P.set.host = host; P.ask.push_back("set host " + host); }
        break;
    }
    case kPadTest: P.ask.push_back("rumble"); break;
    case kPadFace: padTell("swapFace", !P.set.swapFace); break;
    case kPadDpad: padTell("swapDpad", !P.set.swapDpad); break;
    case kPadBridge: padTell("bridge", !P.set.bridge); P.nextFind = std::chrono::steady_clock::now() + std::chrono::milliseconds(300); break;
    case kPadCopy: copyToClipboard(padInstallLine()); break;
    default: break;
    }
}
// From the press on; x and y as they were painted.
void padDrag(int id, double x, double y, bool done) {
    PadUi& P = g_pad;
    const bool start = !P.held;
    P.held = !done;
    if (id == kPadModel) {
        if (start) { P.grabX = x; P.grabY = y; P.yaw0 = P.yaw; P.pitch0 = P.pitch; P.turned = false; }
        if (std::hypot(x - P.grabX, y - P.grabY) > 4) P.turned = true;
        if (P.turned) { P.yaw = P.yaw0 + (x - P.grabX) * 0.011; P.pitch = std::clamp(P.pitch0 + (y - P.grabY) * 0.009, -1.5, 1.05); }
        return;
    }
    if (id != kPadVibration && id != kPadDead) return;
    const bool vib = id == kPadVibration;
    const Rect& t = vib ? P.vibration : P.dead;
    const int max = vib ? 100 : 50, step = vib ? 5 : 1, v = static_cast<int>(std::lround(std::clamp((x - t.x) / std::max(1.0, t.w), 0.0, 1.0) * max / step)) * step;
    (vib ? P.set.vibration : P.set.deadzone) = v;
    const auto now = std::chrono::steady_clock::now();
    if (!done && now - P.sent < std::chrono::milliseconds(90)) return;
    P.sent = now;
    std::erase_if(P.ask, [&](const std::string& a) { return a.rfind(vib ? "set vibration" : "set deadzone", 0) == 0; });
    padTell(vib ? "vibration" : "deadzone", v);
    if (done && vib) P.ask.push_back("rumble");  // (to feel it)
}
bool padScroll(int dir) {
    if (!g_pad.keys) return false;
    g_pad.scroll = std::clamp(g_pad.scroll + 54 * dir, 0.0, g_pad.scrollMax);
    return true;
}

// ---- the tab -------------------------------------------------------------------------------------------------------------------------
constexpr double kPadTabW = 828;
void dashPadPaint(DashCtx& X) {
    const double w = X.w - kPadColW - 12;
    padPaintModel(X, 0, 0, w, kPadColH);
    g_pad.colX = w + 12;
    padPaintColumn(X, w + 12, 0, kPadColH);
}
void dashPadClick(App&, int id, double, double, uint32_t button) { if (button == 0x110) padClick(id); }
void dashPadDrag(App&, int id, double x, double y, bool done) { padDrag(id, x, y, done); }
bool dashPadScroll(App& app, int, int dir) { return dashBodyX(app) > g_pad.colX && padScroll(dir); }
bool dashPadTick(App& app) { g_dash.pollMs = 16; return padTick(app); }
void dashPadShow(App&, bool on) { padShow(on); }
const DashTab kDashController{"controller", "gamepad", "Controller", kPadTabW, kPadColH, dashPadPaint, dashPadClick, dashPadDrag, dashPadScroll, nullptr, dashPadTick, dashPadShow};

// ---- the card of the game overlay ------------------------------------------------------------------------------------------------------
void gamePadPaint(App& app, cairo_t* cr, PangoLayout* L, double x, double y, std::vector<GameHit>& hits) {
    const double h = gamePadH(app.game);
    DashCtx X{app, cr, L, kPadColW, h};
    X.sink = [&hits, x, y](int id, const Rect& r) { hits.push_back({{x + r.x, y + r.y, r.w, r.h}, GhPad, id}); };
    X.over = app.game.padHover;
    X.held = app.game.padHeld;
    cairo_save(cr);
    cairo_translate(cr, x, y);
    padPaintModel(X, 0, 0, kPadColW, h - kPadColH - 10);
    padPaintColumn(X, 0, h - kPadColH, kPadColH);
    cairo_restore(cr);
}
