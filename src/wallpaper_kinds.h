#pragma once
// The wallpaper transitions sorted into kinds, for Settings, the desktop menu and Random. The names come from the tables of the transitions: a new
// entry there shows up in its kind by itself.
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

#include "wallpaper_subject.h"

namespace wallpaper {

struct TransitionKind { std::string id, label; std::vector<std::string_view> names; };
inline const std::vector<TransitionKind>& transitionKinds() {
    static const std::vector<TransitionKind> kinds = [] {
        std::vector<TransitionKind> k = {{"simple", "Simple", {"fade", "wipe", "circle", "slide", "blinds", "diamond", "split"}},  // the only ones that need no graphics card
                                         {"effects", "Effects", {"ripple", "dissolve", "glitch"}}, {"sand", "Sand", {}}, {"scenes", "Scenes", {}}, {"subject", "Subject first", {}}};
        for (const Effect& e : kEffects) k[*e.prelude ? 3 : 1].names.push_back(e.name);  // (a prelude: the light and the rooms of the 3D scenes)
        for (const Sand& s : kSands) k[2].names.push_back(s.name);
        for (const Subject& s : kSubjects) k[4].names.push_back(s.name);
        return k;
    }();
    return kinds;
}
// The kind of a setting: a transition, or "random-<kind>". Null for none, random and what does not exist.
inline const TransitionKind* transitionKindOf(std::string_view setting) {
    for (const TransitionKind& k : transitionKinds())
        if (setting == "random-" + k.id || std::find(k.names.begin(), k.names.end(), setting) != k.names.end()) return &k;
    return nullptr;
}
inline bool validTransition(std::string_view setting) { return setting == "none" || setting == "random" || transitionKindOf(setting); }
inline std::string transitionLabel(std::string name) {
    if (!name.empty()) name[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(name[0])));
    std::replace(name.begin(), name.end(), '-', ' ');
    return name;
}
// The transitions a setting can lead to.
inline std::vector<std::string_view> transitionChoices(std::string_view setting) {
    const bool any = setting == "random";
    if (!any && !setting.starts_with("random-")) return {setting};
    std::vector<std::string_view> out;
    for (const TransitionKind& k : transitionKinds()) if (any || &k == transitionKindOf(setting)) out.insert(out.end(), k.names.begin(), k.names.end());
    return out;
}
// One of them. Random leaves out what the picture has no cut-out or name for; when that is everything, playable() finds the stand-in.
inline std::string pickTransition(std::string_view setting, bool mask, bool title) {
    std::vector<std::string_view> all = transitionChoices(setting), fits;
    for (const std::string_view name : all) if (playable(name, mask, title) == name) fits.push_back(name);
    if (!fits.empty()) all = std::move(fits);
    return all.empty() ? "fade" : std::string(all[std::rand() % all.size()]);
}

}  // namespace wallpaper
