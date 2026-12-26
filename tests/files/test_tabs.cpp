// The tabs of Fil3s: opening, switching and closing keep the state of each one. The whole program is included, without a window.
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
    closeTab(1);  // the current one, at the end: the previous
    CHECK(g.tab == 0 && pane().cwd == c && g.running);
    closeTab(0);
    CHECK(!g.running);

    fs::remove_all(root);
    if (!failures) std::puts("ok");
    std::fflush(stdout);
    _exit(failures != 0);  // (threads that read folders may still be running)
}
