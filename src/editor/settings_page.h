// The settings of T3xt, a page of the window (the gear in the header; drawn by src/gui/settings_page.h). Included by ui.h, inside the anonymous
// namespace of editor.cpp. What a change does and where it is kept (t3xt.txt) is in window.h.
#pragma once

void changed(const std::string& key);  // window.h: applies a setting that was just changed and saves them

#include "../gui/settings_page.h"

const std::vector<const char*>& settingsPages() {
    static const std::vector<const char*> pages = {"Text", "View", "Editing", "Files"};
    return pages;
}

Choices chipChoices(const SRow&) {
    Choices out = {{"", "Automatic"}};
    for (const std::string& f : g.fonts) out.push_back({f, f});
    return out;
}

const std::vector<SRow>& settingRows() {
    static const std::vector<SRow> rows = [] {
        std::vector<SRow> r;
        auto toggle = [&](int page, bool& field, const char* key, const char* title, const char* desc) {
            r.push_back({SKind::Toggle, page, key, title, desc, {}, 0, 0, 1, "", [&field] { return std::string(field ? "1" : "0"); }, [&field, key](const std::string& v) { field = v == "1"; changed(key); }});
        };
        auto number = [&](SKind kind, int page, int& field, const char* key, const char* title, const char* desc, Choices choices, double min, double max, double step, const char* unit) {
            r.push_back({kind, page, key, title, desc, std::move(choices), min, max, step, unit, [&field] { return std::to_string(field); }, [&field, key](const std::string& v) { field = std::atoi(v.c_str()); changed(key); }});
        };
        number(SKind::Slider, 0, g.fontPx, "font", "Size", "The size of the text (also Ctrl+plus, Ctrl+minus and Ctrl+wheel; Ctrl+0 goes back to 14).", {}, kMinFont, kMaxFont, 1, "px");
        number(SKind::Slider, 0, g.lineScale, "lineHeight", "Line height", "The height of a line, as a share of the size of the text.", {}, kMinLine, kMaxLine, 5, "%");
        r.push_back({SKind::Chips, 0, "fontFamily", "Font", "A monospace font of this computer.", {}, 0, 0, 1, "", [] { return g.fontFamily; }, [](const std::string& v) { g.fontFamily = v; changed("fontFamily"); }});

        toggle(1, g.wrap, "wrap", "Word wrap", "Lines longer than the window go on in the next row instead of off the edge (Alt+Z). The file does not change.");
        toggle(1, g.lineNumbers, "lineNumbers", "Line numbers", "The number of each line, on the left.");
        toggle(1, g.markLine, "markLine", "Highlight the current line", "A soft band behind the line the cursor is on.");
        r.push_back({SKind::Toggle, 1, "hideAppName", "Hide the app name", "The name in the title of the window.", {}, 0, 0, 1, "", [] { return std::string(g_appName.hidden ? "1" : "0"); },
                     [](const std::string& v) { g_appName.setHidden(v == "1"); if (g.toplevel) xdg_toplevel_set_title(g.toplevel, g_appName.hidden ? "" : "T3xt"); g.dirty = true; }});

        number(SKind::Segment, 2, t3::tabWidth, "tabWidth", "Tab width", "How many columns a tab takes, and how far the Tab key indents.", {{"2", "2"}, {"3", "3"}, {"4", "4"}, {"8", "8"}}, 0, 0, 1, "");
        r.push_back({SKind::Segment, 2, "indentWith", "Indent with", "What the Tab key writes. The text that is already there is left alone.", {{"spaces", "Spaces"}, {"tabs", "Tabs"}}, 0, 0, 1, "",
                     [] { return std::string(t3::softTabs ? "spaces" : "tabs"); }, [](const std::string& v) { t3::softTabs = v == "spaces"; changed("indentWith"); }});
        toggle(2, t3::autoIndent, "autoIndent", "Automatic indent", "Enter starts the new line at the same indentation, one level deeper after an opening bracket.");
        toggle(3, g.autoSave, "autoSave", "Save automatically", "A file is saved a second after you stop typing, and when you close it. A new document needs a name first (Ctrl+S).");
        toggle(3, t3::trimOnSave, "trim", "Remove spaces at the end of lines", "When a file is saved. Not in Markdown, patches and .tsv files, where those spaces mean something.");
        toggle(3, g.restoreSession, "restore", "Reopen the last files", "T3xt starts with the files that were open when you closed it.");
        return r;
    }();
    return rows;
}
