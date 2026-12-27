#pragma once

#include <algorithm>
#include <cmath>
#include <ctime>
#include <map>
#include <sstream>
#include <string>
#include <vector>

// Which apps are used most, for the first rows of the app grids. A use counts when a window of the app comes to the front, at most once in five minutes,
// and is worth half after a week: what is used now rises, what is left alone sinks. Only the app's id, a number and a time are kept.
namespace appusage {

constexpr double kHalfLife = 7 * 24 * 3600.0;
constexpr int kEvery = 300;
struct Use { double score = 0; std::time_t at = 0; };
using Uses = std::map<std::string, Use>;

inline double worth(const Use& u, std::time_t now) { return u.score * std::pow(0.5, std::max(0.0, std::difftime(now, u.at)) / kHalfLife); }
// True when it was counted (and should be saved).
inline bool note(Uses& all, const std::string& id, std::time_t now) {
    if (id.empty()) return false;
    Use& u = all[id];
    if (u.at && now >= u.at && now - u.at < kEvery) return false;
    u = {worth(u, now) + 1, now};
    return true;
}
// The most used ones, the best first.
inline std::vector<std::string> top(const Uses& all, std::time_t now, size_t most) {
    std::vector<std::pair<double, std::string>> v;
    for (const auto& [id, u] : all) if (const double w = worth(u, now); w >= 0.1) v.emplace_back(-w, id);
    std::sort(v.begin(), v.end());
    std::vector<std::string> out;
    for (size_t i = 0; i < v.size() && i < most; i++) out.push_back(v[i].second);
    return out;
}
inline std::string text(const Uses& all) {
    std::ostringstream out;
    for (const auto& [id, u] : all) out << u.score << '\t' << static_cast<long long>(u.at) << '\t' << id << '\n';
    return out.str();
}
inline Uses parse(const std::string& s) {
    Uses all;
    std::istringstream in(s);
    for (std::string line; std::getline(in, line);) {
        std::istringstream f(line);
        double score = 0;
        long long at = 0;
        std::string id;
        if (f >> score >> at && f.get() == '\t' && std::getline(f, id) && !id.empty() && std::isfinite(score) && score > 0 && at > 0) all[id] = {score, static_cast<std::time_t>(at)};
    }
    return all;
}

}  // namespace appusage
