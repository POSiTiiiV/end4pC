// The logic of the file manager features: searching, groups, folders open inside the list, new names, the entries of other programs, servers, the
// clipboard and taking things back. The whole program is included, without a window.
#define main fil3s_main
#include "../../src/files/fil3s.cpp"
#undef main

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("FAIL line %d: %s\n", __LINE__, #cond); failures++; } } while (0)

static void put(const std::string& path, const std::string& text) { std::ofstream(path) << text; }
static std::vector<std::string> found(const std::string& root, const std::string& text, bool deep, bool contents) {
    const auto f = findFiles(root, text, deep, contents, false, -1);
    for (int i = 0; i < 500 && !f->done; i++) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    CHECK(f->done);
    std::vector<std::string> out;
    for (const Entry& e : f->found) out.push_back((e.where.empty() ? "" : e.where + "/") + e.name);
    std::sort(out.begin(), out.end());
    return out;
}
static bool settle(const std::function<bool()>& ready) {
    for (int i = 0; i < 300; i++) {
        tick();
        if (ready()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return false;
}
using List = std::vector<std::string>;

int main() {
    char dir[] = "/tmp/fil3s-manager-XXXXXX";
    if (!mkdtemp(dir)) return 1;
    const std::string root = fs::canonical(dir).string();
    setenv("HOME", root.c_str(), 1);
    setenv("XDG_DATA_HOME", (root + "/data").c_str(), 1);
    fs::create_directories(root + "/a/deep");
    fs::create_directories(root + "/b");
    fs::create_directories(root + "/.secret");
    fs::create_directory_symlink(root, root + "/b/loop");
    put(root + "/a/deep/Red Apple.txt", std::string(256 * 1024 - 3, 'x') + "NeeDle");  // (the word lies across two pieces of the reader)
    put(root + "/a/apple.jpg", "no");
    put(root + "/.secret/apple.txt", "needle");
    put(root + "/top.txt", "nothing");

    // Searching.
    CHECK(found(root, "apple", true, false) == (List{"a/apple.jpg", "a/deep/Red Apple.txt"}));
    CHECK(found(root, "apple", false, false).empty());
    CHECK(found(root, "apple red", true, false) == List{"a/deep/Red Apple.txt"});
    CHECK(found(root, "*.jpg", true, false) == List{"a/apple.jpg"});
    CHECK(found(root, "needle", true, true) == List{"a/deep/Red Apple.txt"});
    put(root + "/binary", std::string("\0needle", 7));
    CHECK(found(root, "needle", false, true).empty());
    fs::remove(root + "/binary");

    // Which ones are shown.
    Entry e;
    CHECK(readEntry(root + "/a/apple.jpg", e) && typeAccepted(e, 0) && typeAccepted(e, 2) && !typeAccepted(e, 3) && !typeAccepted(e, 1));
    const time_t now = std::time(nullptr);
    CHECK(dateAccepted(now, 1, now) && !dateAccepted(now - 86400 * 2, 1, now) && dateAccepted(now - 86400 * 2, 2, now) && !dateAccepted(now - 86400 * 40, 3, now) && dateAccepted(0, 0, now));

    // Groups: the rows of a grid with headings.
    for (Pane& p : g.panes) p.inotifyFd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    pane().cellH = 100;
    pane().columns = 3;
    pane().view = {0, 1, 2, 3, 4, 5};
    pane().groups = {{0, "A", 0}, {4, "B", 0}};
    CHECK(layoutRows() == 2 * kGroupH + 300);
    CHECK(spotOf(0).y == kGroupH && spotOf(3).column == 0 && spotOf(3).y == kGroupH + 100 && spotOf(4).column == 0 && spotOf(5).column == 1 && spotOf(5).y == 2 * kGroupH + 200);
    CHECK(entriesBetween(0, 100) == std::pair(0, 3) && entriesBetween(290, 1000) == std::pair(4, 6));
    pane().cursor = 2;
    CHECK(arrowStep(XKB_KEY_Down) == 1);   // the row below has one file
    pane().cursor = 3;
    CHECK(arrowStep(XKB_KEY_Down) == 1 && arrowStep(XKB_KEY_Up) == -3);
    pane().cursor = 5;
    CHECK(arrowStep(XKB_KEY_Up) == -2);
    pane().groups.clear();
    pane().view.clear();

    // A folder open inside the list, and a search in the window.
    navigate(root, false);
    pane().mode = ViewMode::Details;
    CHECK(settle([] { return pane().view.size() == 3; }));
    const auto names = [] { List out; for (int i = 0; i < static_cast<int>(pane().view.size()); i++) out.push_back(std::string(static_cast<size_t>(entryAt(i).depth), '>') + entryAt(i).name); return out; };
    CHECK(names() == (List{"a", "b", "top.txt"}));
    toggleExpanded(0);
    CHECK(settle([] { return pane().view.size() == 5; }));
    CHECK(names() == (List{"a", ">deep", ">apple.jpg", "b", "top.txt"}));
    toggleExpanded(1);
    CHECK(settle([] { return pane().view.size() == 6; }) && names()[2] == ">>Red Apple.txt");
    pane().search.s = "apple";
    pane().viewDirty = true;
    tick();
    CHECK(pane().view.empty());
    pane().deep = true;
    CHECK(settle([] { return pane().finderDone && pane().view.size() == 2; }));
    pane().selected = {root + "/a/apple.jpg"};
    CHECK(archiveCommand(selectedEntries(), archiveFormats()[0], root).argv.back() == "./a/apple.jpg");
    pane().selected.clear();
    pane().search = {};
    CHECK(settle([] { return !pane().finder && pane().view.size() == 6; }));

    // New names.
    CHECK(newNames({"x.jpg", "y.tar.gz"}, false, "Trip ##", "") == (List{"Trip 01.jpg", "Trip 02.tar.gz"}));
    CHECK(newNames({"x.jpg"}, false, "Trip", "") == List{"Trip 1.jpg"});
    CHECK(newNames({"a b a.txt", "c"}, true, "a", "aa") == (List{"aa b aa.txt", "c"}));

    // The entries of other programs.
    fs::create_directories(root + "/data/kio/servicemenus");
    put(root + "/data/kio/servicemenus/t.desktop", "[Desktop Entry]\nType=Service\nMimeType=image/*;\nX-KDE-Priority=TopLevel\nActions=one;two;gone;\n[Desktop Action one]\nName=One\nExec=sh -c 'x \"$1\"' -- %f\n"
                                                    "[Desktop Action two]\nName=Two\nExec=prog --in=%u %F\n[Desktop Action gone]\nName=Gone\nTryExec=surely-not-installed\nExec=x\n");
    std::vector<Service> own;
    readServices(root + "/data/kio/servicemenus/t.desktop", own);
    CHECK(own.size() == 2 && own[0].top && serviceFits(own[0], {"image/png"}) && !serviceFits(own[0], {"text/plain"}) && !serviceFits(own[0], {"image/png", "image/png"}) && serviceFits(own[1], {"image/png", "image/jpeg"}));
    CHECK(serviceCommand(own[0], {"/x/$(rm) 'q'.png"}) == (List{"sh", "-c", "x \"$1\"", "--", "/x/$(rm) 'q'.png"}));
    CHECK(serviceCommand(own[1], {"/x/a b.png", "/c"}) == (List{"prog", "--in=file:///x/a%20b.png", "/x/a b.png", "/c"}));

    // Servers.
    CHECK(isAddress("sftp://me@box/x") && isAddress("smb://nas") && !isAddress("/home") && !isAddress("file:///x"));
    CHECK(connectionLabel("sftp:host=box,user=me") == "me · box" && connectionLabel("smb-share:server=nas,share=films") == "films · nas");

    // The clipboard, as other programs read it.
    g.clip = {"/x/a b", "/c"};
    g.clipCut = true;
    CHECK(clipData(kUriList) == "file:///x/a%20b\r\nfile:///c\r\n" && clipData(kGnomeFiles) == "cut\nfile:///x/a%20b\nfile:///c" && clipData(kKdeCut) == "1" && clipData("text/plain") == "/x/a b\n/c");
    g.clip.clear();

    // Taking a move back and doing it again.
    int wake[2];
    CHECK(pipe2(wake, O_CLOEXEC | O_NONBLOCK) == 0);
    g.worker.start(wake[1]);
    work(Op::Move, {root + "/top.txt"}, root + "/b", "Move");
    CHECK(settle([&] { return g.undo.size() == 1; }) && fs::exists(root + "/b/top.txt") && !fs::exists(root + "/top.txt"));
    takeBack(false);
    CHECK(settle([&] { return g.redo.size() == 1; }) && fs::exists(root + "/top.txt") && g.undo.empty());
    takeBack(true);
    CHECK(settle([&] { return g.undo.size() == 1; }) && fs::exists(root + "/b/top.txt"));
    // A name that is taken: the window is asked, and "replace" replaces.
    put(root + "/top.txt", "new");
    work(Op::Copy, {root + "/top.txt"}, root + "/b", "Copy");
    CHECK(settle([] { return g.dialog == Dlg::Clash; }) && readFile(root + "/b/top.txt") == "nothing");
    answerClash(Clash::Replace);
    CHECK(settle([&] { return readFile(root + "/b/top.txt") == "new"; }) && g.dialog == Dlg::None);
    // Pausing: nothing more happens until it goes on.
    put(root + "/slow.txt", "slow");
    g.worker.paused = true;
    work(Op::Copy, {root + "/slow.txt"}, root + "/a", "Copy");
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    CHECK(!fs::exists(root + "/a/slow.txt"));
    g.worker.paused = false;
    CHECK(settle([&] { return fs::exists(root + "/a/slow.txt"); }));
    g.worker.shutdown();

    fs::remove_all(root);
    std::puts(failures ? "failed" : "ok");
    return failures != 0;
}
