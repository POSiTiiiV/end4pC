// The logic beside the "subject first" transitions: titles from file names, the names of the cut-outs, what plays without one. `meson test -C build subject`
#include <cmath>
#include <cstdio>
#include <set>
#include <vector>

#include "../../src/wallpaper_subject.h"

int main() {
    using namespace wallpaper;
    int bad = 0;
    const auto title = [&](const char* path, const char* want) {
        const std::string got = pictureTitle(path);
        if (got != want) { std::fprintf(stderr, "%s: \"%s\", not \"%s\"\n", path, got.c_str(), want); bad++; }
    };
    title("/w/wendy-red-velvet-surfin-boy-image-4k-wallpaper-uhdpaper.com-925@5@q.jpg", "WENDY RED VELVET SURFIN BOY");
    title("/w/4k-Traditional-Japanese-Scene-With-Vivid-Red-Autumn.jpg", "TRADITIONAL JAPANESE SCENE");
    title("/w/starry-sky-red-5120x2880-21272.jpg", "STARRY SKY RED");
    title("/w/Ryujin_2026-12-06_yjptrl-9.jpg", "RYUJIN");
    title("/w/seulgi-28-reasons-red-velvet-4k-wallpaper.jpg", "SEULGI 28 REASONS RED VELVET");
    title("/w/IU_2026-04-03_fmrgcj-5.jpg", "IU");
    title("/w/ambxst-01.png", "AMBXST");
    title("/w/guts.png", "GUTS");
    title("/w/n\u00e0ng-th\u01a1.jpg", "N\u00e0NG TH\u01a1");
    for (const char* none : {"/w/wallhaven-jekg6w.png", "/w/f790646328.jpg", "/w/ed54c6dcaaa0bf1681a35652bea0c3f2.jpg", "/w/IMG_0231.jpg", "/w/2026-12-06.png", "/w/.png", ""}) title(none, "");

    const std::string a = cutoutName("/w/a.jpg", 100, 5);
    if (a != cutoutName("/w/a.jpg", 100, 5) || a.size() != 20 || std::set{a, cutoutName("/w/a.jpg", 101, 5), cutoutName("/w/a.jpg", 100, 6), cutoutName("/w/b.jpg", 100, 5)}.size() != 4 ||
        a != "6c1507d782954b02.png" || cutoutName("/w/😀/lia@5@g é.jpg", 1766900000, 1234567) != "0e2c56879f80cb6c.png") {  // (tests/test_cutout.py expects the same)
        std::fprintf(stderr, "cut-out names\n");
        bad++;
    }
    for (const Subject& s : kSubjects) {
        if (playable(s.name, true, true) != s.name) { std::fprintf(stderr, "%s does not play with everything there\n", s.name); bad++; }
        const std::string_view bare = playable(s.name, false, false);
        const Subject* left = subjectEffect(bare);
        if (left && (left->mask || left->title)) { std::fprintf(stderr, "%s stands on %s, which needs a cut-out\n", s.name, std::string(bare).c_str()); bad++; }
        if (transitionMinMs(s.name) <= 0) bad++;
    }
    if (playable("spelled-out", true, false) != "sand-sculpt" || playable("wipe", false, false) != "wipe" || transitionMinMs("wipe") != -1) bad++;
    // a subject at the top left, near; everything else far
    std::vector<unsigned char> mask(192 * 108 * 4), depth(mask.size(), 51);
    for (int y = 0; y < 54; y++) for (int x = 0; x < 96 * 4; x++) mask[y * 192 * 4 + x] = 255, depth[y * 192 * 4 + x] = 204;
    float at[4];
    subjectPlace(mask.data(), depth.data(), 192, 108, 192 * 4, at);
    const bool found = std::abs(at[0] - 0.25f) < 0.02f && std::abs(at[1] - 0.25f) < 0.02f && std::abs(at[2] - 0.8f) < 0.01f && at[3] == 5.f;
    subjectPlace(nullptr, depth.data(), 192, 108, 192 * 4, at);
    const bool whole = std::abs(at[0] - 0.5f) < 0.02f && std::abs(at[2] - 0.35f) < 0.02f;
    std::fill(mask.begin(), mask.end(), 0);
    subjectPlace(mask.data(), nullptr, 192, 108, 192 * 4, at);
    if (!found || !whole || std::abs(at[0] - 0.5f) > 0.02f || at[3] <= 0) { std::fprintf(stderr, "the place of the subject\n"); bad++; }
    if (!bad) std::puts("titles, cut-out names and stand-ins are right");
    return bad;
}
