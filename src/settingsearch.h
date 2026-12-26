#pragma once
// The search of the settings, shared by the Settings window and the launcher (which gets the rows from `end4pC-settings --index`).
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace settingsearch {

struct Entry { std::string title, titleTr, where, whereTr, desc, descTr, key; };  // all through norm(); the Tr ones in the user's language

inline std::string norm(const std::string& in) {  // lower case, without the accents of the Latin languages
    std::string o;
    for (size_t i = 0; i < in.size(); i++) {
        const unsigned char c = static_cast<unsigned char>(in[i]);
        if (c == 0xC3 && i + 1 < in.size()) {
            const unsigned char d = static_cast<unsigned char>(in[++i]);
            const char* from = "\xA0\xA1\xA2\xA3\xA4\xA5\xA7\xA8\xA9\xAA\xAB\xAC\xAD\xAE\xAF\xB1\xB2\xB3\xB4\xB5\xB6\xB9\xBA\xBB\xBC";
            const char* to = "aaaaaaceeeeiiiinooooouuuu";
            const char* p = std::strchr(from, d);
            o += p && d ? to[p - from] : '?';
        } else o += static_cast<char>(std::tolower(c));
    }
    return o;
}
inline bool wordPrefix(const std::string& hay, const std::string& tok) {
    for (size_t p = hay.find(tok); p != std::string::npos; p = hay.find(tok, p + 1))
        if (p == 0 || !std::isalnum(static_cast<unsigned char>(hay[p - 1]))) return true;
    return false;
}
inline int editDistance(const std::string& a, const std::string& b) {
    std::vector<int> prev(b.size() + 1), cur(b.size() + 1);
    for (size_t j = 0; j <= b.size(); j++) prev[j] = static_cast<int>(j);
    for (size_t i = 1; i <= a.size(); i++) {
        cur[0] = static_cast<int>(i);
        for (size_t j = 1; j <= b.size(); j++) cur[j] = std::min({prev[j] + 1, cur[j - 1] + 1, prev[j - 1] + (a[i - 1] == b[j - 1] ? 0 : 1)});
        std::swap(prev, cur);
    }
    return prev[b.size()];
}
inline bool subsequence(const std::string& hay, const std::string& tok) {
    size_t at = 0;
    for (const char c : hay) if (at < tok.size() && c == tok[at]) at++;
    return at == tok.size();
}
// Words people use that the settings do not: each also looks for these.
inline const std::vector<std::pair<const char*, const char*>>& synonyms() {
    static const std::vector<std::pair<const char*, const char*>> v = {
        {"wifi", "network"}, {"internet", "network"}, {"red", "network"}, {"sound", "volume"}, {"audio", "volume"}, {"sonido", "volume"},
        {"theme", "themes"}, {"tema", "themes"}, {"colour", "color"}, {"colors", "color"}, {"transparency", "opacity"}, {"transparencia", "opacity"},
        {"font", "font"}, {"letra", "font"}, {"fuente", "font"}, {"icon", "icons"}, {"icono", "icons"}, {"panel", "bar"}, {"barra", "bar"},
        {"notification", "notifications"}, {"aviso", "notifications"}, {"keyboard", "keyboard"}, {"teclado", "keyboard"}};
    return v;
}
inline double scoreToken(const std::string& tok, const Entry& e) {
    double best = 0;
    const auto consider = [&](const std::string& t, double k) {
        double s = 0;
        for (const std::string* f : {&e.title, &e.titleTr}) {
            if (f->empty()) continue;
            if (wordPrefix(*f, t)) s = std::max(s, 100.0);
            else if (f->find(t) != std::string::npos) s = std::max(s, 70.0);
            else if (t.size() >= 4) {
                std::istringstream words(*f);
                for (std::string w; words >> w;) {
                    const int cap = t.size() >= 7 ? 2 : 1;
                    if (std::abs(static_cast<int>(w.size()) - static_cast<int>(t.size())) <= cap && editDistance(w, t) <= cap) s = std::max(s, 50.0);
                    else if (w.size() > t.size() && editDistance(w.substr(0, t.size()), t) <= 1) s = std::max(s, 45.0);
                }
            }
            if (s < 60 && t.size() >= 5) {  // "nightlight" finds "Night light"
                std::string joined = *f;
                std::erase(joined, ' ');
                if (joined.find(t) != std::string::npos) s = 60;
            }
            if (s == 0 && t.size() >= 3 && subsequence(*f, t)) s = 25;
        }
        if (!e.key.empty() && e.key.find(t) != std::string::npos) s = std::max(s, 60.0);
        for (const std::string* f : {&e.where, &e.whereTr}) {
            if (f->empty()) continue;
            if (wordPrefix(*f, t)) s = std::max(s, 50.0);
            else if (f->find(t) != std::string::npos) s = std::max(s, 40.0);
        }
        for (const std::string* f : {&e.desc, &e.descTr}) {
            if (f->empty()) continue;
            if (wordPrefix(*f, t)) s = std::max(s, 35.0);
            else if (f->find(t) != std::string::npos) s = std::max(s, 30.0);
        }
        best = std::max(best, s * k);
    };
    consider(tok, 1.0);
    for (const auto& [from, to] : synonyms()) if (tok == from) consider(to, 0.8);
    return best;
}

// The words of a query. Those that say nothing about which setting ("how do i change the ...") are left out, unless there is nothing else.
inline std::vector<std::string> tokens(const std::string& query) {
    static const std::vector<std::string> filler = {"how", "do", "does", "i", "can", "could", "you", "where", "is", "are", "the", "a", "an", "to", "my", "me", "what", "which",
        "change", "set", "turn", "make", "find", "get", "please", "want", "of", "for", "in", "it"};
    std::string q = norm(query);
    for (char& c : q) if (std::strchr("?!.,", c)) c = ' ';
    std::vector<std::string> all, useful;
    std::istringstream in(q);
    for (std::string t; in >> t;) {
        all.push_back(t);
        if (std::find(filler.begin(), filler.end(), t) == filler.end()) useful.push_back(t);
    }
    return useful.empty() ? all : useful;
}

// 0 when a word is nowhere in the row; `least` is what every word has to reach (25: its letters in order are enough, 30: the word itself).
inline double score(const std::string& query, const std::vector<std::string>& words, const Entry& e, double least = 1) {
    double total = 0;
    for (const std::string& w : words) {
        const double s = scoreToken(w, e);
        if (s < least) return 0;
        total += s;
    }
    const std::string whole = norm(query);
    return total + (total > 0 && (e.title == whole || e.titleTr == whole) ? 40 : 0);
}

}  // namespace settingsearch
