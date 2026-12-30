// How many refreshes of the screen one picture of a transition lasts. An even 72 or 48 pictures a second looks better than a rate that jumps, so the step
// follows what most of the last pictures needed, not every one of them.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>

namespace wallpaper {

struct Pace {
    double period;     // ms between two refreshes
    int least = 1;     // on battery: more than 1
    int step = least;
    std::array<int, 16> needs{};
    int count = 0, held = 0;  // held: pictures since the step changed
    int calm = 48;            // so many before it shrinks; more each time, or it would go up and down

    void painted(double ms) {  // how long the last picture took
        needs[count++ % needs.size()] = std::clamp(static_cast<int>(std::ceil((ms + 1) / period)), least, std::max(least, static_cast<int>(34 / period)));  // (below 30 a second waiting does not help)
        held++;
        auto sorted = needs;
        std::sort(sorted.begin(), sorted.end(), std::greater<>());
        const int most = std::max(sorted[2], least);  // (two of sixteen may be late)
        if (most > step) step = most;
        else if (most < step && held >= calm) { step--; calm *= 2; }
        else return;
        held = 0;
    }
};

}  // namespace wallpaper
