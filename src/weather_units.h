#pragma once

#include <cmath>
#include <string>
#include <string_view>

namespace weather {

inline bool validWindUnit(std::string_view unit) {
    return unit == "kmh" || unit == "mph";
}

// The weather service and its cache always use km/h.
inline std::string formatWind(double kmh, std::string_view unit) {
    constexpr double kmPerMile = 1.609344;
    const bool mph = unit == "mph";
    return std::to_string(std::lround(mph ? kmh / kmPerMile : kmh)) + (mph ? " mph" : " km/h");
}

}  // namespace weather
