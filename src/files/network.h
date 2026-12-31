// Folders of other computers and phones: sftp, smb, ftp, dav, mtp... GVfs mounts them and shows them as folders under $XDG_RUNTIME_DIR/gvfs, so everything
// else in Files works on them as on any folder. Included once by fil3s.cpp, inside the anonymous namespace, before the App.
#pragma once

struct Connection {
    std::string address;
    std::atomic<bool> cancel{false}, done{false};
    std::mutex mutex;
    std::condition_variable cv;
    // What the server asks: a user and a password, or whether an unknown computer can be trusted.
    bool asking = false, answered = false;
    int flags = 0;
    std::string message, user, password, domain, error, path;
    std::vector<std::string> choices;
    int choice = -1;
    int wakeFd = -1;

    void wake() { const char c = 1; if (wakeFd >= 0 && write(wakeFd, &c, 1) < 0) {} }
    bool ask(int what, const char* text, const char* who, std::vector<std::string> options) {
        std::unique_lock<std::mutex> lock(mutex);
        flags = what;
        message = text ? text : "";
        if (who && user.empty()) user = who;
        choices = std::move(options);
        asking = true;
        answered = false;
        wake();
        cv.wait(lock, [this] { return answered || cancel; });
        asking = false;
        return !cancel;
    }
    void reply() { { std::lock_guard<std::mutex> lock(mutex); answered = true; } cv.notify_all(); }
    void stop() { { std::lock_guard<std::mutex> lock(mutex); cancel = true; } cv.notify_all(); }
};

bool isAddress(const std::string& text) {
    for (const char* scheme : {"sftp://", "ssh://", "smb://", "ftp://", "ftps://", "dav://", "davs://", "mtp://", "nfs://", "afp://", "gphoto2://"}) if (text.rfind(scheme, 0) == 0) return true;
    return false;
}

void onAskPassword(GMountOperation* op, const char* message, const char* user, const char* domain, GAskPasswordFlags flags, gpointer data) {
    auto* c = static_cast<Connection*>(data);
    if (domain && c->domain.empty()) c->domain = domain;
    if (!c->ask(flags, message, user, {})) { g_mount_operation_reply(op, G_MOUNT_OPERATION_ABORTED); return; }
    std::lock_guard<std::mutex> lock(c->mutex);
    if (flags & G_ASK_PASSWORD_NEED_USERNAME) g_mount_operation_set_username(op, c->user.c_str());
    if (flags & G_ASK_PASSWORD_NEED_DOMAIN) g_mount_operation_set_domain(op, c->domain.empty() ? "WORKGROUP" : c->domain.c_str());
    if (flags & G_ASK_PASSWORD_NEED_PASSWORD) g_mount_operation_set_password(op, c->password.c_str());
    g_mount_operation_set_password_save(op, G_PASSWORD_SAVE_FOR_SESSION);
    udisks::wipe(c->password);
    g_mount_operation_reply(op, G_MOUNT_OPERATION_HANDLED);
}
void onAskQuestion(GMountOperation* op, const char* message, const char* const* choices, gpointer data) {
    auto* c = static_cast<Connection*>(data);
    std::vector<std::string> options;
    for (const char* const* choice = choices; choice && *choice; ++choice) options.push_back(*choice);
    if (!c->ask(0, message, nullptr, options)) { g_mount_operation_reply(op, G_MOUNT_OPERATION_ABORTED); return; }
    g_mount_operation_set_choice(op, c->choice);
    g_mount_operation_reply(op, G_MOUNT_OPERATION_HANDLED);
}

std::shared_ptr<Connection> connectTo(const std::string& address, int wakeFd) {
    auto c = std::make_shared<Connection>();
    c->address = address.rfind("ssh://", 0) == 0 ? "sftp" + address.substr(3) : address;
    c->wakeFd = wakeFd;
    std::thread([c] {
        GMainContext* context = g_main_context_new();
        g_main_context_push_thread_default(context);
        GMainLoop* loop = g_main_loop_new(context, FALSE);
        GFile* file = g_file_new_for_uri(c->address.c_str());
        GMountOperation* op = g_mount_operation_new();
        g_signal_connect(op, "ask-password", G_CALLBACK(onAskPassword), c.get());
        g_signal_connect(op, "ask-question", G_CALLBACK(onAskQuestion), c.get());
        std::pair<Connection*, GMainLoop*> state{c.get(), loop};
        g_file_mount_enclosing_volume(file, G_MOUNT_MOUNT_NONE, op, nullptr, [](GObject* source, GAsyncResult* result, gpointer data) {
            auto& [connection, running] = *static_cast<std::pair<Connection*, GMainLoop*>*>(data);
            GError* error = nullptr;
            if (!g_file_mount_enclosing_volume_finish(G_FILE(source), result, &error) && !g_error_matches(error, G_IO_ERROR, G_IO_ERROR_ALREADY_MOUNTED)) {
                std::lock_guard<std::mutex> lock(connection->mutex);
                connection->error = error->message;
            }
            g_clear_error(&error);
            g_main_loop_quit(running);
        }, &state);
        g_main_loop_run(loop);
        if (c->error.empty()) {
            gchar* path = g_file_get_path(file);  // (the folder under gvfs)
            std::lock_guard<std::mutex> lock(c->mutex);
            if (path) c->path = path;
            else c->error = i18n::tr("It is connected, but it cannot be shown as a folder");
            g_free(path);
        }
        g_object_unref(op);
        g_object_unref(file);
        g_main_loop_unref(loop);
        g_main_context_pop_thread_default(context);
        g_main_context_unref(context);
        c->done = true;
        c->wake();
    }).detach();
    return c;
}

// What is connected now: the folders under gvfs. "sftp:host=box,user=me" is shown as "me on box".
std::string gvfsRoot() { return envDir("XDG_RUNTIME_DIR", "/run/user/" + std::to_string(getuid())) + "/gvfs"; }
std::string connectionLabel(const std::string& folder) {
    std::map<std::string, std::string> parts;
    std::stringstream in(folder.substr(folder.find(':') + 1));
    for (std::string part; std::getline(in, part, ',');) if (const size_t eq = part.find('='); eq != std::string::npos) parts[part.substr(0, eq)] = urlDecode(part.substr(eq + 1));
    const std::string host = parts.count("host") ? parts["host"] : parts["server"];
    if (parts.count("share")) return parts["share"] + " · " + host;
    if (host.empty()) return folder;
    return parts.count("user") ? parts["user"] + " · " + host : host;
}
std::vector<Place> connectionList() {
    std::vector<Place> out;
    std::error_code ec;
    for (fs::directory_iterator it(gvfsRoot(), ec), end; !ec && it != end; it.increment(ec)) {
        const std::string name = it->path().filename().string();
        out.push_back({connectionLabel(name), it->path().string(), name.rfind("mtp", 0) == 0 || name.rfind("gphoto", 0) == 0 ? "smartphone" : "server-2"});
    }
    std::sort(out.begin(), out.end(), [](const Place& a, const Place& b) { return a.path < b.path; });
    return out;
}
