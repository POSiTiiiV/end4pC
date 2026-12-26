// The note files that Tools > Notes and the dashboard share: neither overwrites silently what the other wrote.
#include <fcntl.h>
#include <poll.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "../../src/fileutil.h"
namespace {
using Clock = std::chrono::steady_clock;
std::string homeDir() { return std::getenv("HOME"); }
std::string configDir() { return homeDir() + "/data"; }
std::string envDir(const char*, const std::string& fallback) { return fallback; }
time_t mtimeOf(const std::string& path) { struct stat st{}; return stat(path.c_str(), &st) == 0 ? st.st_mtime : 0; }
#include "../../src/tools/notes_store.inc"
}

int main() {
    char dir[] = "/tmp/notes-test-XXXXXX";
    setenv("HOME", mkdtemp(dir), 1);
    using notes_ui::NoteStore;
    NoteStore a, b;
    const int i = a.create();
    a.notes[i].content = "one";
    assert(a.save(a.notes[i]));
    b.load();
    assert(b.notes.size() == 1 && b.notes[0].content == "one");
    const std::string id = a.notes[0].id;

    b.notes[0].content = "from b";
    assert(b.save(b.notes[0]) && b.notes.size() == 1);
    a.notes[0].mtime = 0;  // (the same second)
    assert(a.refresh(a.notes[0]) && a.notes[0].content == "from b");
    assert(!a.refresh(a.notes[0]));

    b.notes[0].content = "b again";
    assert(b.save(b.notes[0]));
    a.notes[0].content = "from a";  // a has not seen "b again"
    assert(a.save(a.notes[0]) && a.notes.size() == 2);
    assert(readFile(NoteStore::pathOf(id)) == "from a");
    assert(readFile(NoteStore::pathOf(a.notes[1].id)) == "b again" && a.notes[1].id != id);
    a.notes[0].content = "from a 2";
    assert(a.save(a.notes[0]) && a.notes.size() == 2);

    // a note that is emptied keeps its text in the trash, also when the empty note is deleted then
    a.notes[0].content = " \n";
    assert(a.save(a.notes[0]) && readFile(notes_ui::trashDir() + "/" + id + ".md") == "from a 2");
    assert(a.restore(id, false) < 0);  // (the note is still there)
    assert(a.trash(0) && access(NoteStore::pathOf(id).c_str(), F_OK) != 0);
    const int back = a.restore(id, true);
    assert(back >= 0 && a.notes[back].content == "from a 2" && a.notes[back].pinned);

    // bytes that are not UTF-8 stay in the trash when the note is written again
    assert(notes_ui::writeFileAtomic(NoteStore::pathOf("old"), "caf\xe9"));
    b.load();
    for (auto& n : b.notes) if (n.id == "old") { n.content += "!"; assert(b.save(n)); break; }
    assert(readFile(notes_ui::trashDir() + "/old-original.md") == "caf\xe9" && readFile(NoteStore::pathOf("old")) == "caf\xef\xbf\xbd!");

    std::system(("rm -rf '" + homeDir() + "'").c_str());
    std::puts("ok");
}
