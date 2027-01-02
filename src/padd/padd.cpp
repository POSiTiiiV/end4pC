// end4pC-padd: one Xbox pad that never goes away. Games hold on to the controller they found first; when a wireless one falls asleep and comes back it
// is a new device to them, and many never look again. So this service gives them a virtual one, feeds the real one into it, and hides the real one
// (udev rule, as long as /run/end4pC-pad/hide exists: if the service stops or dies, systemd removes it and the real pad is back).
// It runs as root, for the two settings of the USB core that decide what the Blitz takes this computer for. Everything it takes from the socket is a
// word of a fixed list (padmap::set).
#include <fcntl.h>
#include <libudev.h>
#include <linux/uinput.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/signalfd.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "padmap.h"

namespace {
using namespace padmap;
const bool g_test = std::getenv("END4PC_PAD_TEST") != nullptr;  // tests/padd: as a user, with a made-up pad, nothing of the system is touched
std::string dir(const char* env, const char* fallback) { const char* v = std::getenv(env); return v && *v ? v : fallback; }
const std::string kRun = dir("RUNTIME_DIRECTORY", "/run/end4pC-pad"), kState = dir("STATE_DIRECTORY", "/var/lib/end4pC-pad");

bool writeFile(const std::string& path, const std::string& text) {
    std::ofstream f(path);
    f << text;
    return static_cast<bool>(f.flush());
}
std::string readLine(const std::string& path) { std::ifstream f(path); std::string s; std::getline(f, s); return s; }

struct Real {
    int fd = -1;
    std::string node, usb;  // usb: its folder in /sys, "" over Bluetooth
    Mode mode = Mode::None;
    std::string link;
    std::array<Range, ABS_CNT> range{};
    State state;
    bool lost = false;  // events were dropped: ask for everything again
};

class Daemon {
public:
    bool start();
    void run();

private:
    void scan();
    void tryOpen(udev_device* dev);
    void closeReal();
    void readReal();
    void refresh();
    bool openVirtual();
    void closeVirtual();
    void send();
    void readVirtual();
    void bridgeChanged();
    void hostChanged(bool replug);
    void replug();
    std::string command(const std::string& line);
    std::string status() const;
    void save() const { writeFile(kState + "/settings", text(set_)); }
    void rumble(int strong, int weak, int ms);

