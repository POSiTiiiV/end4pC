// Copying and moving for Files: folders are merged, a name that is taken is asked about, and what was done is written down so it can be undone.
// A file is written under a temporary name and put in its place when it is whole. So a copy that is stopped leaves nothing behind, and a replaced
// file is replaced, never written over: other hard links to it (a backup made of them) keep the old content.
// Included once by model.h, inside the anonymous namespace. Tested alone by tests/files/test_transfer.cpp.
#pragma once

enum class Clash { Replace, ReplaceOlder, Skip, KeepBoth, Cancel };
struct ClashQuestion {
    std::string from, to;
    bool folders = false;  // both are folders: Replace merges them
    bool mixed = false;    // a file and a folder: neither can take the place of the other
    struct stat a{}, b{};  // the one that comes, the one that is there
};
struct ClashAnswer { Clash what = Clash::Skip; bool all = false; std::string name = {}; };  // name: the one to use for KeepBoth (empty: a free one)

// What a job did. Undoing it is a job too, so its own record is what redoes it.
struct Undo {
    enum Kind { Nothing, Moved, Made, Trashed } kind = Nothing;
    std::vector<std::pair<std::string, std::string>> pairs;  // Moved: from, to. Made: "", the new path. Trashed: where it was, where it is in the Trash
    const char* label = "";
};

// The same name in the same folder, whatever way each path goes there.
bool sameEntry(const fs::path& a, const fs::path& b) {
    struct stat x{}, y{};
    return a.filename() == b.filename() && stat(a.parent_path().c_str(), &x) == 0 && stat(b.parent_path().c_str(), &y) == 0 && x.st_dev == y.st_dev && x.st_ino == y.st_ino;
}

// Puts `from` at `to` on the same file system. 0, or the error.
int renameTo(const std::string& from, const std::string& to, bool replace) {
    if (renameat2(AT_FDCWD, from.c_str(), AT_FDCWD, to.c_str(), replace ? 0 : RENAME_NOREPLACE) == 0) return 0;
    if (replace || errno != EINVAL) return errno;
    struct stat st{};  // (network and FUSE file systems do not know RENAME_NOREPLACE)
    if (lstat(to.c_str(), &st) == 0) return EEXIST;
    return rename(from.c_str(), to.c_str()) == 0 ? 0 : errno;
}

struct Transfer {
    std::function<bool()> stopped = [] { return false; };
    std::function<ClashAnswer(const ClashQuestion&)> ask = [](const ClashQuestion&) { return ClashAnswer{}; };
    std::function<void(const std::string&, uint64_t)> progress = [](const std::string&, uint64_t) {};  // the file, and the bytes done since the last call
    std::optional<ClashAnswer> forFiles, forFolders, forMixed;                                         // the answers that count for all the others
    std::vector<std::pair<std::string, std::string>> moved, made;
    std::string error, last;  // the first thing that went wrong; where the last item went
    int failed = 0, skipped = 0;
    bool cancelled = false;

    bool halted() { return cancelled || (cancelled = stopped()); }
    bool fail(const fs::path& path, const std::string& why) {
        if (failed++ == 0) error = path.filename().string() + ": " + why;
        return false;
    }
    bool fail(const fs::path& path, int code) {
        if (code == ENOSPC || code == EDQUOT) cancelled = true;  // (nothing after this one would fit either)
        return fail(path, std::generic_category().message(code));
    }

