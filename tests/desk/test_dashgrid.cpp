// The widget grid of the dashboard's Home tab: moving, adding, and the file.
#include "../../src/dashgrid.h"
#include <cstdio>
using namespace dashgrid;

int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #c); ++failures; } } while (0)

bool valid(const Layout& L) {
    Layout seen;
    for (const Spot& s : L) { if (has(seen, s.kind) || !fits(seen, s)) return false; seen.push_back(s); }
    return true;
}
Spot at(const Layout& L, int kind) { for (const Spot& s : L) if (s.kind == kind) return s; return {-1, -1, -1}; }

int main() {
    for (int i = 0; i < 2; i++) {
        const Layout L = defaults(i);
        CHECK(valid(L));
        // Every widget can be dropped on every cell: whatever comes out has all of them and no two on one cell.
        int moved = 0;
        for (const Spot& s : L) for (int y = 0; y < kRows; y++) for (int x = 0; x < kCols; x++)
            if (const auto r = put(L, {s.kind, x, y})) { CHECK(valid(*r) && r->size() == L.size() && at(*r, s.kind) == (Spot{s.kind, x, y})); moved++; }
        std::printf("layout %d: %d drops work\n", i, moved);
        CHECK(moved > 60);
        CHECK(!add(L, Battery));  // (both are full)
    }
    const auto swapped = put(defaults(0), {Music, 5, 0});  // on top of the date, which is as large: they change places, the rest stays
    CHECK(swapped && at(*swapped, Date) == (Spot{Date, 0, 0}) && at(*swapped, Weather) == (Spot{Weather, 3, 0}) && at(*swapped, Rings) == (Spot{Rings, 3, 2}));
    CHECK(!put(defaults(0), {Music, 6, 0}));  // over the edge
    // Free cells that lie apart: the others make room.
    Layout gaps{{Music, 1, 0}, {Date, 5, 0}, {Water, 4, 0}, {Tasks, 0, 2}, {Weather, 3, 2}, {Timer, 6, 2}, {Ai, 6, 3}};
    CHECK(valid(gaps));
    const auto more = add(gaps, User);
    CHECK(more && valid(*more) && more->size() == 8);
    CHECK(!add(gaps, Water));  // (there already)

    Home H = parse("");
    CHECK(H.layout[0] == defaults(0) && H.layout[1] == defaults(1) && H.active == 0 && H.goal == 2000);
    H.active = 1; H.layout[0].clear(); H.day = "2026-12-26"; H.ml = 600; H.goal = 2500;
    const Home back = parse(format(H));
    CHECK(back.active == 1 && back.layout[0].empty() && back.layout[1] == defaults(1) && back.day == H.day && back.ml == 600 && back.goal == 2500);
    const Home broken = parse("nonsense\nlayout daily\nmusic 0 0\nmusic 3 0\nweather 1 1\nteapot 0 0\nwater 9 9\ntasks x y\ndate 5 0\nlayout other\nai 0 0\ndrunk\ngoal -5\n");
    CHECK((broken.layout[0] == Layout{{Music, 0, 0}, {Date, 5, 0}}) && broken.layout[1] == defaults(1) && broken.goal == 500 && broken.ml == 0);
    return failures != 0;
}
