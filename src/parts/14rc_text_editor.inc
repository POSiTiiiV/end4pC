// The multi-line text editor of the shell: the one of the Notes page of Tools (a Pango layout that is the truth of where every character is),
// with its keys and clicks. The notes of the game overlay, the text widget and the Notes tab of the dashboard write with it.
using Clock = std::chrono::steady_clock;  // (what the editor of Tools expects)
PangoLayout* g_measure = nullptr;
void setFont(PangoLayout* l, double px, bool bold) {
    PangoFontDescription* d = pango_font_description_from_string(bold ? "Sans Bold" : "Sans");
    pango_font_description_set_absolute_size(d, px * PANGO_SCALE);
    pango_layout_set_font_description(l, d);
    pango_font_description_free(d);
}
#include "../tools/notes_editor.inc"

void gnInitMeasure() {  // the layouts of the editors take their context from this one
    if (g_measure) return;
    cairo_surface_t* s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1, 1);
    cairo_t* c = cairo_create(s);
    g_measure = pango_cairo_create_layout(c);
    cairo_destroy(c);
    cairo_surface_destroy(s);
}

// A press at text index idx: the caret, a word (twice) or a line (three times). True: a drag from here selects.
bool editorPress(notes_ui::TextEditor& ed, textsel::Clicks& clicks, int idx, double x, double y, bool shift) {
    const int n = clicks.press(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(), x, y);
    if (n >= 3) {  // the whole line
        const size_t ls = idx > 0 ? ed.s.rfind('\n', static_cast<size_t>(idx - 1)) : std::string::npos;
        const int a = ls == std::string::npos ? 0 : static_cast<int>(ls) + 1;
        const size_t e = ed.s.find('\n', static_cast<size_t>(idx));
        ed.anc = a;
        ed.cur = e == std::string::npos ? static_cast<int>(ed.s.size()) : static_cast<int>(e);
    } else if (n == 2) ed.selectWordAt(idx);
    else ed.moveTo(idx, shift);
    return n == 1;
}

std::string gnClipboard() {
    std::string clip;
    if (!clipboard::paste(clip)) return "";
    if (clip.size() > 20000) {
        clip.resize(20000);
        while (!clip.empty() && textsel::isContinuation(clip.back())) clip.pop_back();
    }
    return clip;
}

// The keys of a multi-line editor: arrows, Home/End, Backspace/Delete, Enter, Tab, undo, the clipboard and typing. False: not a key it uses.
bool editorKey(App& app, notes_ui::TextEditor& ed, uint32_t key, double lines) {
    const xkb_keycode_t code = key + 8;
    const xkb_keysym_t sym = xkb_state_key_get_one_sym(app.xkbState, code), low = xkb_keysym_to_lower(sym);
    const bool ctrl = xkb_state_mod_name_is_active(app.xkbState, XKB_MOD_NAME_CTRL, XKB_STATE_MODS_EFFECTIVE) > 0;
    const bool shift = xkb_state_mod_name_is_active(app.xkbState, XKB_MOD_NAME_SHIFT, XKB_STATE_MODS_EFFECTIVE) > 0;
    const int n = static_cast<int>(ed.s.size());
    if (ctrl) {
        if (low == XKB_KEY_a) { ed.anc = 0; ed.cur = n; }
        else if (low == XKB_KEY_c) { if (ed.hasSel()) clipboard::copy(ed.selected()); }
        else if (low == XKB_KEY_x) { if (ed.hasSel()) { clipboard::copy(ed.selected()); ed.insert(""); } }
        else if (low == XKB_KEY_v) { const std::string clip = gnClipboard(); if (!clip.empty()) ed.insert(clip); }
        else if (low == XKB_KEY_z && !shift) ed.restoreFrom(ed.undo, ed.redo);
        else if (low == XKB_KEY_y || low == XKB_KEY_z) ed.restoreFrom(ed.redo, ed.undo);
        else if (sym == XKB_KEY_BackSpace) ed.backspace(true);
        else if (sym == XKB_KEY_Delete) ed.del(true);
        else if (sym == XKB_KEY_Home) ed.moveTo(0, shift);
        else if (sym == XKB_KEY_End) ed.moveTo(n, shift);
        else if (sym == XKB_KEY_Left) ed.moveTo(ed.wordLeft(ed.cur), shift);
        else if (sym == XKB_KEY_Right) ed.moveTo(ed.wordRight(ed.cur), shift);
        else return false;
        return true;
    }
    if (sym == XKB_KEY_BackSpace) ed.backspace(false);
    else if (sym == XKB_KEY_Delete) ed.del(false);
    else if (sym == XKB_KEY_Return || sym == XKB_KEY_KP_Enter) ed.insert("\n");
    else if (sym == XKB_KEY_Tab) ed.insert("  ");
    else if (sym == XKB_KEY_Left) { if (ed.hasSel() && !shift) ed.moveTo(ed.lo(), false); else ed.moveTo(ed.prev(ed.cur), shift); }
    else if (sym == XKB_KEY_Right) { if (ed.hasSel() && !shift) ed.moveTo(ed.hi(), false); else ed.moveTo(ed.next(ed.cur), shift); }
    else if (sym == XKB_KEY_Up) ed.vertical(-1, shift);
    else if (sym == XKB_KEY_Down) ed.vertical(1, shift);
    else if (sym == XKB_KEY_Page_Up) ed.vertical(-lines, shift);
    else if (sym == XKB_KEY_Page_Down) ed.vertical(lines, shift);
    else if (sym == XKB_KEY_Home) ed.moveTo(ed.lineEdge(false), shift);
    else if (sym == XKB_KEY_End) ed.moveTo(ed.lineEdge(true), shift);
    else {
        char buf[16];
        const int len = xkb_state_key_get_utf8(app.xkbState, code, buf, sizeof buf);
        if (len > 0 && static_cast<unsigned char>(buf[0]) >= 0x20 && buf[0] != 0x7f) ed.insert(std::string(buf, static_cast<size_t>(len)));
        else return false;
    }
    return true;
}
