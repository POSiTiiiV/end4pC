// The last hour of Dashboard > System and the sensors of a laptop (src/syshistory.h), with a pretend /sys.
#include "../../src/syshistory.h"

#include <cassert>
#include <cstdio>
#include <cstdlib>

int main() {
    using namespace syshistory;
    std::deque<Point> all;
    for (int i = 0; i <= 200; i++) add(all, {1000 + i * 30, 0.5, 0.5, 40, 0});
    assert(all.size() == 121 && all.back().at == 7000 && all.front().at == 3400);
    add(all, {500000, 0, 0, 0, 0});  // the computer slept
    assert(all.size() == 1);
    add(all, {400, 0, 0, 0, 0});     // the clock was set back
    assert(all.size() == 1 && all.front().at == 400);

    char name[] = "/tmp/syshistoryXXXXXX";
    const std::filesystem::path sys = mkdtemp(name);
    const auto put = [&](const char* path, const char* text) { std::filesystem::create_directories((sys / path).parent_path()); std::ofstream(sys / path) << text << "\n"; };
    Laptop none = readLaptop(sys);
    assert(none.temps.empty() && none.fans.empty() && none.profile.empty() && none.chargeLimit == -1 && none.overdrive == -1);
    put("class/hwmon/hwmon0/name", "k10temp"); put("class/hwmon/hwmon0/temp1_input", "50125");
    put("class/hwmon/hwmon3/name", "asus"); put("class/hwmon/hwmon3/fan1_input", "0"); put("class/hwmon/hwmon3/fan1_label", "cpu_fan"); put("class/hwmon/hwmon3/fan2_input", "2400");
    put("firmware/acpi/platform_profile", "quiet"); put("firmware/acpi/platform_profile_choices", "quiet balanced performance");
    put("class/power_supply/BAT0/charge_control_end_threshold", "80"); put("devices/platform/asus-nb-wmi/panel_od", "1");
    const Laptop L = readLaptop(sys);
    assert(L.temps.size() == 1 && L.temps[0].first == "CPU" && L.temps[0].second == 50.125);
    assert(L.fans.size() == 2 && L.fans[0].first == "cpu_fan" && L.fans[0].second == 0 && L.fans[1].first == "fan2" && L.fans[1].second == 2400);
    assert(L.profile == "quiet" && L.profiles.size() == 3 && L.chargeLimit == 80 && L.overdrive == 1 && L.bootSound == -1);
    std::filesystem::remove_all(sys);
    std::puts("ok");
}