    // One item, with everything in it. True when all of it is at its destination. `record`: false inside a folder that is new, which is recorded whole.
    bool one(const fs::path& from, fs::path to, bool move, bool record = true) {
        if (halted()) return false;
        struct stat a{}, b{};
        if (lstat(from.c_str(), &a) != 0) return fail(from, errno);
        const bool folder = S_ISDIR(a.st_mode);
        bool merge = false, replace = false;
        while (lstat(to.c_str(), &b) == 0) {
            if (sameEntry(from, to)) {
                if (move) { last = to; return true; }
                to = freeName(to.parent_path().string(), to.filename().string());  // a copy next to the original
                continue;
            }
            struct stat target{};
            ClashQuestion q{from, to, false, false, a, b};
            const bool ontoFolder = stat(to.c_str(), &target) == 0 && S_ISDIR(target.st_mode);
            q.folders = folder && ontoFolder;
            q.mixed = folder != ontoFolder;
            auto& saved = q.mixed ? forMixed : q.folders ? forFolders : forFiles;
            const ClashAnswer answer = saved ? *saved : ask(q);
            if (answer.all && !saved) saved = ClashAnswer{answer.what, true};
            if (answer.what == Clash::Cancel) { cancelled = true; return false; }
            if (answer.what == Clash::KeepBoth) {
                const fs::path next = answer.name.empty() ? fs::path(freeName(to.parent_path().string(), to.filename().string())) : to.parent_path() / answer.name;
                if (answer.name.empty() && next == to) return fail(from, EEXIST);
                to = next;
                continue;  // (the name that was typed can be taken too)
            }
            const bool newer = std::pair(a.st_mtim.tv_sec, a.st_mtim.tv_nsec) > std::pair(b.st_mtim.tv_sec, b.st_mtim.tv_nsec);
            if (answer.what == Clash::Skip || q.mixed || (answer.what == Clash::ReplaceOlder && !q.folders && !newer)) { skipped++; progress(from.filename().string(), 0); return false; }
            (q.folders ? merge : replace) = true;
            break;
        }
        if (folder) {
            std::error_code ec;
            const std::string source = fs::canonical(from, ec).string() + "/", target = fs::weakly_canonical(to, ec).string() + "/";
            if (ec) return fail(from, ec.value());
            if (target.rfind(source, 0) == 0) return fail(from, i18n::tr("A folder cannot go into itself"));
        }
        if (move && !merge) {
            const int code = renameTo(from, to, replace);
            if (code == 0) {
                struct stat left{};  // two hard links of one file: rename leaves both, and the old one has to go
                if (replace && a.st_nlink > 1 && lstat(from.c_str(), &left) == 0 && left.st_ino == a.st_ino && left.st_dev == a.st_dev) unlink(from.c_str());
                progress(from.filename().string(), static_cast<uint64_t>(folder ? 0 : a.st_size));
                done(from, to, true, record);
                return true;
            }
            if (code == EEXIST) return one(from, to, move, record);  // (it appeared just now)
            if (code != EXDEV) return fail(from, code);
        }
        bool ok;
        if (folder) {
            ok = copyFolder(from, to, a, merge, move, record);
            last = to;  // (its files were the last ones until now)
        } else {
            const int code = S_ISREG(a.st_mode) ? copyFile(from, to, a, replace) : copySpecial(from, to, a, replace);
            if (code == EEXIST) return one(from, to, move, record);
            if (code == ECANCELED) return false;
            if (code) return fail(from, code);
            ok = !move || unlink(from.c_str()) == 0 || fail(from, errno);
            done(from, to, move, record);
        }
        return ok;
    }

  private:
    void done(const fs::path& from, const fs::path& to, bool move, bool record) {
        if (record) (move ? moved : made).emplace_back(move ? from.string() : "", to);
        last = to;
    }
    static std::string partName(const fs::path& to) {
        static std::atomic<unsigned> count{0};
        return (to.parent_path() / (".end4pC-" + std::to_string(getpid()) + "-" + std::to_string(count++) + ".part")).string();
    }
    // The attributes programs keep in files (tags, where it was downloaded from). A drive that has none is fine.
    static void copyAttributes(int in, int out) {
        const ssize_t size = flistxattr(in, nullptr, 0);
        if (size <= 0) return;
        std::string names(static_cast<size_t>(size), '\0');
        const ssize_t got = flistxattr(in, names.data(), names.size());
        for (ssize_t at = 0; at < got; at += static_cast<ssize_t>(std::strlen(names.c_str() + at)) + 1) {
            const char* name = names.c_str() + at;
            if (std::strncmp(name, "user.", 5) != 0) continue;
            const ssize_t n = fgetxattr(in, name, nullptr, 0);
            if (n < 0) continue;
            std::string value(static_cast<size_t>(n), '\0');
            if (fgetxattr(in, name, value.data(), value.size()) == n) fsetxattr(out, name, value.data(), value.size(), 0);
        }
    }

