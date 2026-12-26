// The search of the settings (src/settingsearch.h). Run with `meson test -C build settingsearch`.
#undef NDEBUG
#include <cassert>
#include <iostream>

#include "../../src/settingsearch.h"

int main() {
    using namespace settingsearch;
    const Entry night{"night light", "", "services screen", "", "warmer colors in the evening", "", "nightlight"};
    const Entry dock{"position", "", "dock", "", "the edge of the screen bottom left right", "", "dockposition"};
    const auto find = [](const std::string& q, const Entry& e, double least = 30) { return score(q, tokens(q), e, least); };

    assert((tokens("How do I change the night light?") == std::vector<std::string>{"night", "light"}));
    assert((tokens("in") == std::vector<std::string>{"in"}) && tokens("  ").empty());  // (only filler: searched as it is)
    assert(find("how do i change the Night Light?", night) > 0 && find("night light", night) > find("light", night));
    const Entry keyless{night.title, "", night.where, "", "", "", ""};
    assert(find("nightlight", keyless) > 0);
    assert(find("dock left", dock) > 0);             // the page and a choice's name
    assert(find("dock night", dock) == 0 && find("dock night", night) == 0);  // every word must match
    assert(find("nlt", night, 1) > 0 && find("nlt", night) == 0);  // letters in order: enough in the window, not in the launcher
    assert(norm("Posici\xC3\xB3n") == "posicion");
    std::cout << "settingsearch ok\n";
}
