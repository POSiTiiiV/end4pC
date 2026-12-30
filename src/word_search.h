// Finds names by words in any order: "cupid ive gaeul" finds gaeul-ive-xoxz-secret-cupid. Tested by tests/test_word_search.cpp.
#pragma once
#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>
#include <vector>

namespace wordsearch {

// In small letters, cut at everything that is not a letter or a digit.
inline std::vector<std::string> words(std::string_view text) {
    std::vector<std::string> out;
    std::string word;
    for (size_t i = 0; i <= text.size(); i++) {
        const unsigned char c = i < text.size() ? text[i] : ' ';
        if (std::isalnum(c) || c >= 0x80) { word += static_cast<char>(std::tolower(c)); continue; }
        if (!word.empty()) out.push_back(std::move(word));
        word.clear();
    }
    return out;
}
// How many letters differ between `word` and the beginning of `name` that is most like it. Two letters swapped count as one.
inline int typos(const std::string& word, const std::string& name) {
    const size_t w = word.size(), n = std::min(name.size(), w + 2);
    std::vector<std::vector<int>> d(w + 1, std::vector<int>(n + 1));
    for (size_t i = 0; i <= w; i++) for (size_t j = 0; j <= n; j++) {
        if (!i || !j) { d[i][j] = static_cast<int>(i + j); continue; }
        d[i][j] = std::min({d[i - 1][j] + 1, d[i][j - 1] + 1, d[i - 1][j - 1] + (word[i - 1] != name[j - 1])});
        if (i > 1 && j > 1 && word[i - 1] == name[j - 2] && word[i - 2] == name[j - 1]) d[i][j] = std::min(d[i][j], d[i - 2][j - 2] + 1);
    }
    return *std::min_element(d[w].begin(), d[w].end());
}
// Every wanted word is somewhere in the name. loose: a long word may have a typo (from 4 letters one, from 8 two).
inline bool matches(const std::vector<std::string>& wanted, const std::vector<std::string>& name, bool loose) {
    return std::all_of(wanted.begin(), wanted.end(), [&](const std::string& w) {
        const int allowed = !loose || w.size() < 4 ? 0 : w.size() < 8 ? 1 : 2;
        return std::any_of(name.begin(), name.end(), [&](const std::string& n) { return n.find(w) != n.npos || (allowed && typos(w, n) <= allowed); });
    });
}
// The places in `names` of those that match, in the same order. Typos are forgiven only when nothing matches without.
inline std::vector<size_t> find(std::string_view query, const std::vector<std::string>& names) {
    const std::vector<std::string> wanted = words(query);
    std::vector<std::vector<std::string>> have;
    for (const std::string& n : names) have.push_back(words(n));
    std::vector<size_t> out;
    for (const bool loose : {false, true}) {
        for (size_t i = 0; i < have.size(); i++) if (matches(wanted, have[i], loose)) out.push_back(i);
        if (!out.empty()) break;
    }
    return out;
}

}  // namespace wordsearch
