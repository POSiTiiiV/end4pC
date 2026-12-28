// The settings of T3rminal, a page of the window (the gear in the header; drawn by src/gui/settings_page.h). Included by ui.h, inside the anonymous namespace of terminal.cpp. The window part (what a change does, the keys) is in window.h.
#pragma once

void changed(const std::string& key);  // window.h: applies a setting that was just changed and saves them

#include "../gui/settings_page.h"

const std::vector<const char*>& settingsPages() {
    static const std::vector<const char*> pages = {"Appearance", "Text", "Cursor", "Shell", "Behaviour"};
    return pages;
}

Choices chipChoices(const SRow& r) {
    Choices out = {{"", "Automatic"}};
    for (const std::string& v : std::string(r.key) == "fontFamily" ? g.fonts : g.shells) out.push_back({v, v});
    return out;
}

const std::vector<SRow>& settingRows() {
    auto num = [](int& field) { return [&field] { return std::to_string(field); }; };
    auto toggle = [](bool& field, const char* key) {
        return std::pair<std::function<std::string()>, std::function<void(const std::string&)>>{
            [&field] { return std::string(field ? "1" : "0"); }, [&field, key](const std::string& v) { field = v == "1"; changed(key); }};
    };
    auto setNum = [](int& field, const char* key) { return [&field, key](const std::string& v) { field = std::atoi(v.c_str()); changed(key); }; };
    static const std::vector<SRow> rows = [&] {
        std::vector<SRow> r;
        r.push_back({SKind::Toggle, 0, "hideAppName", "Hide app name and icon", "Remove the branding from the window header.", {}, 0, 0, 1, "",
                     [] { return g_appName.hidden ? "1" : "0"; },
                     [](const std::string& v) { g_appName.setHidden(v == "1"); g.dirty = true; }});
        auto themeT = toggle(g.themeFromShell, "theme");
        r.push_back({SKind::Segment, 0, "theme", "Colours", "The colours the shell writes for its terminals (the wallpaper and the theme), or the ones derived from its palette.",
                     {{"1", "Shell theme"}, {"0", "Derived"}}, 0, 0, 1, "", themeT.first, themeT.second});
        r.push_back({SKind::Slider, 0, "opacity", "Background opacity", "How solid the background is. Less than 100 % lets the wallpaper show through, blurred when the desktop does it. The text stays solid.", {}, 30, 100, 5, "%", num(g.opacity), setNum(g.opacity, "opacity")});
        r.push_back({SKind::Slider, 0, "padding", "Padding", "The space between the text and the edge of a pane.", {}, 4, 40, 2, "px", num(g.padding), setNum(g.padding, "padding")});

        r.push_back({SKind::Chips, 1, "fontFamily", "Font", "A monospace font of this computer. A Nerd Font gives starship and eza their icons.", {}, 0, 0, 1, "",
                     [] { return g.fontFamily; }, [](const std::string& v) { g.fontFamily = v; changed("fontFamily"); }});
        r.push_back({SKind::Slider, 1, "fontSize", "Size", "The size of the text of every new window (Ctrl+plus and Ctrl+minus change it only in this one).", {}, kMinFont, kMaxFont, 1, "px", num(g.baseFontPx), setNum(g.baseFontPx, "fontSize")});
        r.push_back({SKind::Slider, 1, "lineHeight", "Line height", "The height of a line, as a share of the size of the text.", {}, 100, 180, 5, "%", num(g.lineScale), setNum(g.lineScale, "lineHeight")});

        r.push_back({SKind::Segment, 2, "cursor", "Shape", "The cursor until a program asks for another one (a text editor does).",
                     {{"beam", "Beam"}, {"block", "Block"}, {"underline", "Underline"}}, 0, 0, 1, "",
                     [] { return std::string(g.cursorStyle == VTERM_PROP_CURSORSHAPE_BLOCK ? "block" : g.cursorStyle == VTERM_PROP_CURSORSHAPE_UNDERLINE ? "underline" : "beam"); },
                     [](const std::string& v) { g.cursorStyle = v == "block" ? VTERM_PROP_CURSORSHAPE_BLOCK : v == "underline" ? VTERM_PROP_CURSORSHAPE_UNDERLINE : VTERM_PROP_CURSORSHAPE_BAR_LEFT; changed("cursor"); }});
        auto blinkT = toggle(g.cursorBlink, "blink");
        r.push_back({SKind::Toggle, 2, "blink", "Blink", "The cursor goes on and off while the pane has the keyboard.", {}, 0, 0, 1, "", blinkT.first, blinkT.second});

        r.push_back({SKind::Chips, 3, "shell", "Shell", "What a new tab or pane runs. Your login shell is not changed. Automatic is fish when it is installed, else your own shell.", {}, 0, 0, 1, "",
                     [] { return g.shell; }, [](const std::string& v) { g.shell = v; changed("shell"); }});
        auto rememberT = toggle(g.rememberFolder, "remember");
        r.push_back({SKind::Toggle, 3, "remember", "Open where I left off", "A new window starts in the folder the last one was in.", {}, 0, 0, 1, "", rememberT.first, rememberT.second});

        auto copyT = toggle(g.copyOnSelect, "copyOnSelect");
        r.push_back({SKind::Toggle, 4, "copyOnSelect", "Copy on select", "What you select is also copied to the clipboard (it always goes to the middle button).", {}, 0, 0, 1, "", copyT.first, copyT.second});
        r.push_back({SKind::Segment, 4, "scrollback", "History", "The lines that stay to scroll back to in each pane.",
                     {{"1000", "1 000"}, {"10000", "10 000"}, {"50000", "50 000"}, {"100000", "100 000"}}, 0, 0, 1, "", num(g.scrollbackLines), setNum(g.scrollbackLines, "scrollback")});
        r.push_back({SKind::Slider, 4, "wheel", "Wheel speed", "The lines the history moves for each notch of the wheel.", {}, 1, 10, 1, "lines", num(g.wheelLines), setNum(g.wheelLines, "wheel")});
        return r;
    }();
    return rows;
}
