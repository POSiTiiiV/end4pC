// What the Notes, Shelf and Clipboard tabs share: a few controls, and mail from their threads. Included by 14rd_dashboard.inc.
double dashBodyX(const App& app);
double dashBodyY(const App& app);

// Work of a thread that has to end on the main one: it runs there soon after (main.cpp waits on the same pipe as the launcher's clipboard).
std::mutex g_dashMailMx;
std::vector<std::function<void(App&)>> g_dashMailBox;
void dashPost(std::function<void(App&)> f) {
    { std::lock_guard<std::mutex> lock(g_dashMailMx); g_dashMailBox.push_back(std::move(f)); }
    if (g_clipWrite >= 0) (void)!write(g_clipWrite, "x", 1);
}
void dashMail(App& app) {
    std::vector<std::function<void(App&)>> box;
    { std::lock_guard<std::mutex> lock(g_dashMailMx); box.swap(g_dashMailBox); }
    for (const auto& f : box) f(app);
}

// One line that ends in "…" when it is wider than w.
void dashLine(const DashCtx& X, std::string s, double px, bool bold, double x, double cy, double w, const char* role, double alpha = 1) {
    std::replace(s.begin(), s.end(), '\n', ' ');  // (a file name may have one)
    pango_layout_set_ellipsize(X.L, PANGO_ELLIPSIZE_END);
    pango_layout_set_width(X.L, static_cast<int>(w * PANGO_SCALE));
    X.text(s, px, bold, x, cy, role, alpha);
    pango_layout_set_width(X.L, -1);
    pango_layout_set_ellipsize(X.L, PANGO_ELLIPSIZE_NONE);
}
void dashIconButton(const DashCtx& X, int id, const char* icon, double x, double y, double d, bool on = false, const char* ink = "on_surface_variant") {
    X.hit(id, x, y, d, d);
    if (on || X.hot(id)) {
        roundedRect(X.cr, x, y, d, d, d / 2);
        if (on) setSource(X.cr, X.app.color("primary")); else setSource(X.cr, X.app.color("on_surface"), X.down(id) ? 0.16 : 0.09);
        cairo_fill(X.cr);
    }
    const int sz = static_cast<int>(d * 0.56);
    drawIcon(X.cr, icon, x + (d - sz) / 2, y + (d - sz) / 2, sz, X.app.color(on ? "on_primary" : ink), on);
}
// A pill with an icon and a word; its width comes back.
double dashPill(const DashCtx& X, int id, const char* icon, const std::string& label, double x, double y, double h, bool on, bool fromRight = false) {
    const double w = clkTextWidth(X.L, label, 13, true) + (*icon ? 48 : 28);
    if (fromRight) x -= w;
    X.hit(id, x, y, w, h);
    roundedRect(X.cr, x, y, w, h, h / 2);
    setSource(X.cr, X.app.color(on ? "primary" : "secondary_container"));
    cairo_fill_preserve(X.cr);
    setSource(X.cr, X.app.color(on ? "on_primary" : "on_secondary_container"), X.down(id) ? 0.16 : X.hot(id) ? 0.08 : 0);
    cairo_fill(X.cr);
    const char* ink = on ? "on_primary" : "on_secondary_container";
    if (*icon) drawIcon(X.cr, icon, x + 12, y + (h - 18) / 2, 18, X.app.color(ink));
    X.text(label, 13, true, x + (*icon ? 35 : 14), y + h / 2, ink);
    return w;
}
void dashEmpty(const DashCtx& X, const char* icon, const std::string& title, const std::string& hint, double x, double w, double cy, const char* ink = "on_surface") {
    shapePath(X.cr, "Cookie9Sided", x + w / 2 - 48, cy - 92, 96);
    setSource(X.cr, X.app.color("primary"));
    cairo_fill(X.cr);
    drawIcon(X.cr, icon, x + w / 2 - 21, cy - 65, 42, X.app.color("on_primary"), true);
    X.text(title, 18, true, x, cy + 30, ink, 1, w, 1);
    X.text(hint, 13, false, x, cy + 56, ink, 0.75, w, 1);
}
bool dashMod(const App& app, const char* name) { return app.xkbState && xkb_state_mod_name_is_active(app.xkbState, name, XKB_STATE_MODS_EFFECTIVE) > 0; }
