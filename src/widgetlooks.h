// The looks a widget of the bar can have, for the bar (its popups) and for Settings.
#pragma once
#include <algorithm>
#include <string>
#include <utility>
#include <vector>

struct WidgetStyleOption { const char* id; const char* label; bool framed = false; };  // framed: the look draws a body of its own
struct WidgetStyleSet { const char* mod; const char* title; const char* legacy; std::vector<WidgetStyleOption> options; };
inline const std::vector<WidgetStyleSet>& widgetStyleSets() {
    static const std::vector<WidgetStyleOption> frames = {{"plain", "Plain"}, {"pill", "Pill", true}, {"outline", "Outline", true}, {"badge", "Badge", true}, {"tonal", "Tonal", true}, {"square", "Square", true}};
    auto withFrames = [](std::vector<WidgetStyleOption> own) { std::vector<WidgetStyleOption> v = frames; v.insert(v.end(), own.begin(), own.end()); return v; };
    static const std::vector<WidgetStyleOption> roundFrames = {{"plain", "Plain"}, {"pill", "Pill", true}, {"outline", "Outline", true}, {"badge", "Badge", true}, {"square", "Square", true}};
    static const std::vector<WidgetStyleOption> btnLooks = {{"m3soft", "Filled tonal", true}, {"m3filled", "Filled", true}};
    auto withBtn = [](std::vector<WidgetStyleOption> v) { v.insert(v.end(), btnLooks.begin(), btnLooks.end()); return v; };
    static const std::vector<WidgetStyleSet> sets = [&] { std::vector<WidgetStyleSet> v = {
        {"clock", "Clock", "barClock", {{"pill", "Pill", true}, {"minimal", "Minimal"}, {"outline", "Outline", true}, {"tiles", "Tiles", true}, {"badge", "Badge", true}, {"stacked", "Stacked"}, {"analog", "Analog"}, {"split", "Split"}, {"compact", "Compact"}, {"dot", "Dot"}, {"bold", "Pixel"}}},
        {"workspaces", "Workspaces", "workspaceStyle", {{"icons", "Icons"}, {"default", "Squares"}, {"gnome", "Dots"}, {"pill", "Pill", true}, {"bar", "Bars"}, {"ring", "Rings"}}},
        {"resources", "Resources", "resStyle", {{"filled", "Filled", true}, {"outline", "Outline", true}, {"text", "Text"}, {"bars", "Bars"}, {"pill", "Pill", true}}},
        {"weather", "Weather", "", {{"plain", "Plain"}, {"pill", "Pill", true}, {"outline", "Outline", true}, {"badge", "Badge", true}, {"tonal", "Tonal", true}, {"square", "Square", true}, {"icon", "Icon"}, {"temp", "Temp"}, {"stacked", "Stacked"}}},
        {"volume", "Volume", "", withBtn(withFrames({{"level", "Level"}, {"percent", "Percent"}}))},
        {"network", "Network", "", withBtn(withFrames({{"label", "Label"}}))},
        {"battery", "Battery", "", withFrames({{"ring", "Ring"}, {"bar", "Bar"}, {"text", "Text"}})},
        {"keyboard", "Keyboard layout", "", withFrames({{"code", "Code"}, {"icon", "Icon"}})},
        {"aiusage", "AI usage", "", {{"plain", "Plain"}, {"pill", "Pill", true}, {"outline", "Outline", true}, {"badge", "Badge", true}, {"tonal", "Tonal", true}, {"square", "Square", true}, {"ring", "Ring"}, {"bar", "Bar"}, {"text", "Text"}}},
        {"activewindow", "Active window", "", withFrames({{"title", "Title"}, {"chip", "Chip"}})},
        {"notifications", "Notifications", "", withBtn({{"plain", "Plain"}, {"pill", "Pill", true}, {"outline", "Outline", true}, {"badge", "Badge", true}, {"square", "Square", true}, {"dot", "Dot"}, {"count", "Count"}})},
        {"settings", "Settings button", "", withBtn(roundFrames)},
        {"launcher", "Launcher button", "", withBtn(roundFrames)},
        {"power", "Power button", "", withBtn(roundFrames)},
        {"tools", "Tools button", "", withBtn(roundFrames)},
        {"updates", "Updates", "", withBtn(withFrames({}))},
        {"bluetooth", "Bluetooth", "", withBtn(withFrames({}))},
        {"drives", "Removable drives", "", withBtn(withFrames({}))},
        {"privacy", "Privacy indicators", "", withBtn(withFrames({}))},
        {"avatar", "Avatar", "", {{"plain", "Plain"}, {"ring", "Ring"}, {"squircle", "Squircle"}}},
        {"quickactions", "Quick actions", "", withBtn(roundFrames)},
        {"media", "Media", "", withFrames({{"compact", "Compact"}, {"cover", "Cover"}, {"progress", "Progress"}})},
        {"visualizer", "Visualizer", "", {{"dots", "Dots"}, {"winamp", "Winamp"}, {"reflect", "Reflection"}, {"m3", "M3"}}},
    };
    for (WidgetStyleSet& set : v) {
        if (std::string(set.mod) == "quickactions") set.options.push_back({"split", "Split"});
        const bool hasM3 = std::any_of(set.options.begin(), set.options.end(), [](const WidgetStyleOption& o) { return std::string(o.id) == "m3"; });
        if (!hasM3) set.options.push_back({"m3", "M3", true});
    }
    return v; }();
    return sets;
}
inline const WidgetStyleSet* widgetStyleSet(const std::string& mod) {
    for (const WidgetStyleSet& s : widgetStyleSets())
        if (mod == s.mod) return &s;
    return nullptr;
}
inline const std::vector<std::pair<std::string, std::vector<std::string>>>& sideStyleIds() {
    static const std::vector<std::string> frames = {"plain", "pill", "outline", "badge", "tonal", "square", "m3"};
    static const std::vector<std::string> btnFrames = {"plain", "pill", "outline", "badge", "tonal", "square", "m3soft", "m3filled", "m3"};
    static const std::vector<std::pair<std::string, std::vector<std::string>>> ids = {
        {"clock", {"pill", "outline", "m3"}},
        {"workspaces", {"icons", "default", "gnome", "pill", "bar", "ring", "m3"}},
        {"resources", {"filled", "outline", "text", "m3"}},
        {"avatar", {"plain", "ring", "squircle", "m3"}},
        {"visualizer", {"dots", "winamp", "reflect", "m3"}}, {"weather", frames}, {"volume", btnFrames}, {"network", btnFrames}, {"battery", frames}, {"keyboard", frames}, {"aiusage", frames},
        {"activewindow", frames}, {"media", frames},
        {"notifications", {"plain", "pill", "outline", "badge", "square", "dot", "m3soft", "m3filled", "m3"}},
        {"settings", {"plain", "pill", "outline", "badge", "square", "m3soft", "m3filled", "m3"}}, {"launcher", {"plain", "pill", "outline", "badge", "square", "m3soft", "m3filled", "m3"}},
        {"power", {"plain", "pill", "outline", "badge", "square", "m3soft", "m3filled", "m3"}}, {"tools", {"plain", "pill", "outline", "badge", "square", "m3soft", "m3filled", "m3"}},
        {"updates", btnFrames},
        {"bluetooth", btnFrames},
        {"drives", btnFrames}, {"privacy", btnFrames},
        {"quickactions", {"plain", "pill", "outline", "badge", "square", "m3soft", "m3filled", "m3"}},
    };
    return ids;
}
inline bool sideStyleAllowed(const std::string& mod, const std::string& id) {
    for (const auto& e : sideStyleIds())
        if (e.first == mod) return std::find(e.second.begin(), e.second.end(), id) != e.second.end();
    return false;
}
inline std::vector<WidgetStyleOption> widgetStyleChoices(const std::string& mod, bool side) {
    std::vector<WidgetStyleOption> out;
    if (const WidgetStyleSet* set = widgetStyleSet(mod))
        for (const WidgetStyleOption& o : set->options)
            if (!side || sideStyleAllowed(mod, o.id)) out.push_back(o);
    return out;
}
inline bool validWidgetStyle(const std::string& mod, const std::string& id) {
    const WidgetStyleSet* s = widgetStyleSet(mod);
    if (!s) return false;
    for (const WidgetStyleOption& o : s->options)
        if (id == o.id) return true;
    return false;
}
// The looks the group styles give to some widgets (nullptr: the widget keeps a frameless look of its own choice).
inline const char* groupForcedLook(const std::string& mod) {
    return mod == "media" ? "progress" : mod == "workspaces" ? "m3" : mod == "clock" ? "dot" : mod == "notifications" ? "count" : nullptr;
}
// In the group styles, a widget with the M3 look keeps it and stands on its own.
inline bool groupKeepsM3(const std::string& mod) { return !groupForcedLook(mod) && mod != "resources" && mod != "visualizer"; }
// The look a group style gives a widget whose own look is `s` (a frameless one: the cell is the frame).
inline std::string groupMappedStyle(const std::string& mod, const std::string& s) {
    if (mod == "visualizer") return s == "reflect" ? "reflect" : "dots";  // (Reflection or Dots)
    if (mod == "notifications") return s == "dot" ? "dot" : "count";  // (a dot, or the count on a small ball)
    if (mod == "media") return s == "plain" ? "plain" : "progress";  // (the ring, or the cover with artist, title and controls)
    if (mod == "resources") return s == "bars" ? "filled" : s;  // (every look but Bars fits on a cell, smaller: see resBox)
    if (mod == "workspaces") return s == "gnome" ? "gnome" : "m3";  // (dots or M3)
    if (const char* forced = groupForcedLook(mod)) return forced;  // (media: a ring that fills with the song; workspaces: M3; clock: dot)
    const WidgetStyleSet* set = widgetStyleSet(mod);
    if (!set) return s;
    bool framed = false;
    for (const WidgetStyleOption& o : set->options)
        if (s == o.id) framed = o.framed;
    if (!framed) return s;
    for (const WidgetStyleOption& o : set->options)
        if (!o.framed) return o.id;
    return s;
}
// The looks to choose from on this bar. On cells (every group style but Free and Separated) only the ones that would show as picked.
inline std::vector<WidgetStyleOption> widgetLookChoices(const std::string& mod, bool side, const std::string& groupStyle) {
    std::vector<WidgetStyleOption> out = widgetStyleChoices(mod, side);
    if (!side && groupStyle != "free" && groupStyle != "separated")
        std::erase_if(out, [&](const WidgetStyleOption& o) { return groupMappedStyle(mod, o.id) != o.id && !(groupKeepsM3(mod) && std::string(o.id) == "m3"); });
    return out;
}
