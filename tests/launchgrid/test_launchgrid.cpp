// The keys in the launcher's grid of apps (src/launchgrid.h).
#include "../../src/launchgrid.h"

#include <cassert>
#include <cstdio>

int main() {
    using namespace launchgrid;
    assert(move(-1, 0, Go::Down) == -1 && move(-1, 12, Go::Down) == 0 && move(-1, 12, Go::Up) == -1);
    assert(move(0, 12, Go::Left) == 0 && move(11, 12, Go::Right) == 11 && move(4, 12, Go::Right) == 5);
    assert(move(3, 12, Go::Up) == -1 && move(7, 12, Go::Up) == 2);
    assert(move(3, 12, Go::Down) == 8 && move(8, 12, Go::Down) == 11 && move(11, 12, Go::Down) == 11);  // (the last row is short)
    assert(move(2, 100, Go::PageDown) == 22 && move(22, 100, Go::PageUp) == 2 && move(7, 100, Go::PageUp) == 2);
    assert(move(50, 100, Go::Home) == 0 && move(0, 100, Go::End) == 99);
    assert(maxScroll(0) == 0 && maxScroll(20) == 0 && maxScroll(21) == 1);
    assert(scrollTo(-1, 3) == 0 && scrollTo(19, 0) == 0 && scrollTo(20, 0) == 1 && scrollTo(4, 2) == 0 && scrollTo(12, 1) == 1);
    std::puts("ok");
}
