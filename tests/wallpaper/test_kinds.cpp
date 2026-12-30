// The kinds of wallpaper transitions: each transition is in exactly one, the values of old configs are found, Random stays in its kind. `meson test -C build kinds`
#include <cstdio>
#include <map>
#include <set>

#include "../../src/wallpaper_kinds.h"

int main() {
    using namespace wallpaper;
    int bad = 0;
    const auto check = [&](bool ok, const std::string& what) { if (!ok) { std::fprintf(stderr, "%s\n", what.c_str()); bad++; } };
    std::map<std::string_view, int> seen;
    for (const TransitionKind& k : transitionKinds()) {
        check(!k.names.empty(), k.id + " is empty");
        check(!transitionKindOf(k.id) && k.id != "none" && k.id != "random", k.id + " is also the name of a transition");  // (Settings tells them apart by that)
        check(transitionKindOf("random-" + k.id) == &k && validTransition("random-" + k.id), "random-" + k.id);
        for (const auto name : k.names) {
            seen[name]++;
            check(transitionKindOf(name) == &k && validTransition(name), std::string(name) + " is not found in " + k.id);
            check(pickTransition(name, false, false) == name, std::string(name) + " is not left as it is");
        }
    }
    for (const auto& [name, n] : seen) check(n == 1, std::string(name) + " is in " + std::to_string(n) + " kinds");
    const auto in = [&](const char* name, const char* kind) { const auto* k = transitionKindOf(name); check(k && k->id == kind, std::string(name) + " is not in " + kind); };
    for (const Effect& e : kEffects) check(seen.contains(e.name), e.name);
    for (const Sand& s : kSands) in(s.name, "sand");
    for (const Subject& s : kSubjects) in(s.name, "subject");
    for (const char* old : {"fade", "wipe", "circle", "slide", "blinds", "diamond", "split"}) in(old, "simple");
    for (const char* old : {"ripple", "dissolve", "glitch", "pixelate"}) in(old, "effects");
    for (const char* old : {"photo-cutout", "slat-turn"}) in(old, "scenes");
    check(validTransition("none") && validTransition("random") && !validTransition("") && !validTransition("sand") && !validTransition("random-") && !validTransition("random-x"), "what is valid");
    check(pickTransition("none", true, true) == "none", "none");

    std::set<std::string> any, sand, bare;
    for (int i = 0; i < 20000; i++) { any.insert(pickTransition("random", true, true)); sand.insert(pickTransition("random-sand", false, false)); bare.insert(pickTransition("random", false, false)); }
    check(any.size() == seen.size(), "Random plays every transition");
    check(sand.size() == std::size(kSands), "Random sand plays every sand");
    for (const auto& s : sand) in(s.c_str(), "sand");
    for (const auto& s : bare) check(playable(s, false, false) == s, "Random picks " + s + " for a picture without a cut-out");
    check(transitionKindOf(pickTransition("random-subject", false, false))->id == "subject", "Random subject first without a cut-out");
    check(transitionLabel("sand-globe") == "Sand globe", "labels");
    if (!bad) std::printf("%zu transitions, each in one kind\n", seen.size());
    return bad != 0;
}
