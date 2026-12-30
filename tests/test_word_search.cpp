#include "../src/word_search.h"
#include <cstdio>

int main() {
    const std::vector<std::string> names = {"Gaeul/gaeul-ive-xoxz-secret-cupid-01", "Yujin/ive-i-am-mv-yujin-rei-3840x2160", "Rosé/ROSE_apt (2)", "wallhaven-ml2wj8"};
    int bad = 0;
    const auto is = [&](const char* query, std::vector<size_t> want) {
        if (wordsearch::find(query, names) != want) { std::printf("\"%s\" finds the wrong ones\n", query); bad++; }
    };
    is("xoxz ive gaeul cupid", {0});       // any order
    is("ive", {0, 1});
    is("cup ga", {0});                     // the beginning of a word is enough while typing
    is("gaeul-ive-xoxz", {0});             // the name as it is written
    is("3840 REI", {1});
    is("cupdi gaeul", {0});                // two letters swapped
    is("yujn", {1});                       // one missing
    is("secert cuppid", {0});
    is("iv", {0, 1});                      // short words: no typos
    is("ivx", {});
    is("gaeul yujin", {});                 // every word has to be there
    is("ros\xC3\xA9", {2});
    is(" - ", {0, 1, 2, 3});               // nothing to look for: all
    if (!bad) std::puts("words are found in any order, and with a typo");
    return bad;
}
