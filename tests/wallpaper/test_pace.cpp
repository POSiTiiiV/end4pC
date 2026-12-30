// How the transitions keep an even rate (src/wallpaper_pace.h).
#include <cstdio>

#include "../../src/wallpaper_pace.h"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); failures++; } } while (0)

int main() {
    const double hz144 = 1000 / 144.0;
    wallpaper::Pace p{hz144};
    for (int i = 0; i < 200; i++) p.painted(3);
    CHECK(p.step == 1);
    p.painted(9);  // two late pictures are a hiccup, not a new rate
    p.painted(9);
    p.painted(3);
    CHECK(p.step == 1);
    p.painted(9);
    CHECK(p.step == 2);  // 72
    for (int i = 0; i < 200; i++) p.painted(i % 5 ? 3 : 9);  // around the limit: it does not go up and down
    CHECK(p.step == 2);
    for (int i = 0; i < 70; i++) p.painted(3);
    CHECK(p.step == 1);
    for (int i = 0; i < 3; i++) p.painted(18);
    CHECK(p.step == 3);  // 48
    for (int i = 0; i < 3; i++) p.painted(90);
    CHECK(p.step == 4);
    wallpaper::Pace slow{1000 / 30.0};
    for (int i = 0; i < 9; i++) slow.painted(60);
    CHECK(slow.step == 1);
    wallpaper::Pace saving{hz144, 2};
    for (int i = 0; i < 100; i++) saving.painted(1);
    CHECK(saving.step == 2);
    return failures ? 1 : 0;
}
