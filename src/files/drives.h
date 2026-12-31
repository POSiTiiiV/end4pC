// The removable drives of Files, mounted or not. UDisks is asked over D-Bus in a thread of its own: it says when a drive comes or goes, mounts it, unlocks
// an encrypted one and ejects it. No drawing here, and what decides which drives are shown (volumesOf) is tested alone (tests/files/test_drives.cpp).
#pragma once
#include <gio/gio.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/un.h>

#include <cstdlib>
#include <cstring>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace udisks {

constexpr const char* kName = "org.freedesktop.UDisks2";
constexpr const char* kBlock = "org.freedesktop.UDisks2.Block";
constexpr const char* kFilesystem = "org.freedesktop.UDisks2.Filesystem";
constexpr const char* kEncrypted = "org.freedesktop.UDisks2.Encrypted";
constexpr const char* kPartition = "org.freedesktop.UDisks2.Partition";
constexpr const char* kDrive = "org.freedesktop.UDisks2.Drive";

// A file system the user can open, or an encrypted one that is still locked.
struct Volume {
    std::string object;  // the UDisks object to mount or unlock
    std::string label, mount;
    bool locked = false;
    bool operator==(const Volume&) const = default;
};

inline void wipe(std::string& s) { explicit_bzero(s.data(), s.size()); s.clear(); }

// ---- what UDisks knows -----------------------------------------------------------------------------------------------------------------
// The answer of GetManagedObjects: a{oa{sa{sv}}}. It is borrowed: the caller keeps it alive.
struct Objects {
    GVariant* all = nullptr;

    std::vector<std::string> paths() const {
        std::vector<std::string> out;
        GVariantIter it;
        const char* path;
        GVariant* interfaces;
        g_variant_iter_init(&it, all);
        while (g_variant_iter_next(&it, "{&o@a{sa{sv}}}", &path, &interfaces)) { out.emplace_back(path); g_variant_unref(interfaces); }
        return out;
    }
    GVariant* interface(const std::string& object, const char* name) const {
        if (!g_variant_is_object_path(object.c_str())) return nullptr;
        GVariantIter it;
        const char* path;
        GVariant *interfaces, *found = nullptr;
        g_variant_iter_init(&it, all);
        while (!found && g_variant_iter_next(&it, "{&o@a{sa{sv}}}", &path, &interfaces)) {
            if (object == path) found = g_variant_lookup_value(interfaces, name, G_VARIANT_TYPE("a{sv}"));
            g_variant_unref(interfaces);
        }
        return found;
    }
    bool has(const std::string& object, const char* name) const {
        GVariant* v = interface(object, name);
        if (v) g_variant_unref(v);
        return v != nullptr;
    }
    GVariant* property(const std::string& object, const char* name, const char* key, const char* type) const {
        GVariant* properties = interface(object, name);
        if (!properties) return nullptr;
        GVariant* v = g_variant_lookup_value(properties, key, G_VARIANT_TYPE(type));
        g_variant_unref(properties);
        return v;
    }
    std::string text(const std::string& object, const char* name, const char* key, const char* type = "s") const {
        GVariant* v = property(object, name, key, type);
        const std::string out = v ? g_variant_get_string(v, nullptr) : "";
        if (v) g_variant_unref(v);
        return out;
    }
    bool flag(const std::string& object, const char* name, const char* key) const {
        GVariant* v = property(object, name, key, "b");
        const bool out = v && g_variant_get_boolean(v);
        if (v) g_variant_unref(v);
        return out;
    }
    uint64_t number(const std::string& object, const char* name, const char* key) const {
        GVariant* v = property(object, name, key, "t");
        const uint64_t out = v ? g_variant_get_uint64(v) : 0;
        if (v) g_variant_unref(v);
        return out;
    }
    // The object a property points to ("" when it points to nothing, which UDisks writes as "/").
    std::string link(const std::string& object, const char* name, const char* key) const {
        const std::string to = text(object, name, key, "o");
        return to == "/" ? "" : to;
    }
    std::vector<std::string> mounts(const std::string& object) const {
        std::vector<std::string> out;
        GVariant* v = property(object, kFilesystem, "MountPoints", "aay");
        if (!v) return out;
        for (gsize i = 0; i < g_variant_n_children(v); i++) {
            GVariant* path = g_variant_get_child_value(v, i);
            out.emplace_back(g_variant_get_bytestring(path));
            g_variant_unref(path);
        }
        g_variant_unref(v);
        return out;
    }
    // The block a file system really lives on: for the inside of an encrypted partition, that partition.
    std::string backing(const std::string& object) const {
        const std::string outer = link(object, kBlock, "CryptoBackingDevice");
        return outer.empty() ? object : outer;
    }
};

