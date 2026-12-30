#pragma once
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace mediaplayer {
struct Snapshot {
    std::string instance, status, browserPid, artwork, url, title;
    double position = 0, duration = 0;
    std::optional<double> volume;
};

inline bool number(const std::string& text, double& result) {
    if (text.empty()) return false;
    char* end = nullptr;
    result = std::strtod(text.c_str(), &end);
    return end == text.c_str() + text.size() && std::isfinite(result) && result >= 0;
}

inline bool parse(const std::string& line, Snapshot& out) {
    std::string fields[9];
    size_t start = 0;
    for (int i = 0; i < 8; ++i) {
        const size_t tab = line.find('\t', start);
        if (tab == std::string::npos) return false;
        fields[i] = line.substr(start, tab - start);
        start = tab + 1;
    }
    fields[8] = line.substr(start);
    if (!fields[8].empty() && fields[8].back() == '\n') fields[8].pop_back();
    if (fields[0].empty() || fields[0].find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_.-") != std::string::npos) return false;
    out = {};
    out.instance = fields[0]; out.status = fields[4];
    out.browserPid = fields[5]; out.artwork = fields[6]; out.url = fields[7]; out.title = fields[8];
    double position, duration, volume;
    if (!number(fields[1], position)) return false;
    out.position = position / 1e6;
    if (number(fields[2], duration)) out.duration = duration / 1e6;
    if (number(fields[3], volume)) out.volume = volume;
    return out.status == "Playing" || out.status == "Paused" || out.status == "Stopped";
}

inline std::string trackTitle(std::string title) {
    constexpr const char* suffix = " | YouTube Music";
    if (title.ends_with(suffix)) title.resize(title.size() - std::char_traits<char>::length(suffix));
    const auto first = title.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    return title.substr(first, title.find_last_not_of(" \t\r\n") - first + 1);
}

inline const Snapshot* find(const std::vector<Snapshot>& players, const std::string& instance, const std::string& title) {
    for (const auto& p : players)
        if (p.instance == instance && trackTitle(p.title) == trackTitle(title)) return &p;
    return nullptr;
}

inline const Snapshot* playback(const std::vector<Snapshot>& players, const Snapshot& metadata) {
    // Plasma Browser Integration reads the HTML media element. With YouTube's
    // gapless streams its currentTime/duration can span multiple songs. The
    // browser's native MediaSession MPRIS service has the per-song timeline.
    // Pair them only by browser PID AND matching title, never by availability.
    if (metadata.instance == "plasma-browser-integration" && !metadata.browserPid.empty() &&
        metadata.browserPid.find_first_not_of("0123456789") == std::string::npos && !trackTitle(metadata.title).empty()) {
        const std::string suffix = ".instance" + metadata.browserPid;
        const Snapshot* match = nullptr;
        for (const auto& p : players) {
            if (!p.instance.ends_with(suffix) || trackTitle(p.title) != trackTitle(metadata.title) ||
                (p.status != "Playing" && p.status != "Paused")) continue;
            if (match) return &metadata;  // ambiguous: retain the original source
            match = &p;
        }
        if (match) return match;
    }
    return &metadata;
}

// The players the user has cleared (Dashboard > Media > Clear), a name per line: the shell and the lock screen show them again when they play again.
inline std::string clearedFile() { const char* dir = std::getenv("XDG_RUNTIME_DIR"); return dir && *dir ? std::string(dir) + "/end4pC-media-cleared" : ""; }
inline std::set<std::string> readCleared(const std::string& file) {
    std::set<std::string> out;
    std::ifstream in(file);
    for (std::string name; std::getline(in, name);) out.insert(name);
    return out;
}

// Which player the bar shows and the keys control: the one that started playing or was used last, also while it is paused.
// Fed with the lines of startMusicWatcher(): volume, browser pid and address in front of what parseMusicLine() reads.
class Picker {
public:
    using Time = std::chrono::steady_clock::time_point;
    std::string preferred;

    void remember(const std::string& file) { store = file; cleared = readCleared(file); }  // where the cleared ones are kept
    void restart() { players.clear(); chosen.clear(); began = {}; }  // the watcher starts again
    std::string feed(const std::string& line, Time now) {
        std::string f[5];
        size_t start = 0;
        for (std::string& field : f) {
            const size_t tab = line.find('\t', start);
            if (tab == std::string::npos) { players.clear(); chosen.clear(); return {}; }  // (an empty line: no players are left)
            field = line.substr(start, tab - start);
            start = tab + 1;
        }
        if (began == Time{}) began = now;
        const auto [it, isNew] = players.try_emplace(f[3]);
        Player& p = it->second;
        p.line = line.substr(f[0].size() + f[1].size() + f[2].size() + 3);
        p.pid = f[1];
        p.stopped = f[4] == "Stopped";
        // The browser extension offers one player for all tabs, and a muted preview under the mouse takes that place, for good if it was alone.
        double volume = 1;
        p.silent = bridge(f[3]) && number(f[0], volume) && volume == 0;
        p.preview = p.silent && f[2].find("youtube.com/") != std::string::npos && f[2].find("/watch") == std::string::npos && f[2].find("/shorts/") == std::string::npos;
        const bool active = f[4] == "Playing" && !p.silent;
        if (isNew) p.used = began - std::chrono::hours(1) - std::chrono::milliseconds(players.size());
        if (active && !p.active) {
            if (cleared.erase(f[3])) save();
            if (chosen != f[3]) chosen.clear();
            p.before = p.used;
            // What plays when the watcher starts comes in one go, the last used first.
            p.used = p.since = isNew && now - began < std::chrono::milliseconds(500) ? began - std::chrono::milliseconds(players.size()) : now;
        } else if (!active && p.active) p.used = now - p.since >= std::chrono::seconds(3) ? now : p.before;  // (a moment of autoplay does not count)
        p.active = active;
        return pick();
    }
    std::string gone(const std::string& instance) { players.erase(instance); if (chosen == instance) chosen.clear(); return pick(); }
    // Picked by hand: it stays the shown one, also over the preferred player, until it is gone or another one starts to play.
    std::string choose(const std::string& instance, Time now) { chosen = instance; use(instance, now); return pick(); }
    // Shown nowhere until it starts to play again, with what says the same: the browser's own player, a phone on KDE Connect.
    std::string clear(const std::string& instance) {
        const auto it = players.find(instance);
        if (it == players.end()) return pick();
        const std::string what = title(it->second);
        for (const auto& [name, p] : players)
            if (name == instance || (bridge(instance) && twin(name)) || (!what.empty() && title(p) == what)) cleared.insert(name);
        if (chosen == instance) chosen.clear();
        save();
        return pick();
    }
    std::vector<std::string> names() const {
        std::vector<std::string> out;
        for (const auto& [name, p] : players) if (!p.preview && !twin(name) && !cleared.count(name)) out.push_back(name);
        return out;
    }
    void use(const std::string& instance, Time now) { if (const auto it = players.find(instance); it != players.end()) it->second.used = it->second.before = now; }

private:
    struct Player { std::string line, pid; bool active = false, silent = false, preview = false, stopped = false; Time used{}, before{}, since{}; };
    std::map<std::string, Player> players;
    std::string chosen, store;
    std::set<std::string> cleared;
    Time began{};

    void save() const {
        if (store.empty()) return;
        std::ofstream out(store, std::ios::trunc);
        for (const std::string& name : cleared) out << name << '\n';
    }
    static std::string title(const Player& p) { return p.line.substr(p.line.rfind('\t') + 1); }

    static bool bridge(const std::string& name) { return name.starts_with("plasma-browser-integration"); }
    // The browser's own player of what the extension offers already, with less to show.
    bool twin(const std::string& name) const {
        for (const auto& [other, p] : players) {
            if (!bridge(other) || p.silent || p.stopped || p.pid.empty()) continue;
            if (name.ends_with(".instance" + p.pid)) return true;
            if (name.starts_with("firefox.") && !players.count("chromium.instance" + p.pid)) return true;  // (Firefox and Zen do not name their pid)
        }
        return false;
    }
    // A phone on KDE Connect says again, seconds late, what Spotify plays here. Its player counts when it is the only one that plays, something else.
    bool echo(const std::string& name, const Player& phone) const {
        const auto remote = [](const std::string& n) { return n.starts_with("kdeconnect."); };
        return remote(name) && std::any_of(players.begin(), players.end(), [&](const auto& other) {
            const Player& p = other.second;
            return !remote(other.first) && !p.silent && !p.stopped && (p.active || !phone.active || title(p) == title(phone));
        });
    }
    std::string pick() const {
        const Player* best = nullptr;
        int bestRank = 0;
        for (const auto& [name, p] : players) {
            if (p.preview || twin(name) || cleared.count(name) || (name != chosen && echo(name, p))) continue;
            const int rank = name == chosen ? 5 : p.silent ? 1 : p.stopped ? 2 : !preferred.empty() && (name == preferred || name.starts_with(preferred + ".")) ? 4 : 3;
            if (!best || rank > bestRank || (rank == bestRank && p.used > best->used)) { best = &p; bestRank = rank; }
        }
        return best ? best->line : std::string();
    }
};

inline std::string coverUrl(const Snapshot& metadata) {
    if (!metadata.artwork.empty()) return metadata.artwork;
    // The bridge may omit artwork until playback is toggled. YouTube's public
    // thumbnail is a fallback for this exact video, not an artist/title search.
    constexpr const char* prefix = "https://music.youtube.com/watch?";
    if (!metadata.url.starts_with(prefix)) return {};
    std::string query = metadata.url.substr(std::char_traits<char>::length(prefix));
    while (!query.empty()) {
        const size_t end = query.find('&');
        const std::string field = query.substr(0, end);
        if (field.starts_with("v=")) {
            const std::string id = field.substr(2);
            if (id.size() == 11 && id.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-") == std::string::npos)
                return "https://i.ytimg.com/vi/" + id + "/hqdefault.jpg";
            return {};
        }
        if (end == std::string::npos) break;
        query.erase(0, end + 1);
    }
    return {};
}
}
