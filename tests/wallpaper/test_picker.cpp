// The movement of the picker styles (src/picker_layout.h). `meson test -C build picker`
#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <vector>

#include "../../src/picker_layout.h"

int main() {
    using namespace picker;
    assert(wrap(-1, 5) == 4 && wrap(12, 5) == 2 && wrap(3, 0) == 0);
    for (bool bounce : {false, true}) {
        Spring s;
        s.to = 3;
        double most = 0;
        for (int i = 0; i < 200 && s.moving(); i++) { s.step(0.016, 1, bounce); most = std::max(most, s.x); }
        assert(!s.moving() && s.x == 3 && (most > 3.01) == bounce && most < 3.5);
    }
    for (double cam = -2; cam <= 2; cam += 0.01) {  // the open card is in the middle, the cards never overlap and never jump
        const SliceRow row{cam, 800, 100, 10}, next{cam + 0.01, 800, 100, 10};
        for (long i = -5; i < 5; i++) {
            assert(std::abs(row.centre(i + 1) - row.centre(i) - row.width(i) / 2 - row.width(i + 1) / 2 - 10) < 1e-6);
            assert(std::abs(row.centre(i) - next.centre(i)) < 10);
        }
    }
    assert(std::abs((SliceRow{2, 800, 100, 10}.centre(2))) < 1e-9 && SliceRow({2, 800, 100, 10}).width(2) == 800);
    const int w = 101, h = 57, margin = 20;  // (not a whole number of grains)
    std::vector<uint32_t> a(w * h, 0xff102030u), b(w * h, 0xffd0c0b0u);
    for (int i = 0; i < w * h; i++) { a[i] += i % 200; b[i] -= i % 100; }
    for (const char* shape : {"donut", "globe", "galaxy", "tornado"}) for (int grain : {2, 5}) for (float t : {0.0f, 0.5f, 1.0f}) {
        std::vector<uint32_t> out((w + 2 * margin) * (h + 2 * margin));
        sand({out.data(), w + 2 * margin, h + 2 * margin, w + 2 * margin}, {a.data(), w, h, w}, {b.data(), w, h, w}, margin, margin, t, shape, grain);
        bool old = true, now = true;
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
            const uint32_t p = out[(y + margin) * (w + 2 * margin) + x + margin];
            old &= p == a[y * w + x];
            now &= p == b[y * w + x];
        }
        assert(old == (t == 0) && now == (t == 1));
    }
    assert(blend(0xffffffffu, 0xffffffffu, 0.5f, 3) == 0xffffffffu && blend(0, 0, 0.5f, 2) == 0);
    std::puts("picker ok");
}
