// Copying, moving, merging and undoing in Files, on real folders. The whole program is included, without a window.
#define main fil3s_main
#include "../../src/files/fil3s.cpp"
#undef main

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("FAIL line %d: %s\n", __LINE__, #cond); failures++; } } while (0)

static void put(const fs::path& p, const std::string& text, time_t mtime = 1000) {
    fs::create_directories(p.parent_path());
    std::ofstream(p) << text;
    const struct timespec t[2] = {{mtime, 0}, {mtime, 0}};
    utimensat(AT_FDCWD, p.c_str(), t, 0);
}
static bool there(const fs::path& p) { return fs::exists(fs::symlink_status(p)); }
static size_t count(const fs::path& p) { return static_cast<size_t>(std::distance(fs::recursive_directory_iterator(p), {})); }
static void wait() {
    for (int i = 0; i < 1000; i++) {
        { std::lock_guard<std::mutex> lock(g.worker.mutex); if (!g.worker.busy) return; }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    CHECK(!"the worker finished");
}
static Undo last() {
    std::lock_guard<std::mutex> lock(g.worker.mutex);
    Undo u = g.worker.finished.empty() ? Undo{} : g.worker.finished.back().first;
    g.worker.finished.clear();
    g.worker.outputs.clear();
    return u;
}
static void run(Job j) { g.worker.submit(std::move(j)); wait(); }
static void undo(Undo u) { Job j{Op::Undo, {}, "", {}}; j.undo = std::move(u); run(std::move(j)); }

int main() {
    char dir[] = "/tmp/fil3s-transfer-XXXXXX";
    if (!mkdtemp(dir)) return 1;
    const fs::path root = fs::canonical(dir), a = root / "a", b = root / "b";
    setenv("XDG_DATA_HOME", (root / "data").c_str(), 1);
    fs::create_directories(b);
    const ClashAnswer replace{Clash::Replace}, skip{Clash::Skip}, both{Clash::KeepBoth};

    // a plain copy: the time, the rights, links and empty folders come along, and nothing is asked
    put(a / "one.txt", "one", 5000);
    put(a / "sub/run.sh", "run");
    chmod((a / "sub/run.sh").c_str(), 0750);
    fs::create_directory(a / "empty");
    fs::create_symlink("one.txt", a / "link");
    { std::ofstream(a / "big", std::ios::binary).seekp(20 << 20).write("end", 3); }  // sparse
    int asked = 0;
    {
        Transfer t;
        uint64_t bytes = 0;
        t.ask = [&](const ClashQuestion&) { asked++; return skip; };
        t.progress = [&](const std::string&, uint64_t n) { bytes += n; };
        CHECK(t.one(a, b / "a", false) && asked == 0 && t.failed == 0);
        struct stat st{};
        CHECK(stat((b / "a/one.txt").c_str(), &st) == 0 && st.st_mtime == 5000);
        CHECK(stat((b / "a/sub/run.sh").c_str(), &st) == 0 && (st.st_mode & 0777) == 0750);
        CHECK(fs::read_symlink(b / "a/link") == "one.txt" && fs::is_directory(b / "a/empty"));
        CHECK(readFile((b / "a/big").string()) == readFile((a / "big").string()));
        CHECK(bytes == measure({a.string()}, t.stopped));
        CHECK(t.made.size() == 1 && t.made[0].second == b / "a" && t.last == b / "a" && count(a) == count(b / "a"));
    }
    // merging: files that are not there arrive, one that is there is asked about, the others in the folder stay
    put(a / "one.txt", "new", 6000);
    put(a / "sub/more.txt", "more");
    put(b / "a/own.txt", "own");
    {
        Transfer t;
        std::vector<std::string> names;
        t.ask = [&](const ClashQuestion& q) { names.push_back(fs::path(q.to).filename().string()); return q.folders ? replace : q.a.st_mtime > q.b.st_mtime ? replace : skip; };
        t.one(a, b / "a", false);
        CHECK(readFile((b / "a/one.txt").string()) == "new" && there(b / "a/sub/more.txt") && readFile((b / "a/own.txt").string()) == "own");
        CHECK(std::count(names.begin(), names.end(), "a") == 1 && std::count(names.begin(), names.end(), "one.txt") == 1);
        CHECK(std::any_of(t.made.begin(), t.made.end(), [&](const auto& p) { return p.second == b / "a/sub/more.txt"; }));
        CHECK(std::none_of(t.made.begin(), t.made.end(), [&](const auto& p) { return p.second == b / "a"; }));  // (undoing must not take the whole folder)
    }
    // the answers for all; keep both; a name that was typed and is taken is asked about again; only newer ones
    {
        Transfer t;
        t.ask = [&](const ClashQuestion& q) { asked++; return ClashAnswer{q.folders ? Clash::Replace : Clash::KeepBoth, true}; };
        asked = 0;
        CHECK(t.one(a, b / "a", false) && asked == 2 && there(b / "a/one (2).txt") && there(b / "a/sub/run (2).sh"));
        Transfer u;
        asked = 0;
        u.ask = [&](const ClashQuestion&) { return asked++ ? ClashAnswer{Clash::KeepBoth, false, "free.txt"} : ClashAnswer{Clash::KeepBoth, false, "own.txt"}; };
        CHECK(u.one(a / "one.txt", b / "a/one.txt", false) && asked == 2 && readFile((b / "a/own.txt").string()) == "own" && there(b / "a/free.txt"));
        put(b / "a/one.txt", "newer", 9000);
        Transfer v;
        v.ask = [&](const ClashQuestion&) { return ClashAnswer{Clash::ReplaceOlder, true}; };
        CHECK(!v.one(a / "one.txt", b / "a/one.txt", false) && readFile((b / "a/one.txt").string()) == "newer" && v.failed == 0);
    }
    // a file and a folder never replace each other; a folder never goes into itself, also through a link; a copy next to the original gets its own name
    {
        put(root / "c/a", "file");
        Transfer t;
        t.ask = [&](const ClashQuestion& q) { CHECK(q.mixed); return replace; };
        CHECK(!t.one(a, root / "c/a", false) && readFile((root / "c/a").string()) == "file");
        fs::create_directory(root / "d");
        fs::create_symlink(a, root / "d/a");
        Transfer u;
        u.ask = [&](const ClashQuestion&) { return replace; };
        const size_t before = count(a);
        CHECK(!u.one(a, root / "d/a", true) && u.failed == 1 && !u.one(a, a / "sub/a", false) && count(a) == before);
        CHECK(u.one(a / "one.txt", a / "one.txt", false) && there(a / "one (2).txt") && u.one(a / "one.txt", a / "one.txt", true) && there(a / "one.txt"));
        fs::remove(a / "one (2).txt");
    }
    // replacing leaves the other hard links of the old file alone (the backup of the wallpapers is made of them)
    {
        put(root / "h/file", "old");
        fs::create_hard_link(root / "h/file", root / "h/backup");
        put(root / "h2/file", "new");
        Transfer t;
        t.ask = [&](const ClashQuestion&) { return replace; };
        CHECK(t.one(root / "h2/file", root / "h/file", false) && readFile((root / "h/file").string()) == "new" && readFile((root / "h/backup").string()) == "old");
        fs::create_hard_link(root / "h/backup", root / "h2/backup");
        CHECK(t.one(root / "h2/backup", root / "h/backup", true) && !there(root / "h2/backup") && readFile((root / "h/backup").string()) == "old");
    }
    // stopped in the middle: no part is left. Moving to another file system: what arrived is gone from the source, the rest is still there
    {
        int calls = 0;
        Transfer t;
        t.stopped = [&] { return ++calls > 2; };
        CHECK(!t.one(a / "big", root / "stopped", false) && !there(root / "stopped") && count(root / "h") == 2);
        for (const auto& e : fs::directory_iterator(root)) CHECK(e.path().filename().string().rfind(".end4pC", 0) != 0);
        char other[] = "/dev/shm/fil3s-transfer-XXXXXX";
        if (mkdtemp(other)) {
            const fs::path shm = other;
            fs::copy(a, root / "m", fs::copy_options::recursive | fs::copy_options::copy_symlinks);
            const size_t items = count(root / "m");
            Transfer m;
            CHECK(m.one(root / "m", shm / "m", true) && !there(root / "m") && count(shm / "m") == items && m.moved.size() == 1);
            CHECK(readFile((shm / "m/big").string()) == readFile((a / "big").string()));
            put(shm / "m/keep/x", "x");
            put(root / "m/keep/x", "mine");
            Transfer k;  // one is skipped: it stays where it was, and so does its folder
            k.ask = [&](const ClashQuestion& q) { return q.folders ? replace : skip; };
            CHECK(!k.one(shm / "m", root / "m", true) && readFile((shm / "m/keep/x").string()) == "x" && count(shm / "m") == 2 && readFile((root / "m/keep/x").string()) == "mine");
            fs::remove_all(shm);
        }
    }
    // the worker: a move, taken back and done again; names that swap; the Trash and back; a clash waits for the window
    int pipefd[2];
    CHECK(pipe2(pipefd, O_CLOEXEC | O_NONBLOCK) == 0);
    g.worker.start(pipefd[1]);
    {
        put(root / "w/1", "1");
        put(root / "w/2", "2");
        fs::create_directory(root / "v");
        run({Op::Move, {root / "w/1", root / "w/2"}, root / "v", {}});
        Undo u = last();
        CHECK(there(root / "v/1") && !there(root / "w/1") && u.kind == Undo::Moved && u.pairs.size() == 2);
        undo(u);
        u = last();
        CHECK(there(root / "w/1") && there(root / "w/2") && !there(root / "v/1") && u.kind == Undo::Moved);
        undo(u);
        CHECK(there(root / "v/1"));
        undo(last());
        last();

        Job swap{Op::Rename, {}, "", {}};
        swap.undo.pairs = {{root / "w/1", root / "w/2"}, {root / "w/2", root / "w/1"}};
        run(swap);
        CHECK(readFile((root / "w/1").string()) == "2" && readFile((root / "w/2").string()) == "1");
        undo(last());
        CHECK(readFile((root / "w/1").string()) == "1" && count(root / "w") == 2);
        last();
        put(root / "w/3", "3");
        swap.undo.pairs = {{root / "w/1", root / "w/4"}, {root / "w/2", root / "w/3"}};  // one is taken: none changes
        run(swap);
        CHECK(there(root / "w/1") && !there(root / "w/4") && readFile((root / "w/3").string()) == "3" && last().kind == Undo::Nothing);

        run({Op::Trash, {root / "w/3"}, "", {}});
        CHECK(!there(root / "w/3") && fs::exists(trashFiles() + "/3") && fs::exists(trashInfo() + "/3.trashinfo"));
        undo(last());
        CHECK(there(root / "w/3") && !fs::exists(trashInfo() + "/3.trashinfo"));
        run({Op::Copy, {root / "w/3"}, root / "v", {}});
        undo(last());  // a copy taken back is in the Trash, not gone
        CHECK(!there(root / "v/3") && there(root / "w/3") && fs::exists(trashFiles() + "/3"));
        last();

        put(root / "v/3", "other");
        g.worker.submit({Op::Copy, {root / "w/3"}, root / "v", {}});
        bool seen = false;
        for (int i = 0; i < 400 && !seen; i++) {
            { std::lock_guard<std::mutex> lock(g.worker.mutex); seen = g.worker.question && g.worker.question->to == root / "v/3"; }
            if (!seen) std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        CHECK(seen && readFile((root / "v/3").string()) == "other");
        g.worker.cancelAll();
        wait();
        CHECK(readFile((root / "v/3").string()) == "other");
        run({Op::Copy, {root / "w/1"}, root / "v", {}});  // stopping one job does not stop the next
        CHECK(there(root / "v/1"));
        last();

        // files cut in another program, and a picture
        int cut[2], mark[2], data[2];
        CHECK(pipe(cut) == 0 && pipe(mark) == 0 && pipe(data) == 0);
        const std::string list = uriEncode((root / "w/2").string()) + "\r\n";
        CHECK(write(cut[1], list.data(), list.size()) > 0 && write(mark[1], "1", 1) == 1 && write(data[1], "png", 3) == 3);
        close(cut[1]); close(mark[1]); close(data[1]);
        Job paste{Op::PasteFiles, {}, root / "v", {}};
        paste.data = std::make_shared<Fd>(cut[0]);
        paste.action = std::make_shared<Fd>(mark[0]);
        run(std::move(paste));
        CHECK(there(root / "v/2") && !there(root / "w/2"));
        Job picture{Op::PasteData, {}, root / "v/1", {}};
        picture.data = std::make_shared<Fd>(data[0]);
        run(std::move(picture));
        CHECK(readFile((root / "v/1 (2)").string()) == "png" && readFile((root / "v/1").string()) == "1");
    }
    g.worker.shutdown();
    fs::remove_all(root);
    if (!failures) std::puts("ok");
    std::fflush(stdout);
    _exit(failures != 0);
}