inline std::string sizeText(uint64_t bytes) {
    char buf[32];
    if (bytes >= 1000000000000ull) std::snprintf(buf, sizeof buf, "%.1f TB", static_cast<double>(bytes) / 1e12);
    else if (bytes >= 1000000000ull) std::snprintf(buf, sizeof buf, "%.0f GB", static_cast<double>(bytes) / 1e9);
    else std::snprintf(buf, sizeof buf, "%.0f MB", static_cast<double>(bytes) / 1e6);
    return buf;
}

// The volumes to show. The disks of the system, what UDisks says to ignore and the EFI partitions stay out.
inline std::vector<Volume> volumesOf(const Objects& objects) {
    std::vector<Volume> out;
    std::vector<uint64_t> sizes;
    std::vector<std::string> paths = objects.paths();
    std::sort(paths.begin(), paths.end());
    for (const std::string& path : paths) {
        const bool filesystem = objects.has(path, kFilesystem), encrypted = objects.has(path, kEncrypted);
        if (!filesystem && !encrypted) continue;
        if (encrypted && !objects.link(path, kEncrypted, "CleartextDevice").empty()) continue;  // unlocked: what is inside is shown instead
        const std::string outer = objects.backing(path);
        if (objects.flag(outer, kBlock, "HintSystem") || objects.flag(outer, kBlock, "HintIgnore") || objects.flag(path, kBlock, "HintIgnore")) continue;
        const std::string type = objects.text(path, kPartition, "Type");
        if (g_ascii_strcasecmp(type.c_str(), "c12a7328-f81f-11d2-ba4b-00a0c93ec93b") == 0 || type == "0xef") continue;
        Volume v;
        v.object = path;
        v.locked = encrypted;
        const auto mounts = objects.mounts(path);
        if (!mounts.empty()) v.mount = mounts.front();
        const uint64_t size = objects.number(path, kBlock, "Size");
        v.label = objects.text(path, kBlock, "IdLabel");
        if (v.label.empty()) v.label = objects.text(outer, kBlock, "IdLabel");
        if (v.label.empty()) v.label = objects.text(objects.link(outer, kBlock, "Drive"), kDrive, "Model");
        if (v.label.empty()) v.label = sizeText(size);
        out.push_back(std::move(v));
        sizes.push_back(size);
    }
    std::vector<bool> repeated(out.size());  // two partitions with the same name are told apart by their size
    for (size_t i = 0; i < out.size(); i++)
        for (size_t j = 0; j < out.size(); j++) if (i != j && out[i].label == out[j].label) repeated[i] = true;
    for (size_t i = 0; i < out.size(); i++) if (repeated[i]) out[i].label += " (" + sizeText(sizes[i]) + ")";
    return out;
}

