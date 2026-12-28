// Text: the highlighter and the document, without a window. `meson test -C build`.
#include <cstdio>
#include <cstdlib>
#include <fstream>

#include "../../src/editor/document.h"

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::fprintf(stderr, "FAILED line %d: %s\n", __LINE__, #cond); failures++; } } while (0)

using namespace t3;

static std::vector<uint8_t> tok(const char* lang, const std::string& line, LineState* st = nullptr) {
    std::vector<uint8_t> out;
    LineState in = st ? *st : LineState{};
    const LineState next = highlightLine(languages().at(lang), line, in, out);
    if (st) *st = next;
    return out;
}

static int T(const std::vector<uint8_t>& v, size_t i) { return i < v.size() ? v[i] : 255; }

static void testSyntax() {
    auto c = tok("cpp", "int x = 42; // note");
    CHECK(T(c, 0) == TType);       // int
    CHECK(T(c, 8) == TNumber);     // 42
    CHECK(T(c, 13) == TComment);   // // note
    c = tok("cpp", "return \"a // b\";");
    CHECK(T(c, 0) == TKeyword && T(c, 8) == TString);  // the // inside a string is not a comment
    c = tok("c", "#include <stdio.h>");
    CHECK(T(c, 0) == TPreproc && T(c, 10) == TString);
    LineState st;
    tok("cpp", "/* start", &st);
    CHECK(st.mode == MBlockComment);
    c = tok("cpp", "end */ int", &st);
    CHECK(T(c, 0) == TComment && T(c, 7) == TType && st.mode == MNormal);
    st = {};
    c = tok("python", "s = \"\"\"text", &st);
    CHECK(st.mode == MTripleDouble && T(c, 4) == TString);
    c = tok("python", "more\"\"\" + 1", &st);
    CHECK(st.mode == MNormal && T(c, 0) == TString && T(c, 10) == TNumber);
    c = tok("python", "def run(x):");
    CHECK(T(c, 0) == TKeyword && T(c, 4) == TFunction);
    st = {};
    tok("lua", "--[[ long", &st);
    CHECK(st.mode == MLuaComment);
    tok("lua", "]] x = 1", &st);
    CHECK(st.mode == MNormal);
    c = tok("json", "  \"key\": \"value\", \"n\": 3");
    CHECK(T(c, 2) == TAttr && T(c, 9) == TString && T(c, 23) == TNumber);
    c = tok("rust", "fn f<'a>(x: &'a str) {");
    CHECK(T(c, 0) == TKeyword);  // a lifetime does not swallow the line
    c = tok("markdown", "# Title");
    CHECK(T(c, 0) == THeading);
    c = tok("diff", "+added");
    CHECK(T(c, 0) == TAdded);
    CHECK(&detectLanguage("/x/main.cpp", "") == &languages().at("cpp"));
    CHECK(&detectLanguage("/x/Makefile", "") == &languages().at("make"));
    CHECK(&detectLanguage("/x/run", "#!/usr/bin/env python3") == &languages().at("python"));
    CHECK(&detectLanguage("/x/unknown.zzz", "") == &languages().at("plain"));
    CHECK(tok("cpp", std::string(5000, 'a')).size() == 5000);  // a huge line is left alone
}

static void testEditing() {
    Doc d;
    d.insertText("hello");
    CHECK(d.lines[0] == "hello" && d.cur == (Pos{0, 5}));
    d.insertText("\nworld");
    CHECK(d.lineCount() == 2 && d.lines[1] == "world");
    d.setCursor({0, 5}, false);
    d.replaceRange({0, 5}, {1, 0}, " ");
    CHECK(d.lineCount() == 1 && d.lines[0] == "hello world");
    CHECK(d.textRange({0, 6}, {0, 11}) == "world");
    d.setCursor({0, 0}, false);
    d.setCursor({0, 5}, true);
    CHECK(d.selectedText() == "hello");
    d.deleteSelection();
    CHECK(d.lines[0] == " world");
    CHECK(d.undo());
    CHECK(d.lines[0] == "hello world");
    CHECK(d.redo());
    CHECK(d.lines[0] == " world");
    // typing in a row is one undo step
    Doc t;
    for (char ch : std::string("abc")) t.insertText(std::string(1, ch), 1);
    CHECK(t.lines[0] == "abc");
    t.undo();
    CHECK(t.lines[0].empty());
    // multi-byte characters move and delete as one
    Doc u;
    u.insertText("aéb");
    u.setCursor({0, 3}, false);
    u.backspace(false);
    CHECK(u.lines[0] == "ab");
    CHECK(prevCol("aéb", 3) == 1 && nextCol("aéb", 1) == 3);
}

static void testLines() {
    Doc d;
    d.lang = &languages().at("cpp");
    d.insertText("  if (x) {");
    d.newline();
    CHECK(d.lines[1] == "      " && d.cur.col == 6);  // indentation of the line plus a level
    Doc e;
    e.insertText("a\nb\nc");
    e.setCursor({0, 0}, false);
    e.setCursor({2, 1}, true);
    e.indentLines(false);
    CHECK(e.lines[0] == "    a" && e.lines[2] == "    c");
    e.undo();
    CHECK(e.lines[0] == "a" && e.lines[1] == "b" && e.lines[2] == "c");  // all the lines were one step
    e.lang = &languages().at("cpp");
    e.toggleComment();
    CHECK(e.lines[0] == "// a" && e.lines[2] == "// c");
    e.toggleComment();
    CHECK(e.lines[0] == "a");
    CHECK(visualColumn("\tx", 1) == 4 && colFromVisual("\tx", 4) == 1);
}

static void testFind() {
    Doc d;
    d.insertText("Foo bar\nfoo baz\nFOO");
    Pos p;
    CHECK(d.find("foo", false, {0, 0}, true, p) && p == (Pos{0, 0}));
    CHECK(d.find("foo", false, {0, 1}, true, p) && p == (Pos{1, 0}));
    CHECK(d.find("foo", true, {0, 0}, true, p) && p == (Pos{1, 0}));
    CHECK(d.find("foo", false, {1, 0}, false, p) && p == (Pos{0, 0}));
    CHECK(!d.find("zzz", false, {0, 0}, true, p));
    CHECK(d.countMatches("foo", false) == 3 && d.countMatches("foo", true) == 1);
    CHECK(d.replaceAll("foo", "x", false) == 3);
    CHECK(d.lines[0] == "x bar" && d.lines[2] == "x");
    d.undo();
    CHECK(d.lines[0] == "Foo bar" && d.lines[2] == "FOO");  // one step brings every one back
}

static void testFiles() {
    const std::string dir = std::string(std::getenv("TMPDIR") ? std::getenv("TMPDIR") : "/tmp") + "/t3xt-test-" + std::to_string(getpid());
    mkdir(dir.c_str(), 0700);
    const std::string file = dir + "/a.txt";
    { std::ofstream f(file, std::ios::binary); f << "one\r\ntwo\r\n"; }
    Doc d;
    std::string err;
    CHECK(d.load(file, err));
    CHECK(d.crlf && d.lineCount() == 3 && d.lines[1] == "two" && d.lines[2].empty());
    d.insertText("x");
    CHECK(d.modified && d.save("", err));
    std::ifstream in(file, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    CHECK(ss.str() == "xone\r\ntwo\r\n");  // the line endings of the file are kept
    { std::ofstream f(dir + "/bad.txt", std::ios::binary); f << "ok \xff\xfe end"; }
    Doc b;
    CHECK(b.load(dir + "/bad.txt", err) && b.readOnly);
    CHECK(!b.save("", err));
    { std::ofstream f(dir + "/bin.dat", std::ios::binary); f.write("ab\0cd", 5); }
    Doc n;
    CHECK(!n.load(dir + "/bin.dat", err));
    CHECK(!n.load(dir + "/missing", err));
    unlink(file.c_str()); unlink((dir + "/bad.txt").c_str()); unlink((dir + "/bin.dat").c_str()); rmdir(dir.c_str());
}

static void testTrim() {
    Doc d;
    d.insertText("a  \nb\t\n\nc \nd  ");
    d.setCursor({3, 2}, false);
    d.trimLineEnds(true);
    CHECK(d.allText() == "a\nb\n\nc \nd");  // the line that is being typed is left alone
    d.trimLineEnds(false);
    CHECK(d.allText() == "a\nb\n\nc\nd" && d.cur == (Pos{3, 1}));
    CHECK(d.undo() && d.allText().empty());  // undone together with the change before it
    d.trimLineEnds(true);
    CHECK(d.redo() && d.allText() == "a\nb\n\nc\nd");  // and what was undone can still be redone
    CHECK(Doc::canTrim("/x/a.cpp", "") && !Doc::canTrim("/x/a.md", "") && !Doc::canTrim("/x/a.patch", "") && !Doc::canTrim("/x/a.TSV", ""));

    const std::string file = std::string(std::getenv("TMPDIR") ? std::getenv("TMPDIR") : "/tmp") + "/t3xt-trim-" + std::to_string(getpid()) + ".txt";
    std::string err;
    Doc s;
    CHECK(s.diskStamp == 0 && Doc::stampOf(file) == 0);
    s.insertText("x  \ny");
    CHECK(s.save(file, err) && s.allText() == "x\ny" && !s.modified && s.diskStamp == Doc::stampOf(file));
    { std::ofstream f(file); f << "other"; }
    CHECK(s.diskStamp != Doc::stampOf(file));  // changed by another program
    unlink(file.c_str());
}

static void testWrap() {
    std::vector<RowStart> r;
    wrapRows("one two three", 8, r);
    CHECK(r.size() == 2 && r[1].col == 8);  // "one two " | "three": the space hangs
    wrapRows("abcdefghij", 4, r);
    CHECK(r.size() == 3 && r[1].col == 4 && r[2].col == 8);  // a word longer than a row
    wrapRows("\u4e2d\u4e2d\u4e2d", 4, r);
    CHECK(r.size() == 2 && r[1].col == 6);  // letters two columns wide, never cut in the middle
    wrapRows("one two three", 0, r);
    CHECK(r.size() == 1);

    Doc d;
    d.insertText("aaaa bbbb cccc\nx");
    d.wrapTo(5);
    CHECK(d.rowCount() == 4 && d.rowOf(1) == 3 && d.lineAtRow(2) == 0);
    d.setCursor({0, 2}, false);
    d.cur = d.vertical(d.cur, 1);
    CHECK(d.cur == (Pos{0, 7}));   // down one row of the same line
    CHECK(d.homePos(d.cur) == (Pos{0, 5}) && d.lineEndPos(d.cur) == (Pos{0, 9}) && d.lineEndPos({0, 9}) == (Pos{0, 14}));
    d.cur = d.vertical(d.cur, 2);
    CHECK(d.cur == (Pos{1, 1}));
    d.cur = d.vertical(d.cur, -1);
    CHECK(d.cur == (Pos{0, 12}));  // the column it had is kept through the short line

    // random texts and edits: every place has one spot on screen, and the rows counted edit by edit are the ones counted from nothing
    std::srand(7);
    const char* bits[] = {"a", "word ", " ", "\t", "\n", "longlonglongword", "\u00e9", "\u4e2d", "x\ny"};
    auto any = [&](Doc& t) { const int l = std::rand() % t.lineCount(); return t.clampPos({l, std::rand() % (static_cast<int>(t.lines[static_cast<size_t>(l)].size()) + 1)}); };
    Doc t;
    for (int i = 0; i < 3000; i++) {
        if (i % 500 == 0) t.wrapTo(10 + std::rand() % 20);
        t.setCursor(any(t), false);
        if (std::rand() % 4 == 0) t.setCursor(any(t), true);
        if (std::rand() % 9 == 0) t.undo(); else t.insertText(bits[std::rand() % 9]);
        int rows = 0;
        for (int l = 0; l < t.lineCount(); l++) {
            CHECK(t.rowOf(l) == rows);
            wrapRows(t.lines[static_cast<size_t>(l)], t.wrapCols, r);
            rows += static_cast<int>(r.size());
        }
        CHECK(t.rowCount() == rows);
        const Pos p = any(t);
        const Doc::Cell c = t.cellOf(p);
        CHECK(t.posOf(c.row, c.vis) == p && c.vis <= t.wrapCols);
    }
}

static void testIndentSettings() {
    Doc d;
    softTabs = false;
    d.insertText("if (x) {");
    d.newline();
    CHECK(d.lines[1] == "\t");
    d.indentLines(false);
    CHECK(d.lines[1] == "\t\t");
    autoIndent = false;
    d.newline();
    CHECK(d.lines[2].empty());
    softTabs = autoIndent = true;
}

int main() {
    testSyntax();
    testTrim();
    testWrap();
    testIndentSettings();
    testEditing();
    testLines();
    testFind();
    testFiles();
    if (failures) { std::fprintf(stderr, "%d checks failed\n", failures); return 1; }
    std::puts("editor: all checks passed");
    return 0;
}
