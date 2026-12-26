// What a piece of text on the clipboard is, for the filters of the Clipboard tab. Pure code (tests/clip).
#pragma once

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <string>

enum class ClipKind { Text, Link, Colour, Code, Image };

// #rgb, #rgba, #rrggbb, #rrggbbaa, rgb(1, 2, 3) and rgba(1, 2, 3, 0.5); r, g, b come back as 0-1.
inline bool clipColour(const std::string& s, double& r, double& g, double& b) {
    if (s.size() > 1 && s[0] == '#') {
        const std::string h = s.substr(1);
        for (char c : h) if (!std::isxdigit(static_cast<unsigned char>(c))) return false;
        const auto part = [&](size_t i, size_t n) { return std::strtol(h.substr(i * n, n).c_str(), nullptr, 16) / (n == 1 ? 15.0 : 255.0); };
        const size_t n = h.size() == 3 || h.size() == 4 ? 1 : h.size() == 6 || h.size() == 8 ? 2 : 0;
        if (!n) return false;
        r = part(0, n); g = part(1, n); b = part(2, n);
        return true;
    }
    int R = 0, G = 0, B = 0, end = 0;
    float a = 0;
    if (s.size() > 40 || s.empty() || s.back() != ')') return false;
    const bool ok = (std::sscanf(s.c_str(), "rgb(%d ,%d ,%d )%n", &R, &G, &B, &end) == 3 && end == static_cast<int>(s.size())) || std::sscanf(s.c_str(), "rgba(%d ,%d ,%d ,%f", &R, &G, &B, &a) == 4;
    if (!ok || R < 0 || G < 0 || B < 0 || R > 255 || G > 255 || B > 255) return false;
    r = R / 255.0; g = G / 255.0; b = B / 255.0;
    return true;
}

inline ClipKind clipKind(const std::string& s) {
    double r, g, b;
    if (clipColour(s, r, g, b)) return ClipKind::Colour;
    if ((s.rfind("https://", 0) == 0 || s.rfind("http://", 0) == 0) && s.find_first_of(" \t\n") == std::string::npos) return ClipKind::Link;
    for (const char* start : {"#!", "#include", "import ", "from ", "def ", "class ", "const ", "let ", "var ", "function ", "fn ", "sudo ", "git ", "cd ", "npm ", "pip ", "cargo ", "docker ", "pacman ", "yay ", "curl ", "<?", "<!", "SELECT "})
        if (s.rfind(start, 0) == 0 && (std::string(start) != "from " || s.find(" import ") != std::string::npos) && s.find_first_of("=(){}<>/;:-\"'#$|") != std::string::npos) return ClipKind::Code;
    int marks = 0;
    for (const char* mark : {"();", "){", ") {", "};", "=>", "->", "::", "==", "!=", "&&", "||", "</", "/>", "+=", " = ", "{ ", " }", "; ", "\": ", "${", "$("}) marks += s.find(mark) != std::string::npos;
    if (!s.empty() && (s.back() == ';' || s.back() == '{' || s.back() == '}')) marks++;
    return marks >= 2 ? ClipKind::Code : ClipKind::Text;
}