// What has to be closed before the drive of a volume can be pulled out: every file system of that drive, not only the one that was clicked.
struct EjectPlan {
    std::string drive;
    std::vector<std::pair<std::string, std::string>> mounted;  // the object and where it is mounted
    std::vector<std::string> unlocked;
};
inline EjectPlan ejectPlan(const Objects& objects, const std::string& volume) {
    EjectPlan plan;
    const std::string own = objects.backing(volume);
    plan.drive = objects.link(own, kBlock, "Drive");
    for (const std::string& path : objects.paths()) {
        if (!objects.has(path, kBlock)) continue;
        const std::string outer = objects.backing(path);
        if (plan.drive.empty() ? outer != own : objects.link(outer, kBlock, "Drive") != plan.drive) continue;
        for (const std::string& mount : objects.mounts(path)) plan.mounted.emplace_back(path, mount);
        if (!objects.link(path, kEncrypted, "CleartextDevice").empty()) plan.unlocked.push_back(path);
    }
    return plan;
}

inline bool hasMountedSibling(const Objects& objects, const std::string& drive) {
    const auto siblingId = objects.text(drive, kDrive, "SiblingId");
    if (siblingId.empty()) return false;
    for (const auto& path : objects.paths()) {
        if (!objects.has(path, kFilesystem) || objects.mounts(path).empty()) continue;
        const auto other = objects.link(objects.backing(path), kBlock, "Drive");
        if (other != drive && objects.text(other, kDrive, "SiblingId") == siblingId) return true;
    }
    return false;
}

// Leave the bar a note before UDisks powers off the device. Its last lsblk
// snapshot can still contain the mount even though UDisks finished unmounting.
inline void reportUnmountToShell(const std::string& mount) {
    if (mount.empty() || mount.front() != '/' || mount.find_first_of("\r\n") != std::string::npos) return;
    const char* runtime = std::getenv("XDG_RUNTIME_DIR");
    const std::string path = std::string(runtime ? runtime : "/tmp") + "/end4pC.sock";
    sockaddr_un addr{};
    if (path.size() >= sizeof(addr.sun_path)) return;
    addr.sun_family = AF_UNIX;
    std::memcpy(addr.sun_path, path.c_str(), path.size() + 1);
    const int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return;
    const timeval timeout{0, 250000};
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof timeout);
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof timeout);
    if (connect(fd, reinterpret_cast<const sockaddr*>(&addr), sizeof addr) == 0) {
        const std::string message = "drives unmounted " + mount + "\n";
        if (send(fd, message.data(), message.size(), MSG_NOSIGNAL) == static_cast<ssize_t>(message.size())) {
            char reply[16];
            (void)recv(fd, reply, sizeof reply, 0);
        }
    }
    close(fd);
}

// ---- the thread ------------------------------------------------------------------------------------------------------------------------
struct Result {
    enum class Kind { Open, Eject } kind = Kind::Open;
    std::string object;
    bool ok = false, stillLocked = false, siblingMounted = false;
    std::string mount, error;
    std::vector<std::string> unmounted;
};

class Watch {
public:
    void start(int fd) {
        wakeFd_ = fd;
        context_ = g_main_context_new();
        loop_ = g_main_loop_new(context_, FALSE);
        cancel_ = g_cancellable_new();
        thread_ = std::thread([this] { run(); });
    }
    void stop() {
        if (!thread_.joinable()) return;
        g_cancellable_cancel(cancel_);
        post([this] { g_main_loop_quit(loop_); });
        thread_.join();
        g_main_loop_unref(loop_);
        g_main_context_unref(context_);
        g_object_unref(cancel_);
    }
    ~Watch() { stop(); }

    std::vector<Volume> volumes() { std::lock_guard<std::mutex> lock(mutex_); return volumes_; }
    bool takeChanged() { std::lock_guard<std::mutex> lock(mutex_); return std::exchange(changed_, false); }
    bool take(Result& out) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (results_.empty()) return false;
        out = std::move(results_.front());
        results_.pop_front();
        return true;
    }
    // Mounts a volume (the passphrase is for a locked one). One that is mounted already only says where.
    void open(const std::string& object, std::string passphrase = {}) {
        post([this, object, passphrase = std::move(passphrase)]() mutable { finish(openNow(object, passphrase)); wipe(passphrase); });
    }
    void eject(const std::string& object) { post([this, object] { finish(ejectNow(object)); }); }