    Settings set_;
    Real real_;
    int virt_ = -1, server_ = -1, signals_ = -1;
    State sent_;
    std::map<int, int> effects_;  // the virtual pad's effect -> the real one's
    std::map<int, ff_effect> wanted_;
    int test_ = -1;
    udev* udev_ = nullptr;
    udev_monitor* monitor_ = nullptr;
};

void Daemon::hostChanged(bool again) {
    if (g_test) return;
    // The kernel's own list has the dongle (2563:0575, flag r). A flag given here is toggled, so naming the dongle would switch it off.
    writeFile("/sys/module/usbcore/parameters/old_scheme_first", set_.host == "console" ? "Y" : "N");
    const std::string file = "/sys/module/usbcore/parameters/quirks";
    std::string quirks;
    std::istringstream in(readLine(file));
    for (std::string q; std::getline(in, q, ',');) if (!q.empty() && q.rfind("0281:0080:", 0) != 0) quirks += q + ",";  // (someone else's stay)
    if (set_.host != "console") quirks += "0281:0080:r,";
    if (!quirks.empty()) quirks.pop_back();
    writeFile(file, quirks + "\n");
    if (again) replug();
}

// As if the plug was pulled and put back: the pad only looks at the computer when it is switched on by the port.
void Daemon::replug() {
    std::error_code ec;
    for (const auto& e : std::filesystem::directory_iterator("/sys/bus/usb/devices", ec)) {
        const std::string p = e.path().string(), v = readLine(p + "/idVendor"), q = readLine(p + "/idProduct");
        if (v.empty()) continue;
        const auto vendor = static_cast<uint16_t>(std::strtoul(v.c_str(), nullptr, 16)), product = static_cast<uint16_t>(std::strtoul(q.c_str(), nullptr, 16));
        if (!idOf(vendor, product) && !(vendor == 0x2563 && product == 0x0575)) continue;
        const std::string port = p + "/port/disable";
        if (::access(port.c_str(), W_OK) != 0) continue;
        const std::string target = std::filesystem::canonical(p + "/port", ec).string() + "/disable";  // ("port" goes away with the device)
        if (ec) continue;
        closeReal();
        writeFile(target, "1");
        ::usleep(700000);
        writeFile(target, "0");
        return;
    }
}

bool Daemon::openVirtual() {
    if (virt_ >= 0) return true;
    const int fd = ::open("/dev/uinput", O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) { std::perror("end4pC-padd: /dev/uinput"); return false; }
    ::ioctl(fd, UI_SET_EVBIT, EV_KEY);
    ::ioctl(fd, UI_SET_EVBIT, EV_ABS);
    ::ioctl(fd, UI_SET_EVBIT, EV_FF);
    ::ioctl(fd, UI_SET_FFBIT, FF_RUMBLE);
    for (const int b : kButtons) ::ioctl(fd, UI_SET_KEYBIT, b);
    for (const int a : {ABS_X, ABS_Y, ABS_RX, ABS_RY, ABS_Z, ABS_RZ, ABS_HAT0X, ABS_HAT0Y}) {
        uinput_abs_setup abs{};
        abs.code = static_cast<__u16>(a);
        const bool stick = a == ABS_X || a == ABS_Y || a == ABS_RX || a == ABS_RY, hat = a == ABS_HAT0X || a == ABS_HAT0Y;
        abs.absinfo.minimum = stick ? -32768 : hat ? -1 : 0;
        abs.absinfo.maximum = stick ? 32767 : hat ? 1 : 255;
        if (stick) { abs.absinfo.fuzz = 16; abs.absinfo.flat = 128; }
        ::ioctl(fd, UI_SET_ABSBIT, a);
        ::ioctl(fd, UI_ABS_SETUP, &abs);
    }
    uinput_setup setup{};
    setup.id = {BUS_USB, 0x045e, 0x028e, 0x0114};
    setup.ff_effects_max = 16;
    std::snprintf(setup.name, sizeof setup.name, "%s", "Microsoft X-Box 360 pad");  // (the name and numbers every game knows)
    ::ioctl(fd, UI_SET_PHYS, g_test ? "end4pC-padd-test" : "end4pC-padd");
    if (::ioctl(fd, UI_DEV_SETUP, &setup) < 0 || ::ioctl(fd, UI_DEV_CREATE) < 0) { std::perror("end4pC-padd: virtual pad"); ::close(fd); return false; }
    virt_ = fd;
    sent_ = {};
    return true;
}
void Daemon::closeVirtual() {
    if (virt_ < 0) return;
    ::ioctl(virt_, UI_DEV_DESTROY);
    ::close(virt_);
    virt_ = -1;
    effects_.clear();
    wanted_.clear();
}

void Daemon::send() {
    if (virt_ < 0) return;
    const State now = apply(real_.fd >= 0 ? real_.state : State{}, set_);
    if (now == sent_) return;
    std::vector<input_event> out;
    const auto put = [&](int type, int code, int value) { input_event e{}; e.type = static_cast<__u16>(type); e.code = static_cast<__u16>(code); e.value = value; out.push_back(e); };
    for (size_t i = 0; i < now.button.size(); i++) if (now.button[i] != sent_.button[i]) put(EV_KEY, kButtons[i], now.button[i]);
    const std::pair<int, int State::*> axes[] = {{ABS_X, &State::lx}, {ABS_Y, &State::ly}, {ABS_RX, &State::rx}, {ABS_RY, &State::ry}, {ABS_Z, &State::lt}, {ABS_RZ, &State::rt}, {ABS_HAT0X, &State::hx}, {ABS_HAT0Y, &State::hy}};
    for (const auto& [code, member] : axes) if (now.*member != sent_.*member) put(EV_ABS, code, now.*member);
    put(EV_SYN, SYN_REPORT, 0);
    if (::write(virt_, out.data(), out.size() * sizeof(input_event)) > 0) sent_ = now;
}

// Vibration: the game gives its effects to the virtual pad, they go on to the real one, weaker by the setting.
ff_effect scaled(ff_effect e, int percent) {
    e.u.rumble.strong_magnitude = static_cast<__u16>(e.u.rumble.strong_magnitude * percent / 100);
    e.u.rumble.weak_magnitude = static_cast<__u16>(e.u.rumble.weak_magnitude * percent / 100);
    return e;
}
void Daemon::readVirtual() {
    input_event e;
    while (::read(virt_, &e, sizeof e) == sizeof e) {
        if (e.type == EV_UINPUT && e.code == UI_FF_UPLOAD) {
            uinput_ff_upload up{};
            up.request_id = static_cast<__u32>(e.value);
            if (::ioctl(virt_, UI_BEGIN_FF_UPLOAD, &up) < 0) continue;
            wanted_[up.effect.id] = up.effect;
            if (real_.fd >= 0 && up.effect.type == FF_RUMBLE) {
                ff_effect f = scaled(up.effect, set_.vibration);
                const auto known = effects_.find(up.effect.id);
                f.id = static_cast<__s16>(known == effects_.end() ? -1 : known->second);
                if (::ioctl(real_.fd, EVIOCSFF, &f) >= 0) effects_[up.effect.id] = f.id;
            }
            up.retval = 0;
            ::ioctl(virt_, UI_END_FF_UPLOAD, &up);
        } else if (e.type == EV_UINPUT && e.code == UI_FF_ERASE) {
            uinput_ff_erase er{};
            er.request_id = static_cast<__u32>(e.value);
            if (::ioctl(virt_, UI_BEGIN_FF_ERASE, &er) < 0) continue;
            wanted_.erase(static_cast<int>(er.effect_id));
            if (const auto known = effects_.find(static_cast<int>(er.effect_id)); known != effects_.end()) {
                if (real_.fd >= 0) ::ioctl(real_.fd, EVIOCRMFF, known->second);
                effects_.erase(known);
            }
            er.retval = 0;
            ::ioctl(virt_, UI_END_FF_ERASE, &er);
        } else if (e.type == EV_FF && real_.fd >= 0) {
            if (const auto known = effects_.find(e.code); known != effects_.end()) {
                input_event play{};
                play.type = EV_FF;
                play.code = static_cast<__u16>(known->second);
                play.value = e.value;
                if (::write(real_.fd, &play, sizeof play) < 0) real_.lost = true;
            }
        }
    }
}
void Daemon::rumble(int strong, int weak, int ms) {
    if (real_.fd < 0) return;
    ff_effect e{};
    e.type = FF_RUMBLE;
    e.id = static_cast<__s16>(test_);
    e.u.rumble.strong_magnitude = static_cast<__u16>(strong);
    e.u.rumble.weak_magnitude = static_cast<__u16>(weak);
    e.replay.length = static_cast<__u16>(ms);
    e = scaled(e, set_.vibration);
    if (::ioctl(real_.fd, EVIOCSFF, &e) < 0) return;
    test_ = e.id;
    input_event play{};
    play.type = EV_FF;
    play.code = static_cast<__u16>(test_);
    play.value = 1;
    if (::write(real_.fd, &play, sizeof play) < 0) std::perror("end4pC-padd: vibration");
}

// After opening it and after dropped events.
void Daemon::refresh() {
    padmap::read(real_.fd, real_.mode, real_.state, &real_.range);
    real_.lost = false;
}

void Daemon::tryOpen(udev_device* dev) {
    const char *node = udev_device_get_devnode(dev), *joystick = udev_device_get_property_value(dev, "ID_INPUT_JOYSTICK");
    if (!node || !joystick || std::strncmp(node, "/dev/input/event", 16) != 0 || real_.fd >= 0) return;
    const bool made = std::strstr(udev_device_get_devpath(dev), "/devices/virtual/") != nullptr;
    const int fd = ::open(node, O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return;
    input_id id{};
    char phys[80] = {}, name[80] = {};
    ::ioctl(fd, EVIOCGID, &id);
    ::ioctl(fd, EVIOCGPHYS(sizeof phys - 1), phys);
    ::ioctl(fd, EVIOCGNAME(sizeof name - 1), name);
    const Id* known = idOf(id.vendor, id.product);
    // (Bluetooth pads of hid-playstation are below /devices/virtual/misc/uhid on some systems: only what uinput made is left out)
    const bool ours = std::strncmp(phys, "end4pC-padd", 11) == 0, uinput = made && std::strstr(udev_device_get_devpath(dev), "uhid") == nullptr;
    if (!known || known->mode == Mode::Android || ours || (g_test ? std::strncmp(name, "fake pad", 8) != 0 : uinput)) { ::close(fd); return; }
    real_ = {};
    real_.fd = fd;
    real_.node = node;
    real_.mode = known->mode;
    real_.link = id.bustype == BUS_BLUETOOTH ? "bluetooth" : *known->link ? known->link : "usb";
    refresh();
    if (set_.bridge) ::ioctl(fd, EVIOCGRAB, 1);  // (also for who opened it before the rule was there)
    effects_.clear();
    test_ = -1;
    if (set_.bridge && openVirtual())
        for (const auto& [theirs, effect] : wanted_) {  // what the game uploaded before the pad went to sleep
            ff_effect f = scaled(effect, set_.vibration);
            f.id = -1;
            if (effect.type == FF_RUMBLE && ::ioctl(fd, EVIOCSFF, &f) >= 0) effects_[theirs] = f.id;
        }
    std::fprintf(stderr, "end4pC-padd: %s (%s, %s)\n", name, padmap::name(real_.mode), real_.link.c_str());
    send();
}
void Daemon::closeReal() {
    if (real_.fd < 0) return;
    ::close(real_.fd);
    real_ = {};
    effects_.clear();
    send();  // (nothing stays pressed)
}
void Daemon::readReal() {
    input_event e[64];
    ssize_t n;
    while ((n = ::read(real_.fd, e, sizeof e)) > 0)
        for (size_t i = 0; i < static_cast<size_t>(n) / sizeof(input_event); i++) {
            if (e[i].type == EV_SYN && e[i].code == SYN_DROPPED) real_.lost = true;
            else if (e[i].type == EV_SYN) { if (real_.lost) refresh(); send(); }
            else if (e[i].type == EV_KEY) key(real_.state, real_.mode, e[i].code, e[i].value != 0);
            else if (e[i].type == EV_ABS) axis(real_.state, e[i].code, e[i].value, real_.range[e[i].code % ABS_CNT]);
        }
    if (n < 0 && errno != EAGAIN && errno != EINTR) { closeReal(); scan(); }
}

void Daemon::scan() {
    udev_enumerate* all = udev_enumerate_new(udev_);
    udev_enumerate_add_match_subsystem(all, "input");
    udev_enumerate_add_match_property(all, "ID_INPUT_JOYSTICK", "1");
    udev_enumerate_scan_devices(all);
    udev_list_entry* entry;
    udev_list_entry_foreach(entry, udev_enumerate_get_list_entry(all))
        if (udev_device* dev = udev_device_new_from_syspath(udev_, udev_list_entry_get_name(entry))) { tryOpen(dev); udev_device_unref(dev); }
    udev_enumerate_unref(all);
}

void Daemon::bridgeChanged() {
    const std::string flag = kRun + "/hide";
    if (set_.bridge) writeFile(flag, "");
    else { ::unlink(flag.c_str()); closeVirtual(); }
    if (real_.fd >= 0) ::ioctl(real_.fd, EVIOCGRAB, set_.bridge ? 1 : 0);
    if (set_.bridge && real_.fd >= 0 && openVirtual()) send();
    if (g_test) return;
    // The rule looks at the flag when a device is added: once more for the one that is here.
    if (std::system("udevadm trigger --action=add --subsystem-match=input --property-match=ID_INPUT_JOYSTICK=1; udevadm trigger --action=add --subsystem-match=hidraw") != 0) std::fprintf(stderr, "end4pC-padd: udevadm failed\n");
}

std::string Daemon::status() const {
    return "mode " + std::string(padmap::name(real_.mode)) + "\nlink " + (real_.fd >= 0 ? real_.link : "none") + "\nvirtual " + (virt_ >= 0 ? "1" : "0") + "\n" + text(set_);
}
std::string Daemon::command(const std::string& line) {
    std::istringstream in(line);
    std::string word, key, value;
    in >> word >> key >> value;
    if (word == "status") return status();
    if (word == "rumble") { rumble(0xc000, 0xc000, 450); return status(); }
    if (word == "replug") { if (!g_test) replug(); return status(); }
    if (word != "set") return "error unknown command\n";
    const Settings before = set_;
    if (!padmap::set(set_, key, value)) return "error unknown setting\n";
    save();
    if (set_.bridge != before.bridge) bridgeChanged();
    if (set_.host != before.host) hostChanged(true);
    send();
    return status();
}

bool Daemon::start() {
    std::error_code ec;
    std::filesystem::create_directories(kRun, ec);
    std::filesystem::create_directories(kState, ec);
    { std::ifstream f(kState + "/settings"); for (std::string k, v; f >> k >> v;) padmap::set(set_, k, v); }
    sigset_t mask;
    sigemptyset(&mask);
    for (const int s : {SIGTERM, SIGINT}) sigaddset(&mask, s);
    sigprocmask(SIG_BLOCK, &mask, nullptr);
    std::signal(SIGPIPE, SIG_IGN);
    signals_ = ::signalfd(-1, &mask, SFD_CLOEXEC | SFD_NONBLOCK);
    sockaddr_un a{};
    a.sun_family = AF_UNIX;
    std::snprintf(a.sun_path, sizeof a.sun_path, "%s/socket", kRun.c_str());
    ::unlink(a.sun_path);
    server_ = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (server_ < 0 || ::bind(server_, reinterpret_cast<sockaddr*>(&a), sizeof a) < 0 || ::listen(server_, 4) < 0) { std::perror("end4pC-padd: socket"); return false; }
    ::chmod(a.sun_path, 0666);  // (any user of this computer may say how the pad behaves; nothing else can be said)
    udev_ = udev_new();
    monitor_ = udev_ ? udev_monitor_new_from_netlink(udev_, "udev") : nullptr;
    if (!monitor_) return false;
    udev_monitor_filter_add_match_subsystem_devtype(monitor_, "input", nullptr);
    udev_monitor_enable_receiving(monitor_);
    hostChanged(false);
    bridgeChanged();
    scan();
    if (real_.fd >= 0 && real_.link != "bluetooth" && (real_.mode == Mode::Xbox) != (set_.host == "xbox") && !g_test) replug();  // it was plugged in before the settings were there
    return true;
}

void Daemon::run() {
    for (;;) {
        pollfd p[5] = {{signals_, POLLIN, 0}, {server_, POLLIN, 0}, {udev_monitor_get_fd(monitor_), POLLIN, 0}, {real_.fd, POLLIN, 0}, {virt_, POLLIN, 0}};
        if (::poll(p, 5, -1) < 0) { if (errno == EINTR) continue; break; }
        if (p[0].revents) break;
        if (p[3].revents && p[3].fd == real_.fd) readReal();
        if (p[4].revents && p[4].fd == virt_) readVirtual();
        if (p[2].revents)
            while (udev_device* dev = udev_monitor_receive_device(monitor_)) {
                const std::string action = udev_device_get_action(dev) ? udev_device_get_action(dev) : "";
                const char* node = udev_device_get_devnode(dev);
                if (action == "add") tryOpen(dev);
                else if (action == "remove" && node && real_.node == node) { closeReal(); scan(); }
                udev_device_unref(dev);
            }
        if (p[1].revents) {
            const int c = ::accept4(server_, nullptr, nullptr, SOCK_CLOEXEC);
            if (c < 0) continue;
            timeval wait{0, 200000};  // (who says nothing does not hold the pad up)
            ::setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, &wait, sizeof wait);
            ::setsockopt(c, SOL_SOCKET, SO_SNDTIMEO, &wait, sizeof wait);
            char b[128] = {};
            if (::read(c, b, sizeof b - 1) > 0) {
                const std::string reply = command(b);
                if (::write(c, reply.data(), reply.size()) < 0) std::perror("end4pC-padd: reply");
            }
            ::close(c);
        }
    }
    closeReal();
    closeVirtual();
    ::unlink((kRun + "/hide").c_str());
    if (!g_test && std::system("udevadm trigger --action=add --subsystem-match=input --property-match=ID_INPUT_JOYSTICK=1; udevadm trigger --action=add --subsystem-match=hidraw") != 0) std::fprintf(stderr, "end4pC-padd: udevadm failed\n");
}
}  // namespace

int main() {
    Daemon d;
    if (!d.start()) return 1;
    d.run();
}
