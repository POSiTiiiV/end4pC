#pragma once

#include <algorithm>
#include <ctime>
#include <deque>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

// What Dashboard > System shows of the last hour, and the sensors and switches a laptop has. Only files of the kernel are read, never written, and none
// of them wakes a graphics card that sleeps.
namespace syshistory {

constexpr int kEvery = 30, kSpan = 3600;
struct Point { std::time_t at = 0; double cpu = 0, ram = 0, temp = -1, fan = -1; };  // (cpu and ram 0-1; temp in °C and fan in rpm, -1: there is none)

// The points of the last hour, the oldest first. A clock that was set back starts again.
inline void add(std::deque<Point>& all, const Point& p) {
    if (!all.empty() && p.at < all.back().at) all.clear();
    all.push_back(p);
    while (all.front().at < p.at - kSpan) all.pop_front();
}

inline std::string firstLine(const std::filesystem::path& p) {
    std::ifstream f(p);
    std::string s;
    std::getline(f, s);
    return s;
}
inline double number(const std::filesystem::path& p, double none = -1) {
    std::ifstream f(p);
    double v = 0;
    return f >> v ? v : none;
}
// The folder of a sensor chip by its name ("asus"), empty when this computer does not have it.
inline std::filesystem::path chip(const std::filesystem::path& root, const std::string& name) {
    std::error_code ec;
    for (const auto& e : std::filesystem::directory_iterator(root / "class/hwmon", ec)) if (firstLine(e.path() / "name") == name) return e.path();
    return {};
}
// Fans by name ("cpu_fan"), in rpm.
inline std::vector<std::pair<std::string, double>> fans(const std::filesystem::path& root = "/sys") {
    std::map<std::string, double> found;
    std::error_code ec;
    for (const auto& e : std::filesystem::directory_iterator(root / "class/hwmon", ec))
        for (int i = 1; i <= 4; i++) {
            const std::string n = "fan" + std::to_string(i);
            const double v = number(e.path() / (n + "_input"));
            if (v < 0) continue;
            const std::string label = firstLine(e.path() / (n + "_label"));
            found.emplace(label.empty() ? n : label, v);
        }
    return {found.begin(), found.end()};
}

struct Laptop {
    std::vector<std::pair<std::string, double>> temps, fans;  // °C and rpm
    std::string profile;                                      // the kernel's name of the power profile
    std::vector<std::string> profiles;
    double chargeLimit = -1;                                  // the battery stops at this many percent
    int overdrive = -1, bootSound = -1;                       // switches of an ASUS laptop: 0, 1, or -1 when it has none
};
inline Laptop readLaptop(const std::filesystem::path& root = "/sys") {
    Laptop L;
    for (const auto& [name, chips] : std::vector<std::pair<std::string, std::vector<std::string>>>{{"CPU", {"k10temp", "coretemp", "zenpower"}}, {"Graphics", {"amdgpu"}}, {"SSD", {"nvme"}}, {"Wi-Fi", {"iwlwifi_1", "ath11k_hwmon", "mt7921_phy0"}}})
        for (const std::string& c : chips) {
            const auto dir = chip(root, c);
            const double v = dir.empty() ? -1 : number(dir / "temp1_input");
            if (v <= 0) continue;
            L.temps.emplace_back(name, v / 1000);
            break;
        }
    L.fans = fans(root);
    L.profile = firstLine(root / "firmware/acpi/platform_profile");
    std::ifstream choices(root / "firmware/acpi/platform_profile_choices");
    for (std::string s; choices >> s;) L.profiles.push_back(s);
    std::error_code ec;
    for (const auto& e : std::filesystem::directory_iterator(root / "class/power_supply", ec)) L.chargeLimit = std::max(L.chargeLimit, number(e.path() / "charge_control_end_threshold"));
    const auto asus = root / "devices/platform/asus-nb-wmi";
    L.overdrive = static_cast<int>(number(asus / "panel_od"));
    L.bootSound = static_cast<int>(number(asus / "boot_sound"));
    return L;
}

}  // namespace syshistory