private:
    using Task = std::function<void()>;
    std::thread thread_;
    GMainContext* context_ = nullptr;
    GMainLoop* loop_ = nullptr;
    GCancellable* cancel_ = nullptr;
    GDBusConnection* bus_ = nullptr;
    GSource* refresh_ = nullptr;
    int wakeFd_ = -1;
    std::mutex mutex_;
    std::vector<Volume> volumes_;
    std::deque<Result> results_;
    bool changed_ = false;

    void post(Task task) {
        g_main_context_invoke_full(context_, G_PRIORITY_DEFAULT,
            [](gpointer data) -> gboolean { (*static_cast<Task*>(data))(); return G_SOURCE_REMOVE; },
            new Task(std::move(task)), [](gpointer data) { delete static_cast<Task*>(data); });
    }
    void wake() { if (wakeFd_ >= 0) (void)!write(wakeFd_, "d", 1); }
    void finish(Result result) {
        refresh();  // the list first, so the window never opens a drive it still shows as locked
        { std::lock_guard<std::mutex> lock(mutex_); results_.push_back(std::move(result)); }
        wake();
    }

    void run() {
        g_main_context_push_thread_default(context_);
        bus_ = g_bus_get_sync(G_BUS_TYPE_SYSTEM, cancel_, nullptr);
        guint signals = 0;
        if (bus_) {
            g_dbus_connection_set_exit_on_close(bus_, FALSE);
            signals = g_dbus_connection_signal_subscribe(bus_, kName, nullptr, nullptr, nullptr, nullptr, G_DBUS_SIGNAL_FLAGS_NONE,
                [](GDBusConnection*, const char*, const char*, const char*, const char*, GVariant*, gpointer self) { static_cast<Watch*>(self)->refreshSoon(); },
                this, nullptr);
            refresh();
        }
        g_main_loop_run(loop_);
        if (refresh_) { g_source_destroy(refresh_); g_source_unref(refresh_); refresh_ = nullptr; }
        if (signals) g_dbus_connection_signal_unsubscribe(bus_, signals);
        g_clear_object(&bus_);
        g_main_context_pop_thread_default(context_);
    }
    // A drive that is plugged in sends a burst of signals: they are read once.
    void refreshSoon() {
        if (refresh_) return;
        refresh_ = g_timeout_source_new(150);
        g_source_set_callback(refresh_, [](gpointer data) -> gboolean {
            auto* self = static_cast<Watch*>(data);
            g_source_unref(self->refresh_);
            self->refresh_ = nullptr;
            self->refresh();
            return G_SOURCE_REMOVE;
        }, this, nullptr);
        g_source_attach(refresh_, context_);
    }
    void refresh() {
        GVariant* all = objects();
        std::vector<Volume> now;
        if (all) { now = volumesOf({all}); g_variant_unref(all); }
        std::lock_guard<std::mutex> lock(mutex_);
        if (now == volumes_) return;
        volumes_ = std::move(now);
        changed_ = true;
        wake();
    }

    GVariant* call(const std::string& object, const char* interface, const char* method, GVariant* args, const char* reply, int timeout, std::string* error = nullptr) {
        GError* e = nullptr;
        GVariant* out = nullptr;
        if (bus_) out = g_dbus_connection_call_sync(bus_, kName, object.c_str(), interface, method, args, G_VARIANT_TYPE(reply), G_DBUS_CALL_FLAGS_NONE, timeout, cancel_, &e);
        else if (args) g_variant_unref(g_variant_ref_sink(args));
        if (e) {
            g_dbus_error_strip_remote_error(e);
            if (error) *error = e->message;
            g_error_free(e);
        }
        return out;
    }
    GVariant* objects() {
        GVariant* reply = call("/org/freedesktop/UDisks2", "org.freedesktop.DBus.ObjectManager", "GetManagedObjects", nullptr, "(a{oa{sa{sv}}})", -1);
        if (!reply) return nullptr;
        GVariant* all = g_variant_get_child_value(reply, 0);
        g_variant_unref(reply);
        return all;
    }
    // Unmount, Lock, PowerOff...: they only take options. They wait as long as it takes to write what is pending, or to ask for the password of the user.
    bool act(const std::string& object, const char* interface, const char* method, std::string* error = nullptr) {
        GVariant* reply = call(object, interface, method, g_variant_new("(a{sv})", nullptr), "()", G_MAXINT, error);
        if (reply) g_variant_unref(reply);
        return reply != nullptr;
    }

    Result openNow(const std::string& object, const std::string& passphrase) {
        Result r;
        r.object = object;
        GVariant* all = objects();
        if (!all) return r;
        const Objects known{all};
        const bool encrypted = known.has(object, kEncrypted);
        std::string inside = encrypted ? known.link(object, kEncrypted, "CleartextDevice") : object;
        const auto mounts = known.mounts(inside);
        g_variant_unref(all);
        if (!mounts.empty()) { r.ok = true; r.mount = mounts.front(); return r; }
        if (inside.empty()) {
            GVariant* reply = call(object, kEncrypted, "Unlock", g_variant_new("(sa{sv})", passphrase.c_str(), nullptr), "(o)", G_MAXINT, &r.error);
            if (!reply) { r.stillLocked = true; return r; }
            const char* path;
            g_variant_get(reply, "(&o)", &path);
            inside = path;
            g_variant_unref(reply);
        }
        // What was just unlocked is looked at by udev first: its file system can take a moment to appear.
        for (int tries = encrypted ? 20 : 1; tries > 0 && !g_cancellable_is_cancelled(cancel_); tries--) {
            GVariant* now = objects();
            const bool ready = now && Objects{now}.has(inside, kFilesystem);
            if (now) g_variant_unref(now);
            if (ready) break;
            if (tries > 1) g_usleep(100000);
        }
        r.error.clear();
        GVariant* reply = call(inside, kFilesystem, "Mount", g_variant_new("(a{sv})", nullptr), "(s)", G_MAXINT, &r.error);
        if (!reply) return r;
        const char* path;
        g_variant_get(reply, "(&s)", &path);
        r.mount = path;
        r.ok = true;
        g_variant_unref(reply);
        return r;
    }

    Result ejectNow(const std::string& object) {
        Result r;
        r.kind = Result::Kind::Eject;
        r.object = object;
        GVariant* all = objects();
        if (!all) return r;
        const Objects known{all};
        const EjectPlan plan = ejectPlan(known, object);
        const bool found = known.has(object, kBlock), powerOff = known.flag(plan.drive, kDrive, "CanPowerOff"), ejectable = known.flag(plan.drive, kDrive, "Ejectable");
        r.siblingMounted = powerOff && hasMountedSibling(known, plan.drive);
        g_variant_unref(all);
        if (!found || r.siblingMounted) return r;
        for (const auto& [volume, mount] : plan.mounted) {
            if (!act(volume, kFilesystem, "Unmount", &r.error)) return r;
            r.unmounted.push_back(mount);
        }
        for (const std::string& volume : plan.unlocked) if (!act(volume, kEncrypted, "Lock", &r.error)) return r;
        for (const auto& mount : r.unmounted) reportUnmountToShell(mount);
        // Everything is written and closed by now, so a reader that cannot be turned off is still safe to pull out.
        if (powerOff) {
            GVariant* current = objects();
            if (!current) return r;
            r.siblingMounted = hasMountedSibling({current}, plan.drive);
            g_variant_unref(current);
            if (r.siblingMounted || !act(plan.drive, kDrive, "PowerOff", &r.error)) return r;
        } else if (ejectable && !act(plan.drive, kDrive, "Eject", &r.error)) return r;
        r.ok = true;
        return r;
    }
};

}  // namespace udisks
