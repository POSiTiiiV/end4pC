#pragma once
// The widgets of the dashboard's Home tab: a grid of 8 x 4 cells, two layouts, and the file they are kept in. Every widget has one size.
#include <algorithm>
#include <cstdlib>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace dashgrid {
constexpr int kCols = 8, kRows = 4;
struct Kind { const char *id, *icon, *name; int w, h; };
enum { Music, Date, Weather, Tasks, Rings, Ai, Timer, Toggles, Note, Water, Battery, Sliders, User, Shortcuts, kKinds };
constexpr Kind kKind[kKinds] = {
    {"music", "music-note", "Music", 3, 2}, {"date", "calendar", "Date", 3, 2}, {"weather", "cloud-sun", "Weather", 2, 2},
    {"tasks", "checklist", "Tasks", 2, 2}, {"rings", "cpu", "System", 3, 1}, {"ai", "claude", "AI usage", 2, 1},
    {"timer", "hourglass", "Timer", 2, 1}, {"toggles", "settings-minimalistic", "Quick toggles", 3, 1}, {"note", "pen", "Quick note", 3, 1},
    {"water", "cup-paper", "Water", 1, 2}, {"battery", "battery-half", "Battery", 1, 1}, {"sliders", "volume-loud", "Volume and light", 2, 1},
    {"user", "user-circle", "Profile", 2, 1}, {"shortcuts", "folder", "Shortcuts", 3, 1}};

struct Spot { int kind = 0, x = 0, y = 0; bool operator==(const Spot&) const = default; };
using Layout = std::vector<Spot>;

inline int kindOf(const std::string& id) {
    for (int i = 0; i < kKinds; i++) if (id == kKind[i].id) return i;
    return -1;
}
inline bool has(const Layout& L, int kind) { return std::any_of(L.begin(), L.end(), [&](const Spot& s) { return s.kind == kind; }); }
inline bool overlap(const Spot& a, const Spot& b) {
    const Kind &A = kKind[a.kind], &B = kKind[b.kind];
    return a.x < b.x + B.w && b.x < a.x + A.w && a.y < b.y + B.h && b.y < a.y + A.h;
}
inline bool fits(const Layout& L, const Spot& s) {
    const Kind& K = kKind[s.kind];
    return s.x >= 0 && s.y >= 0 && s.x + K.w <= kCols && s.y + K.h <= kRows && std::none_of(L.begin(), L.end(), [&](const Spot& o) { return overlap(o, s); });
}
// Finds a place for all of `rest` (from its index `at` on) next to what is in L, each as near to where it is now as it can.
inline bool settle(Layout& L, const Layout& rest, size_t at, int& tries) {
    if (at == rest.size()) return true;
    const Spot& s = rest[at];
    Layout where;
    for (int y = 0; y < kRows; y++) for (int x = 0; x < kCols; x++) if (const Spot c{s.kind, x, y}; fits(L, c)) where.push_back(c);
    const auto far = [&](const Spot& c) { return (c.x - s.x) * (c.x - s.x) + (c.y - s.y) * (c.y - s.y); };
    std::stable_sort(where.begin(), where.end(), [&](const Spot& a, const Spot& b) { return far(a) < far(b); });
    for (const Spot& c : where) {
        if (--tries < 0) return false;
        L.push_back(c);
        if (settle(L, rest, at + 1, tries)) return true;
        L.pop_back();
    }
    return false;
}
// The layout with `s` in it, at that place: what is in the way makes room, and if that is not enough the others move too. Nothing: no room.
inline std::optional<Layout> put(const Layout& old, const Spot& s) {
    if (!fits({}, s)) return {};
    Layout still{s}, away, others;
    for (const Spot& o : old) if (o.kind != s.kind) { (overlap(o, s) ? away : still).push_back(o); others.push_back(o); }
    const auto big = [](const Spot& a, const Spot& b) { return kKind[a.kind].w * kKind[a.kind].h > kKind[b.kind].w * kKind[b.kind].h; };
    std::stable_sort(away.begin(), away.end(), big);
    std::stable_sort(others.begin(), others.end(), big);
    int tries = 2000;
    if (settle(still, away, 0, tries)) return still;
    Layout fresh{s};
    tries = 2000;
    if (settle(fresh, others, 0, tries)) return fresh;
    return {};
}
// With one more widget, at the first place that works.
inline std::optional<Layout> add(const Layout& L, int kind) {
    int used = kKind[kind].w * kKind[kind].h;
    for (const Spot& s : L) used += kKind[s.kind].w * kKind[s.kind].h;
    if (used > kCols * kRows || has(L, kind)) return {};
    Layout free;
    if (int tries = 100; settle(free = L, {{kind, 0, 0}}, 0, tries)) return free;
    for (int y = 0; y < kRows; y++) for (int x = 0; x < kCols; x++) if (auto r = put(L, {kind, x, y})) return r;
    return {};
}

inline Layout defaults(int i) {
    if (i == 1) return {{Date, 0, 0}, {Tasks, 3, 0}, {Note, 5, 0}, {Shortcuts, 5, 1}, {Music, 0, 2}, {Timer, 3, 2}, {Ai, 3, 3}, {Rings, 5, 2}, {Toggles, 5, 3}};
    return {{Music, 0, 0}, {Weather, 3, 0}, {Date, 5, 0}, {Water, 0, 2}, {Tasks, 1, 2}, {Rings, 3, 2}, {Ai, 6, 2}, {Toggles, 3, 3}, {Sliders, 6, 3}};
}
struct Home {
    int active = 0;
    Layout layout[2] = {defaults(0), defaults(1)};
    std::string day;       // the day `ml` was drunk on (YYYY-MM-DD)
    int ml = 0, goal = 2000;
};
constexpr const char* kLayoutId[2] = {"daily", "work"};

// A line that makes no sense (a widget of a later version, one on top of another) is left out.
inline Home parse(const std::string& text) {
    Home H;
    Layout* L = nullptr;
    std::istringstream in(text);
    for (std::string line; std::getline(in, line);) {
        std::istringstream ls(line);
        std::string word, a;
        ls >> word;
        if (word == "active") { ls >> a; H.active = a == kLayoutId[1]; }
        else if (word == "layout") { ls >> a; L = a == kLayoutId[0] ? &H.layout[0] : a == kLayoutId[1] ? &H.layout[1] : nullptr; if (L) L->clear(); }
        else if (word == "drunk") { int ml = 0; if (ls >> a >> ml) { H.day = a; H.ml = std::clamp(ml, 0, 20000); } }
        else if (word == "goal") { int ml = 0; if (ls >> ml) H.goal = std::clamp(ml, 500, 6000); }
        else if (L) { Spot s{kindOf(word)}; if (s.kind >= 0 && ls >> s.x >> s.y && !has(*L, s.kind) && fits(*L, s)) L->push_back(s); }
    }
    return H;
}
inline std::string format(const Home& H) {
    std::ostringstream out;
    out << "active " << kLayoutId[H.active] << "\ndrunk " << (H.day.empty() ? "-" : H.day) << ' ' << H.ml << "\ngoal " << H.goal << '\n';
    for (int i = 0; i < 2; i++) {
        out << "layout " << kLayoutId[i] << '\n';
        for (const Spot& s : H.layout[i]) out << kKind[s.kind].id << ' ' << s.x << ' ' << s.y << '\n';
    }
    return out.str();
}
}
