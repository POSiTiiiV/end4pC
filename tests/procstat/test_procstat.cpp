// The parser of /proc/PID/stat and the ranking of programs (src/procstat.h).
#include "../../src/procstat.h"

#include <cassert>
#include <cmath>
#include <cstdio>

int main() {
    using namespace procstat;
    const std::string rest = " S 1 1 1 0 -1 4194304 100 0 0 0 250 50 0 0 20 0 4 0 100 1000000 2560 18446744073709551615 1 1";
    Proc p;
    assert(parse("42 (firefox)" + rest, p) && p.name == "firefox" && p.ticks == 300 && p.rssPages == 2560);
    assert(parse("43 (Web (1) x)" + rest, p) && p.name == "Web (1) x" && p.ticks == 300);
    assert(!parse("", p) && !parse("44 (cut", p) && !parse("44 (cut)", p) && !parse("44 (cut) S 1 2", p) && !parse(") (", p));

    Sample a, b;
    a.procs = {{1, {"web", 100, 256}}, {2, {"web", 100, 256}}, {3, {"idle", 5, 9000}}, {4, {"old", 900, 1}}};
    b.procs = {{1, {"web", 150, 256}}, {2, {"web", 130, 256}}, {3, {"idle", 5, 9000}}, {4, {"new", 950, 1}}, {5, {"born", 70, 1}}};  // (4: the number was used again)
    const auto t = top(a, b, 800, 4096 / 1048576.0, 2);
    assert(t.size() == 2 && t[0].name == "web" && std::fabs(t[0].cpu - 0.1) < 1e-9 && std::fabs(t[0].rssMb - 2) < 1e-9);
    assert(t[1].name == "idle" && t[1].cpu == 0);
    assert(top(a, b, 0, 1, 9).size() == 4);
    assert(read("/nonexistent").procs.empty());
    std::puts("ok");
}
