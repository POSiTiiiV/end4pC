// The filters of the Clipboard tab (src/clipkind.h) and what a drop or a paste on the shelf becomes (src/uri.h).
#include <cassert>
#include <cmath>
#include <cstdio>

#include "../../src/clipkind.h"
#include "../../src/uri.h"

int main() {
    double r, g, b;
    assert(clipColour("#ff8000", r, g, b) && r == 1 && std::fabs(g - 128 / 255.0) < 1e-9 && b == 0);
    assert(clipColour("#f80", r, g, b) && r == 1 && b == 0);
    assert(clipColour("rgb(10, 20,30)", r, g, b) && std::fabs(b - 30 / 255.0) < 1e-9);
    assert(clipColour("rgba(10, 20, 30, 0.5)", r, g, b));
    for (const char* no : {"#12", "#12345", "#ggg", "# 1. Title", "rgb(300, 0, 0)", "rgb(1,2)", "", "#"}) assert(!clipColour(no, r, g, b));
    for (const char* s : {"https://example.org/a?b=c", "http://x.y"}) assert(clipKind(s) == ClipKind::Link);
    for (const char* s : {"for (int i = 0; i < n; i++) { sum += i; }", "#include <vector>", "git commit -m \"x\"", "const a = b => b + 1;", "<div class=\"x\">hi</div><br/>", "{ \"a\": 1, \"b\": 2 }", "sudo pacman -Syu"})
        assert(clipKind(s) == ClipKind::Code);
    for (const char* s : {"Meet me at 5; bring cake", "see https://example.org now", "from here to there", "a -> b", "let us go", "Dear all, the class starts at nine.", ""})
        assert(clipKind(s) == ClipKind::Text);

    auto d = parseDropped("# a comment\r\nfile:///tmp/a%20b%C3%A4.txt\r\nhttps://example.org/x\r\n");
    assert(d.size() == 2 && d[0].kind == Dropped::File && d[0].value == "/tmp/a bä.txt" && d[1].kind == Dropped::Link);
    d = parseDropped("two lines\nhttps://example.org\n");
    assert(d.size() == 1 && d[0].kind == Dropped::Text && d[0].value == "two lines\nhttps://example.org");
    d = parseDropped("# Heading\nand text");
    assert(d.size() == 1 && d[0].kind == Dropped::Text);
    assert(parseDropped("/usr/bin").at(0).kind == Dropped::File && parseDropped("/not/there").at(0).kind == Dropped::Text && parseDropped("/").at(0).kind == Dropped::Text);
    assert(parseDropped("file://server/share").at(0).kind == Dropped::Text && parseDropped("file:///a%00b").at(0).kind == Dropped::Text);
    assert(parseDropped(" \r\n").empty());
    std::string back;
    assert(uriDecode(uriEncode("/ä #%?/x"), back) && back == "/ä #%?/x");
    std::puts("ok");
}
