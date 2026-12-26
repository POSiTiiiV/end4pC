// File paths as file:// addresses and back: what drag and drop and the clipboard carry (Fil3s, the shelf of the dashboard).
#pragma once

#include <cctype>
#include <filesystem>
#include <sstream>
#include <string>
#include <vector>

inline std::string uriEncode(const std::string& path) {
    static const char* hex = "0123456789ABCDEF";
    std::string out = "file://";
    for (unsigned char c : path) {
        if (std::isalnum(c) || c == '-' || c == '.' || c == '_' || c == '~' || c == '/') out += static_cast<char>(c);
        else { out += '%'; out += hex[c >> 4]; out += hex[c & 15]; }
    }
    return out;
}
// A file:// address as a path; false for anything else (other schemes, a remote host, a relative path, a NUL).
inline bool uriDecode(const std::string& uri, std::string& out) {
    if (uri.rfind("file://", 0) != 0) return false;
    std::string rest = uri.substr(7);
    if (rest.rfind("localhost/", 0) == 0) rest = rest.substr(9);
    if (rest.empty() || rest[0] != '/') return false;
    out.clear();
    for (size_t i = 0; i < rest.size(); i++) {
        if (rest[i] == '%') {
            if (i + 2 >= rest.size() || !std::isxdigit(static_cast<unsigned char>(rest[i + 1])) || !std::isxdigit(static_cast<unsigned char>(rest[i + 2]))) return false;
            const int v = std::stoi(rest.substr(i + 1, 2), nullptr, 16);
            if (v == 0) return false;
            out += static_cast<char>(v);
            i += 2;
        } else out += rest[i];
    }
    return !out.empty() && out.size() < 4096;
}

// What was dropped or pasted, as things to keep: files, web addresses, or one piece of text.
struct Dropped { enum Kind { File, Link, Text } kind; std::string value; };
inline std::vector<Dropped> parseDropped(const std::string& data) {
    std::vector<Dropped> out;
    std::istringstream in(data);
    for (std::string line; std::getline(in, line);) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        std::string path;
        std::error_code ec;
        if (line.empty()) continue;
        if (uriDecode(line, path)) out.push_back({Dropped::File, path});
        else if ((line.rfind("https://", 0) == 0 || line.rfind("http://", 0) == 0) && line.find_first_of(" \t") == std::string::npos) out.push_back({Dropped::Link, line});
        else if (line[0] == '/' && line.size() < 4096 && line.find_first_not_of('/') != std::string::npos && std::filesystem::exists(line, ec)) out.push_back({Dropped::File, line});
        else if (line[0] != '#') { out.clear(); break; }  // (# is a comment in a list of addresses)
    }
    if (out.empty() && data.find_first_not_of(" \t\r\n") != std::string::npos) out.push_back({Dropped::Text, data.substr(0, data.find_last_not_of(" \t\r\n") + 1)});
    return out;
}
