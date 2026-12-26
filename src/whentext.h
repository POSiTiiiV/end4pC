// A typed line with a day or a time in it: "tomorrow 15:00 dentist", "pay rent 2 jan", "fri 9:00-10:00 standup". The words for them are looked for at
// the start and at the end of the line; what is left is the title. Included by the shell (the Calendar and Tasks tabs) and by tests/text/test_whentext.cpp.
#pragma once
#include <chrono>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <sstream>
#include <string>
#include <vector>

namespace whentext {
struct When {
    int day = 0;             // yyyymmdd, 0: none named
    int from = -1, to = -1;  // minutes of the day, -1: none
    std::string title;
};

inline int keyOf(const std::tm& t) { return (t.tm_year + 1900) * 10000 + (t.tm_mon + 1) * 100 + t.tm_mday; }
// (without mktime: a thread may ask too, while the world clock changes the zone of the process)
inline std::tm noon(int key, int more = 0) {
    using namespace std::chrono;
    const sys_days at = sys_days{year{key / 10000} / month{static_cast<unsigned>(key / 100 % 100)} / day{static_cast<unsigned>(key % 100)}} + days{more};
    const year_month_day d{at};
    std::tm t{};
    t.tm_year = static_cast<int>(d.year()) - 1900; t.tm_mon = static_cast<int>(static_cast<unsigned>(d.month())) - 1; t.tm_mday = static_cast<int>(static_cast<unsigned>(d.day()));
    t.tm_hour = 12; t.tm_wday = static_cast<int>(weekday{at}.c_encoding()); t.tm_yday = static_cast<int>((at - sys_days{d.year() / January / 1}).count()); t.tm_isdst = -1;
    return t;
}
inline int addDays(int key, int n) { return keyOf(noon(key, n)); }
inline bool isDay(int y, int m, int d) { return y >= 1900 && y < 3000 && m >= 1 && m <= 12 && d >= 1 && keyOf(noon(y * 10000 + m * 100 + d)) == y * 10000 + m * 100 + d; }

// The place of a word in a list of names, by its full name or its first three letters.
inline int named(const std::string& w, const char* const* names, int n, bool brief) {
    for (int i = 0; i < n; i++) if (w == names[i] || (brief && w.size() == 3 && std::strncmp(w.c_str(), names[i], 3) == 0)) return i;
    return -1;
}
// "15:00", "3pm", "3:30pm"; `bare`: "15" too.
inline int clock(const std::string& s, bool bare) {
    int h = 0, m = 0, n = 0;
    if (std::sscanf(s.c_str(), "%2d:%2d%n", &h, &m, &n) != 2) { m = 0; if (std::sscanf(s.c_str(), "%2d%n", &h, &n) != 1) return -1; }
    const std::string half = s.substr(static_cast<size_t>(n));
    if (half == "am" || half == "pm") { if (h < 1 || h > 12) return -1; h = h % 12 + (half == "pm" ? 12 : 0); }
    else if (!half.empty() || (!bare && s.find(':') == std::string::npos)) return -1;
    return h >= 0 && h < 24 && m >= 0 && m < 60 ? h * 60 + m : -1;
}

// Is the phrase (all of it, in small letters) a day or a time? A day only when `W` has none yet, the same for a time.
inline bool take(std::string p, const std::tm& now, bool dayOnly, When& W) {
    static const char* const kDays[7] = {"sunday", "monday", "tuesday", "wednesday", "thursday", "friday", "saturday"};
    static const char* const kMonths[12] = {"january", "february", "march", "april", "may", "june", "july", "august", "september", "october", "november", "december"};
    bool at = false;
    for (const char* lead : {"at ", "on ", "by ", "next "}) if (p.rfind(lead, 0) == 0) { at = lead[0] == 'a'; p.erase(0, std::strlen(lead)); break; }
    const int today = keyOf(now);
    char word[16] = {}, more[16] = {};
    int a = 0, b = 0, c = 0, n = 0;
    const auto all = [&] { return n > 0 && static_cast<size_t>(n) == p.size(); };
    if (!W.day) {
        if (p == "today") { W.day = today; return true; }
        if (p == "tomorrow") { W.day = addDays(today, 1); return true; }
        if (const int d = named(p, kDays, 7, !dayOnly); d >= 0) { W.day = addDays(today, (d - now.tm_wday + 6) % 7 + 1); return true; }
        if (std::sscanf(p.c_str(), "in %4d %15[a-z]%n", &a, word, &n) == 2 && all()) {
            const std::string u = word;
            const int days = u == "day" || u == "days" ? 1 : u == "week" || u == "weeks" ? 7 : 0;
            if (days) { W.day = addDays(today, a * days); return true; }
        }
        n = 0;
        if (std::sscanf(p.c_str(), "%4d-%2d-%2d%n", &a, &b, &c, &n) == 3 && all() && isDay(a, b, c)) { W.day = a * 10000 + b * 100 + c; return true; }
        n = 0;
        if (std::sscanf(p.c_str(), "%2d.%2d.%4d%n", &a, &b, &c, &n) == 3 && all() && isDay(c, b, a)) { W.day = c * 10000 + b * 100 + a; return true; }
        // the day of a month, with or without the year: "24.12.", "2 jan", "jan 2 2027"
        int d = 0, m = -1, y = 0;
        n = 0;
        if (std::sscanf(p.c_str(), "%2d.%2d.%n", &a, &b, &n) == 2 && all()) { d = a; m = b - 1; }
        else {
            std::istringstream in(p);
            std::string w1, w2, w3, w4;
            in >> w1 >> w2 >> w3 >> w4;
            const bool first = !w1.empty() && std::isdigit(static_cast<unsigned char>(w1[0]));
            const std::string& num = first ? w1 : w2;
            n = 0;
            if (w4.empty() && std::sscanf(num.c_str(), "%2d%n%15s", &d, &n, more) >= 1 && (static_cast<size_t>(n) == num.size() || !std::strcmp(more, ".") || !std::strcmp(more, "st") || !std::strcmp(more, "nd") || !std::strcmp(more, "rd") || !std::strcmp(more, "th")))
                m = named(first ? w2 : w1, kMonths, 12, true);
            if (!w3.empty() && (w3.size() != 4 || std::sscanf(w3.c_str(), "%4d", &y) != 1)) m = -1;
        }
        if (m >= 0) {
            if (!y) { y = now.tm_year + 1900; if (y * 10000 + (m + 1) * 100 + d < today) y++; }
            if (isDay(y, m + 1, d)) { W.day = y * 10000 + (m + 1) * 100 + d; return true; }
        }
    }
    if (dayOnly || W.from >= 0) return false;
    if (const size_t dash = p.find('-'); dash != std::string::npos) {
        const int f = clock(p.substr(0, dash), true), t = clock(p.substr(dash + 1), true);
        if (f < 0 || t <= f || (clock(p.substr(0, dash), false) < 0 && clock(p.substr(dash + 1), false) < 0)) return false;
        W.from = f; W.to = t;
        return true;
    }
    W.from = clock(p, at);
    return W.from >= 0;
}

inline When parse(const std::string& line, const std::tm& now, bool dayOnly = false) {
    When W;
    std::vector<std::string> words, low;
    std::istringstream in(line);
    for (std::string w; in >> w;) {
        words.push_back(w);
        for (char& c : w) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
        low.push_back(w);
    }
    size_t a = 0, b = words.size();
    const auto end = [&](bool front) {
        for (size_t n = std::min<size_t>(4, b - a); n > 0; n--) {
            std::string p;
            for (size_t i = 0; i < n; i++) p += (i ? " " : "") + low[(front ? a : b - n) + i];
            if (take(p, now, dayOnly, W)) { if (front) a += n; else b -= n; return true; }
        }
        return false;
    };
    while (a < b && end(true)) {}
    while (a < b && end(false)) {}
    for (size_t i = a; i < b; i++) W.title += (i > a ? " " : "") + words[i];
    return W;
}
}  // namespace whentext
