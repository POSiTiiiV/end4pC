// What a real gamepad says, as one Xbox pad. For end4pC-padd and for the 3D gamepad of the shell; tests/padd/test_padmap.cpp.
#pragma once

#include <linux/input.h>
#include <sys/ioctl.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>

namespace padmap {

// How the pad introduces itself. The Blitz picks one of these itself, from the way the computer asks (docs/gamepad.md).
enum class Mode { None, Xbox, PlayStation, Nintendo, Android, DInput };  // (the service leaves the last two alone)
inline const char* name(Mode m) {
    constexpr const char* names[] = {"none", "xbox", "playstation", "nintendo", "android", "dinput"};
    return names[static_cast<int>(m)];
}
struct Id { uint16_t vendor, product; Mode mode; const char* link; };  // product 0: any; link "": ask the bus
constexpr Id kIds[] = {{0x0281, 0x0112, Mode::Xbox, "dongle"}, {0x0281, 0x0080, Mode::Xbox, "cable"}, {0x0281, 0, Mode::Xbox, ""}, {0x054c, 0x09cc, Mode::PlayStation, "cable"},
                       {0x057e, 0x2009, Mode::Nintendo, "dongle"}, {0x20bc, 0x5001, Mode::Android, "dongle"}, {0x05ac, 0x033e, Mode::Android, "cable"},
                       {0x2564, 0x0578, Mode::DInput, "cable"}};
inline const Id* idOf(uint16_t vendor, uint16_t product) {
    for (const Id& i : kIds) if (i.vendor == vendor && (!i.product || i.product == product)) return &i;
    return nullptr;
}

struct Settings {
    int vibration = 100;  // percent of what the game asks for
    int deadzone = 0;     // percent of the way of a stick
    bool swapFace = false, swapDpad = false, bridge = true;
    std::string host = "xbox";  // "console": the pad takes this computer for a console (Nintendo on the dongle, PS4 on the cable)
};

struct State {
    std::array<bool, 11> button{};  // kButtons
    int lx = 0, ly = 0, rx = 0, ry = 0, lt = 0, rt = 0, hx = 0, hy = 0;  // sticks -32768..32767, triggers 0..255, the D-pad -1..1
    bool operator==(const State&) const = default;
};
enum Button { A, B, X, Y, LB, RB, Back, Start, Home, L3, R3 };
constexpr int kButtons[] = {BTN_A, BTN_B, BTN_X, BTN_Y, BTN_TL, BTN_TR, BTN_SELECT, BTN_START, BTN_MODE, BTN_THUMBL, BTN_THUMBR};  // the codes of the kernel's Xbox driver

struct Range { int min = -32768, max = 32767; };
inline int scale(int v, Range r, int lo, int hi) {
    if (r.max <= r.min) return lo;
    return static_cast<int>(std::lround(lo + (std::clamp(v, r.min, r.max) - r.min) * static_cast<double>(hi - lo) / (r.max - r.min)));
}

// The kernel names X and Y differently for an Xbox pad (BTN_X is the left one) and for the others (BTN_NORTH, the same number, is the upper one).
inline void key(State& s, Mode mode, int code, bool down) {
    if (mode != Mode::Xbox) code = code == BTN_NORTH ? BTN_Y : code == BTN_WEST ? BTN_X : code;
    for (size_t i = 0; i < std::size(kButtons); i++) if (kButtons[i] == code) s.button[i] = down;
    if (mode == Mode::Nintendo && code == BTN_TL2) s.lt = down ? 255 : 0;  // (its triggers are buttons)
    if (mode == Mode::Nintendo && code == BTN_TR2) s.rt = down ? 255 : 0;
}
inline void axis(State& s, int code, int v, Range r) {
    switch (code) {
    case ABS_X: s.lx = scale(v, r, -32768, 32767); break;
    case ABS_Y: s.ly = scale(v, r, -32768, 32767); break;
    case ABS_RX: s.rx = scale(v, r, -32768, 32767); break;
    case ABS_RY: s.ry = scale(v, r, -32768, 32767); break;
    case ABS_Z: s.lt = scale(v, r, 0, 255); break;
    case ABS_RZ: s.rt = scale(v, r, 0, 255); break;
    case ABS_HAT0X: s.hx = std::clamp(v, -1, 1); break;
    case ABS_HAT0Y: s.hy = std::clamp(v, -1, 1); break;
    default: break;
    }
}

// The state as it is now, not as the events told. False: the pad is gone.
inline bool read(int fd, Mode mode, State& out, std::array<Range, ABS_CNT>* ranges = nullptr) {
    std::array<unsigned char, KEY_CNT / 8 + 1> keys{};
    if (::ioctl(fd, EVIOCGKEY(keys.size()), keys.data()) < 0) return false;
    State s;
    for (int c = BTN_SOUTH; c <= BTN_THUMBR; c++) if (keys[static_cast<size_t>(c / 8)] >> (c % 8) & 1) key(s, mode, c, true);
    for (const int a : {ABS_X, ABS_Y, ABS_RX, ABS_RY, ABS_Z, ABS_RZ, ABS_HAT0X, ABS_HAT0Y}) {
        input_absinfo info{};
        if (::ioctl(fd, EVIOCGABS(a), &info) < 0 || info.maximum <= info.minimum) continue;
        axis(s, a, info.value, {info.minimum, info.maximum});
        if (ranges) (*ranges)[static_cast<size_t>(a)] = {info.minimum, info.maximum};
    }
    out = s;
    return true;
}

// Round, and what is left of the way still reaches the edge.
inline void deadzone(int& x, int& y, int percent) {
    if (percent <= 0) return;
    const double cut = 32767.0 * std::min(percent, 90) / 100, len = std::hypot(x, y);
    if (len <= cut) { x = y = 0; return; }
    const double f = std::min(1.0, (len - cut) / (32767.0 - cut)) * 32767.0 / len;
    x = std::clamp(static_cast<int>(std::lround(x * f)), -32768, 32767);
    y = std::clamp(static_cast<int>(std::lround(y * f)), -32768, 32767);
}

// What the game gets.
inline State apply(State s, const Settings& c) {
    if (c.swapFace) { std::swap(s.button[A], s.button[B]); std::swap(s.button[X], s.button[Y]); }
    deadzone(s.lx, s.ly, c.deadzone);
    deadzone(s.rx, s.ry, c.deadzone);
    if (c.swapDpad) {
        const int hx = s.lx > 16384 ? 1 : s.lx < -16384 ? -1 : 0, hy = s.ly > 16384 ? 1 : s.ly < -16384 ? -1 : 0;
        s.lx = s.hx * 32767;
        s.ly = s.hy * 32767;
        s.hx = hx;
        s.hy = hy;
    }
    return s;
}

// "swapFace 1" from the socket or the file. False: no such setting or value.
inline bool set(Settings& c, const std::string& key, const std::string& value) {
    if (key == "host") { if (value != "xbox" && value != "console") return false; c.host = value; return true; }
    if (value.empty() || value.size() > 3 || value.find_first_not_of("0123456789") != value.npos) return false;
    const int v = std::stoi(value);
    if (key == "vibration" && v <= 100) c.vibration = v;
    else if (key == "deadzone" && v <= 50) c.deadzone = v;
    else if (key == "swapFace" && v <= 1) c.swapFace = v;
    else if (key == "swapDpad" && v <= 1) c.swapDpad = v;
    else if (key == "bridge" && v <= 1) c.bridge = v;
    else return false;
    return true;
}
inline std::string text(const Settings& c) {
    return "host " + c.host + "\nvibration " + std::to_string(c.vibration) + "\ndeadzone " + std::to_string(c.deadzone) + "\nswapFace " + std::to_string(c.swapFace) + "\nswapDpad " + std::to_string(c.swapDpad) +
           "\nbridge " + std::to_string(c.bridge) + "\n";
}

}  // namespace padmap