    bool copyFolder(const fs::path& from, const fs::path& to, const struct stat& a, bool merge, bool move, bool record) {
        if (!merge && mkdir(to.c_str(), 0700) != 0) return errno == EEXIST ? one(from, to, move, record) : fail(from, errno);
        done(from, to, move, record && !merge);
        std::vector<fs::path> children;
        std::error_code ec;
        for (fs::directory_iterator it(from, ec), end; !ec && it != end; it.increment(ec)) children.push_back(it->path());
        bool all = !ec || fail(from, ec.value());
        for (const fs::path& child : children) {
            all &= one(child, to / child.filename(), move, record && merge);
            if (cancelled) break;
        }
        if (!merge) {  // last, so a folder that cannot be written to still gets its files
            const int in = open(from.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC), out = open(to.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
            if (in >= 0 && out >= 0) copyAttributes(in, out);
            if (out >= 0) {
                fchmod(out, a.st_mode & 0777);
                const struct timespec times[2] = {a.st_atim, a.st_mtim};
                futimens(out, times);
                close(out);
            }
            if (in >= 0) close(in);
        }
        if (move && all && rmdir(from.c_str()) != 0) return fail(from, errno);
        return all && !cancelled;
    }

    int copySpecial(const fs::path& from, const fs::path& to, const struct stat& a, bool replace) {
        const std::string part = partName(to);
        if (S_ISLNK(a.st_mode)) {
            std::error_code ec;
            const fs::path target = fs::read_symlink(from, ec);
            if (ec) return ec.value();
            if (symlink(target.c_str(), part.c_str()) != 0) return errno;
        } else if (!S_ISFIFO(a.st_mode)) return ENOTSUP;
        else if (mkfifo(part.c_str(), a.st_mode & 0777) != 0) return errno;
        const int code = renameTo(part, to, replace);
        if (code) unlink(part.c_str());
        return code;
    }

    int copyFile(const fs::path& from, const fs::path& to, const struct stat& a, bool replace) {
        const std::string name = from.filename().string(), part = partName(to);
        progress(name, 0);
        const int in = open(from.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
        if (in < 0) return errno;
        const int out = open(part.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
        if (out < 0) { const int code = errno; close(in); return code; }
        int code = 0;
        if (ioctl(out, FICLONE, in) == 0) progress(name, static_cast<uint64_t>(a.st_size));  // the same drive (btrfs, xfs): at once, and no space used
        else code = copyBytes(in, out, name, a.st_size);
        if (!code) {
            copyAttributes(in, out);
            fchmod(out, a.st_mode & 0777);
            const struct timespec times[2] = {a.st_atim, a.st_mtim};
            futimens(out, times);
        }
        close(in);
        if (close(out) != 0 && !code) code = errno;  // (a network drive can say only now that it is full)
        if (!code) code = renameTo(part, to, replace);
        if (code) unlink(part.c_str());
        return code;
    }

    int copyBytes(int in, int out, const std::string& name, off_t size) {
        std::vector<char> buffer;
        bool inKernel = true;
        off_t at = 0;
        while (true) {
            // The holes of a sparse file (a disk image) stay holes.
            off_t data = at, end = std::numeric_limits<off_t>::max();
            if (at < size) {
                data = lseek(in, at, SEEK_DATA);
                if (data < 0 && errno == ENXIO) { at = size; break; }
                if (data < 0) data = at;
                else if (const off_t hole = lseek(in, data, SEEK_HOLE); hole > data && hole < size) end = hole;
            }
            progress(name, static_cast<uint64_t>(data - at));
            at = data;
            while (at < end) {
                if (halted()) return ECANCELED;
                const size_t want = static_cast<size_t>(std::min<off_t>(end - at, 8 << 20));
                ssize_t n = -1;
                if (inKernel) {
                    off_t from = at, to = at;
                    n = copy_file_range(in, &from, out, &to, want, 0);
                    if (n < 0 && errno == EINTR) continue;
                    if (n < 0 && (errno == ENOSPC || errno == EDQUOT || errno == EIO)) return errno;
                    if (n < 0 || (n == 0 && at == 0)) inKernel = false;  // (not between these two drives, or a file of /proc that claims to be empty)
                }
                if (!inKernel) {
                    buffer.resize(1 << 20);
                    n = pread(in, buffer.data(), std::min(want, buffer.size()), at);
                    if (n < 0 && errno == EINTR) continue;
                    if (n < 0) return errno;
                    for (ssize_t done = 0; done < n;) {
                        const ssize_t w = pwrite(out, buffer.data() + done, static_cast<size_t>(n - done), at + done);
                        if (w < 0 && errno == EINTR) continue;
                        if (w <= 0) return w < 0 ? errno : EIO;
                        done += w;
                    }
                }
                if (n == 0) return ftruncate(out, at) == 0 ? 0 : errno;  // the end of the file, wherever it is now
                at += n;
                progress(name, static_cast<uint64_t>(n));
            }
        }
        return ftruncate(out, at) == 0 ? 0 : errno;
    }
};

// How much there is to copy (for the progress bar).
uint64_t measure(const std::vector<std::string>& paths, const std::function<bool()>& stopped) {
    uint64_t total = 0;
    const auto add = [&](const fs::path& path) {
        struct stat st{};
        if (lstat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode)) total += static_cast<uint64_t>(st.st_size);
    };
    for (const std::string& path : paths) {
        add(path);
        std::error_code ec;
        if (fs::is_symlink(path, ec)) continue;
        for (fs::recursive_directory_iterator it(path, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end && !stopped(); it.increment(ec)) add(it->path());
    }
    return total;
}
