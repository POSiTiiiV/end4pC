#include "../../src/padd/padmap.h"

#include <cassert>
#include <cstdio>

using namespace padmap;
int main() {
    assert(idOf(0x0281, 0x0112)->mode == Mode::Xbox && idOf(0x0281, 0x9999)->mode == Mode::Xbox && idOf(0x054c, 0x09cc)->mode == Mode::PlayStation && !idOf(0x045e, 0x028e));
    State s;
    key(s, Mode::PlayStation, BTN_WEST, true);  // square, the left one
    assert(s.button[X] && !s.button[Y]);
    s = {};
    key(s, Mode::Xbox, BTN_X, true);
    assert(s.button[X] && !s.button[Y]);
    key(s, Mode::Nintendo, BTN_TR2, true);
    assert(s.rt == 255);
    axis(s, ABS_X, 255, {0, 255}); assert(s.lx == 32767);
    axis(s, ABS_X, 0, {0, 255}); assert(s.lx == -32768);
    axis(s, ABS_Z, 128, {0, 255}); assert(s.lt == 128);

    Settings c;
    State d;
    d.lx = 2000;
    d.rx = 32767;
    assert(set(c, "deadzone", "10"));
    State o = apply(d, c);
    assert(o.lx == 0 && o.rx == 32767);
    c = {};
    d = {};
    d.button[A] = true;
    d.hx = -1;
    set(c, "swapFace", "1");
    set(c, "swapDpad", "1");
    o = apply(d, c);
    assert(o.button[B] && !o.button[A] && o.lx == -32767 && o.hx == 0);

    assert(!set(c, "vibration", "101") && !set(c, "vibration", "-1") && !set(c, "vibration", "") && !set(c, "host", "x; rm") && !set(c, "quirks", "1") && !set(c, "bridge", "2") && !set(c, "deadzone", "99999999999"));
    assert(set(c, "host", "console") && c.host == "console" && set(c, "vibration", "40") && text(c).find("vibration 40\n") != std::string::npos);
    std::puts("ok");
}
