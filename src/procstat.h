// The programs that use the processor most, from /proc/PID/stat. The processes of one name count as one program (a browser has dozens).
// Reading is split from the arithmetic so tests/procstat can use a made-up directory tree.
#pragma once

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

namespace procstat {
struct Proc { std::string name; unsigned long long ticks = 0; double rssPages = 0; };
struct Program { std::string name; double cpu = 0, rssMb = 0; };  // cpu: 0..1 of the whole processor

// "123 (Web Content) S 1 ... " (the name may have spaces and brackets of its own).
inline bool parse(const std::string& line, Proc& p) {
    const size_t a = line.find('('), b = line.rfind(')');
    if (a == std::string::npos || b == std::string::npos || b <= a || b + 2 >= line.size()) return false;
    unsigned long long user = 0, system = 0;
    long long rss = 0;
    if (std::sscanf(line.c_str() + b + 2, "%*c %*d %*d %*d %*d %*d %*u %*u %*u %*u %*u %llu %llu %*d %*d %*d %*d %*d %*d %*u %*u %lld", &user, &system, &rss) != 3) return false;
    p = {line.substr(a + 1, b - a - 1), user + system, double(std::max(0LL, rss))};
    return true;
}

struct Sample {
    std::map<int, Proc> procs;
    std::chrono::steady_clock::time_point at{};
};
inline Sample read(const std::filesystem::path& root = "/proc") {
    Sample s;
    s.at = std::chrono::steady_clock::now();
    std::error_code ec;
    for (const auto& e : std::filesystem::directory_iterator(root, ec)) {
        const int pid = std::atoi(e.path().filename().c_str());
        if (pid <= 0) continue;
        std::ifstream f(e.path() / "stat");
        std::string line;
        Proc p;
        if (std::getline(f, line) && parse(line, p)) s.procs[pid] = std::move(p);
    }
    return s;
}

// The n busiest programs between two samples; `capacity`: the ticks the whole processor has in that time.
inline std::vector<Program> top(const Sample& before, const Sample& now, double capacity, double pageMb, size_t n) {
    std::map<std::string, Program> by;
    for (const auto& [pid, p] : now.procs) {
        Program& g = by[p.name];
        g.name = p.name;
        g.rssMb += p.rssPages * pageMb;
        const auto old = before.procs.find(pid);
        if (old != before.procs.end() && old->second.name == p.name && p.ticks >= old->second.ticks && capacity > 0) g.cpu += double(p.ticks - old->second.ticks) / capacity;
    }
    std::vector<Program> out;
    for (auto& [name, g] : by) out.push_back(std::move(g));
    std::sort(out.begin(), out.end(), [](const Program& a, const Program& b) { return a.cpu != b.cpu ? a.cpu > b.cpu : a.rssMb > b.rssMb; });
    if (out.size() > n) out.resize(n);
    return out;
}
}  // namespace procstat
