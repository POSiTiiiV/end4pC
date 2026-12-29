#include "../../src/weather_units.h"

#include <cstdio>

static int g_fail = 0, g_run = 0;
#define CHECK(c) do { g_run++; if (!(c)) { g_fail++; std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

int main() {
    using namespace weather;
    CHECK(validWindUnit("kmh") && validWindUnit("mph"));
    CHECK(!validWindUnit("") && !validWindUnit("knots"));
    CHECK(formatWind(27, "kmh") == "27 km/h");
    CHECK(formatWind(27, "mph") == "17 mph");
    CHECK(formatWind(28.4, "mph") == "18 mph");  // Round only after converting.
    CHECK(formatWind(0, "mph") == "0 mph");
    CHECK(formatWind(12.5, "kmh") == "13 km/h");
    CHECK(formatWind(27, "unknown") == "27 km/h");
    std::printf("%d checks, %d failed\n", g_run, g_fail);
    return g_fail ? 1 : 0;
}
