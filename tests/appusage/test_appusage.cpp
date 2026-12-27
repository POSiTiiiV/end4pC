// The most used apps (src/appusage.h).
#include "../../src/appusage.h"

#include <cassert>
#include <cstdio>

int main() {
    using namespace appusage;
    Uses u;
    const std::time_t t = 1800000000, day = 86400;
    assert(note(u, "zen", t) && !note(u, "zen", t + 60) && note(u, "zen", t + 300) && !note(u, "", t));
    assert(note(u, "kitty", t + 300));
    assert((top(u, t + 300, 9) == std::vector<std::string>{"zen", "kitty"}) && top(u, t, 1).size() == 1);
    assert(std::fabs(worth({2, t}, t + 7 * day) - 1) < 1e-9);
    for (int d = 1; d <= 5; d++) note(u, "code editor", t + 30 * day + d * 3600);  // a new favourite passes the one from last month
    assert(top(u, t + 31 * day, 9).front() == "code editor");
    assert(top(u, t + 400 * day, 9).empty());
    assert(note(u, "zen", t - day));  // the clock was set back
    const Uses back = parse(text(u));
    assert(back.size() == u.size() && back.at("code editor").at == u.at("code editor").at && std::fabs(back.at("kitty").score - 1) < 1e-6);
    assert(parse("x\t1\tzen\n1\t0\tzen\nnan\t5\tzen\n1\t5\t\n\n").empty());
    std::puts("ok");
}
