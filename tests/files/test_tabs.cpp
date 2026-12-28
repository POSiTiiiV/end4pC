// The tabs of Files: opening, switching and closing keep the state of each one. The whole program is included, without a window.
#define main fil3s_main
#include "../../src/files/fil3s.cpp"
#undef main

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("FAIL line %d: %s\n", __LINE__, #cond); failures++; } } while (0)

int main() {
    char dir[] = "/tmp/fil3s-tabs-XXXXXX";
    if (!mkdtemp(dir)) return 1;
    const std::string root = fs::canonical(dir).string(), a = root + "/a", b = root + "/b", c = root + "/c";
    for (const auto& p : {a, b, c}) fs::create_directory(p);
    for (Pane& p : g.panes) p.inotifyFd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    const int fd0 = g.panes[0].inotifyFd, fd1 = g.panes[1].inotifyFd;

    navigate(root, false);
    navigate(a);
    pane().scroll = 40;
    pane().selected = {a + "/x"};
    openTab(b, false);  // in the background: nothing on screen changes
    CHECK(g.tabs.size() == 2 && g.tab == 0 && pane().cwd == a && tabFolder(1) == b);
    openTab(root + "/missing", true);
    CHECK(g.tabs.size() == 2 && g.tab == 0);

    switchTab(1);
    CHECK(pane().cwd == b && pane().back.empty() && pane().scroll == 0 && pane().watch >= 0 && tabFolder(0) == a);
    toggleSplit();
    CHECK(g.split);
    openTab(c, true);
    CHECK(g.tab == 2 && pane().cwd == c && !g.split);

    switchTab(0);  // history, scroll and selection are still there, and the window kept its descriptors
    CHECK(pane().cwd == a && pane().back == std::vector<std::string>{root} && pane().scroll == 40 && pane().selected.count(a + "/x"));
    CHECK(g.panes[0].inotifyFd == fd0 && g.panes[1].inotifyFd == fd1);
    switchTab(1);
    CHECK(g.split && g.panes[0].cwd == b && g.panes[1].cwd == b && g.panes[1].watch >= 0);

    closeTab(0);  // one before the current: the same tab stays on screen
    CHECK(g.tabs.size() == 2 && g.tab == 0 && pane().cwd == b && g.split && tabFolder(1) == c);
    closeTab(0);  // the current one: the next takes its place
    CHECK(g.tabs.size() == 1 && g.tab == 0 && pane().cwd == c && !g.split && g.running);
    openTab(a, true);
    openTab(b, false);
    moveTab(1, 2);  // the current one goes last and stays on screen
    CHECK(g.tab == 2 && pane().cwd == a && tabFolder(0) == c && tabFolder(1) == b);
    moveTab(0, 1);
    CHECK(g.tab == 2 && tabFolder(0) == b && tabFolder(1) == c);
    moveTab(2, 0);
    CHECK(g.tab == 0 && pane().cwd == a && tabFolder(1) == b && tabFolder(2) == c);

    // to another window and back: a name with a line break, the history, both panes and the active one
    const std::string odd = root + "/x\n y%";
    fs::create_directory(odd);
    navigate(odd);
    toggleSplit();
    focusPane(1);
    navigate(b);
    Tab t;
    CHECK(parseTab(tabText(0), t) && t.split && t.activePane == 1 && t.panes[0].cwd == odd && t.panes[1].cwd == b);
    CHECK(t.panes[0].back == std::vector<std::string>{a} && t.panes[1].back == std::vector<std::string>{odd});
    toggleSplit();  // not split, with the second pane left on screen
    Tab one;
    CHECK(g.activePane == 1 && parseTab(tabText(0), one) && !one.split && one.activePane == 0 && one.panes[0].cwd == b);
    Tab none;
    CHECK(!parseTab("", none) && !parseTab("pane file://" + root + "/missing\nback file:///\n", none) && !parseTab("junk", none));
    closeTab(0);
    closeTab(0);
    CHECK(g.tabs.size() == 1 && pane().cwd == c);

    openTab(a, true);
    closeTab(1);  // the current one, at the end: the previous
    CHECK(g.tab == 0 && pane().cwd == c && g.running);
    closeTab(0);
    CHECK(!g.running);

    fs::remove_all(root);
    if (!failures) std::puts("ok");
    std::fflush(stdout);
    _exit(failures != 0);  // (threads that read folders may still be running)
}
