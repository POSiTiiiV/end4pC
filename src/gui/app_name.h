#pragma once

// A marker per app lets Settings and running app windows share the preference.
inline std::string hiddenAppNamePath(const std::string& app) {
    const char* data = std::getenv("XDG_DATA_HOME");
    const std::string root = data && *data ? std::string(data) : homeDir() + "/.local/share";
    return root + "/end4pC/hidden-app-names/" + app;
}
inline bool appNameHidden(const std::string& app) { return access(hiddenAppNamePath(app).c_str(), F_OK) == 0; }

struct AppNameDisplay {
    const char* app;

    bool hidden = false;
    std::chrono::steady_clock::time_point nextCheck;

    void setHidden(bool hide) {
        const std::filesystem::path path = hiddenAppNamePath(app);
        std::error_code ec;
        if (hide) {
            std::filesystem::create_directories(path.parent_path(), ec);
            if (!ec) { const std::ofstream marker(path, std::ios::app); }
        } else {
            std::filesystem::remove(path, ec);
        }
        hidden = appNameHidden(app);
    }

    bool refresh() {
        const auto now = std::chrono::steady_clock::now();
        if (now < nextCheck) return false;
        nextCheck = now + std::chrono::seconds(1);
        const bool updated = appNameHidden(app);
        const bool changed = hidden != updated;
        hidden = updated;
        return changed;
    }
};
