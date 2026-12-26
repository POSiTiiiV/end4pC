#include "../../src/whentext.h"
#include <cassert>
#include <cstdlib>

int main() {
    std::tm now = whentext::noon(20261226);  // a Saturday
    const auto is = [&](const char* line, int day, int from, int to, const char* title, bool dayOnly = false) {
        const whentext::When w = whentext::parse(line, now, dayOnly);
        if (w.day != day || w.from != from || w.to != to || w.title != title) { std::printf("%s -> %d %d %d '%s'\n", line, w.day, w.from, w.to, w.title.c_str()); std::abort(); }
    };
    is("tomorrow 15:00 dentist", 20261227, 900, -1, "dentist");
    is("Dentist tomorrow at 3pm", 20261227, 900, -1, "Dentist");
    is("fri 9:00-10:30 Stand up", 20270101, 540, 630, "Stand up");
    is("saturday party", 20270102, -1, -1, "party");
    is("next monday at 15 call Bob", 20261228, 900, -1, "call Bob");
    is("in 2 weeks holiday", 20270109, -1, -1, "holiday");
    is("24.12. gifts", 20271224, -1, -1, "gifts");
    is("3.2.2027 9am exam", 20270203, 540, -1, "exam");
    is("exam 2027-02-28", 20270228, -1, -1, "exam");
    is("2 Jan brunch 11:30", 20270102, 690, -1, "brunch");
    is("jan 2nd 2028 brunch", 20280102, -1, -1, "brunch");
    is("30 feb nothing", 0, -1, -1, "30 feb nothing");
    is("buy 2 apples", 0, -1, -1, "buy 2 apples");
    is("25:00 x", 0, -1, -1, "25:00 x");
    is("lunch 12:00", 0, 720, -1, "lunch");
    is("tomorrow", 20261227, -1, -1, "");
    is("", 0, -1, -1, "");
    // a task: only days, and no short names of them
    is("Pay rent friday", 20270101, -1, -1, "Pay rent", true);
    is("Watch the sun", 0, -1, -1, "Watch the sun", true);
    is("Call at 15:00", 0, -1, -1, "Call at 15:00", true);
    assert(whentext::addDays(20261231, 1) == 20270101 && whentext::addDays(20280228, 1) == 20280229);
    assert(whentext::noon(20261226).tm_wday == 6 && whentext::noon(20261226).tm_yday == 359 && whentext::addDays(20270101, -1) == 20261231);
    std::puts("ok");
}
