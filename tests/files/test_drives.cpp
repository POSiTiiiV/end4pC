// The removable drives of Fil3s: which of the objects of UDisks are shown, and what ejecting one of them has to close.
#include <cstdio>

#include "../../src/files/drives.h"

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("FAIL line %d: %s\n", __LINE__, #cond); failures++; } } while (0)

#define IFACE "org.freedesktop.UDisks2."
#define DEV "/org/freedesktop/UDisks2/block_devices/"
#define DRV "/org/freedesktop/UDisks2/drives/"

static std::string block(const std::string& name, const std::string& drive, const std::string& label, bool system, const std::string& rest, const std::string& inside = "/", bool ignore = false, const char* size = "32000000000") {
    return "objectpath '" DEV + name + "': {'" IFACE "Block': {'Drive': <objectpath '" + drive + "'>, 'IdLabel': <'" + label + "'>, 'HintSystem': <" + (system ? "true" : "false") +
           ">, 'HintIgnore': <" + (ignore ? "true" : "false") + ">, 'Size': <uint64 " + size + ">, 'CryptoBackingDevice': <objectpath '" + inside + "'>}" + rest + "}";
}
static std::string filesystem(const std::string& mount = "") {
    return ", '" IFACE "Filesystem': {'MountPoints': <" + (mount.empty() ? std::string("@aay []") : "[b'" + mount + "']") + ">}";
}
static std::string encrypted(const std::string& cleartext = "/") { return ", '" IFACE "Encrypted': {'CleartextDevice': <objectpath '" + cleartext + "'>}"; }
static std::string drive(const std::string& name, const std::string& model) { return "objectpath '" DRV + name + "': {'" IFACE "Drive': {'Model': <'" + model + "'>}}"; }

struct Tree {
    GVariant* all;
    explicit Tree(const std::string& body) {
        GError* error = nullptr;
        all = g_variant_parse(G_VARIANT_TYPE("a{oa{sa{sv}}}"), ("{" + body + "}").c_str(), nullptr, nullptr, &error);
        if (!all) { std::printf("bad test data: %s\n", error->message); std::exit(1); }
        g_variant_ref_sink(all);
    }
    ~Tree() { g_variant_unref(all); }
    udisks::Objects objects() const { return {all}; }
};

int main() {
    const std::string stick = DRV "stick", ssd = DRV "ssd";
    const std::string inner = block("nvme0n1p2", ssd, "", true, encrypted(DEV "dm_2d0")) + ", " + block("dm_2d0", "/", "", true, filesystem("/"), DEV "nvme0n1p2");
    {  // the system stays out; a stick is there before it is mounted, and after
        const Tree t(inner + ", " + drive("stick", "SanDisk 3.2Gen1") + ", " + block("sda", stick, "", false, "") + ", " + block("sda1", stick, "", false, filesystem()));
        const auto v = udisks::volumesOf(t.objects());
        CHECK(v.size() == 1 && v[0].object == DEV "sda1" && v[0].label == "SanDisk 3.2Gen1" && v[0].mount.empty() && !v[0].locked);
        const Tree m(block("sda1", stick, "Photos", false, filesystem("/run/media/me/Photos")));
        const auto w = udisks::volumesOf(m.objects());
        CHECK(w.size() == 1 && w[0].label == "Photos" && w[0].mount == "/run/media/me/Photos");
    }
    {  // an encrypted drive: one row while it is locked, and one row (what is inside) once it is not
        const Tree locked(drive("stick", "SSK Storage") + ", " + block("sda1", stick, "", false, encrypted()));
        const auto v = udisks::volumesOf(locked.objects());
        CHECK(v.size() == 1 && v[0].locked && v[0].label == "SSK Storage" && v[0].mount.empty());
        // The inside has no drive of its own, and may carry the hints of an internal disk: the partition around it decides.
        const Tree open(drive("stick", "SSK Storage") + ", " + block("sda1", stick, "", false, encrypted(DEV "dm_2d1")) + ", " + block("dm_2d1", "/", "", true, filesystem("/run/media/me/x"), DEV "sda1"));
        const auto w = udisks::volumesOf(open.objects());
        CHECK(w.size() == 1 && w[0].object == DEV "dm_2d1" && !w[0].locked && w[0].label == "SSK Storage" && w[0].mount == "/run/media/me/x");
    }
    {  // the EFI partition and what UDisks ignores are not shown; the same name twice is told apart by the size
        const Tree t(block("sdb1", stick, "EFI", false, filesystem() + ", '" IFACE "Partition': {'Type': <'C12A7328-F81F-11D2-BA4B-00A0C93EC93B'>}") + ", " +
                     block("sdb2", stick, "Data", false, filesystem()) + ", " + block("sdb3", stick, "Data", false, filesystem(), "/", false, "500000000") + ", " +
                     block("sdb4", stick, "Hidden", false, filesystem(), "/", true));
        const auto v = udisks::volumesOf(t.objects());
        CHECK(v.size() == 2 && v[0].label == "Data (32 GB)" && v[1].label == "Data (500 MB)");
    }
    {  // ejecting closes everything on that drive, and nothing of another one
        const Tree t(inner + ", " + block("sda1", stick, "A", false, filesystem("/run/media/me/A")) + ", " + block("sda2", stick, "", false, encrypted(DEV "dm_2d1")) + ", " +
                     block("dm_2d1", "/", "B", false, filesystem("/run/media/me/B"), DEV "sda2") + ", " + block("sdb1", DRV "other", "C", false, filesystem("/run/media/me/C")));
        for (const char* clicked : {DEV "sda1", DEV "dm_2d1"}) {
            const auto p = udisks::ejectPlan(t.objects(), clicked);
            CHECK(p.drive == stick && p.mounted.size() == 2 && p.unlocked.size() == 1 && p.unlocked[0] == DEV "sda2");
            for (const auto& [object, mount] : p.mounted) CHECK(mount == "/run/media/me/A" || mount == "/run/media/me/B");
        }
        // Without a drive (a disk image) only the volume itself is closed, not every other block without one.
        const Tree loops(block("loop0", "/", "X", false, filesystem("/run/media/me/X")) + ", " + block("loop1", "/", "Y", false, filesystem("/run/media/me/Y")));
        const auto p = udisks::ejectPlan(loops.objects(), DEV "loop0");
        CHECK(p.drive.empty() && p.mounted.size() == 1 && p.mounted[0].second == "/run/media/me/X");
        CHECK(udisks::ejectPlan(loops.objects(), DEV "gone").mounted.empty());
    }
    {  // A multi-slot reader can lose power to every slot at once.
        const auto slot = [](const char* name, const char* sibling) {
            return "objectpath '" + std::string(DRV) + name + "': {'" IFACE "Drive': {'SiblingId': <'" + sibling + "'>}}";
        };
        const std::string drives = slot("a", "reader") + ", " + slot("b", "reader") + ", " + slot("c", "other");
        const auto selected = block("sda1", DRV "a", "", false, filesystem("/mnt/a"));
        const auto outside = block("sdc1", DRV "c", "", false, filesystem("/mnt/c"));
        const Tree safe(drives + ", " + selected + ", " + outside + ", " + block("sdb1", DRV "b", "", false, filesystem()));
        CHECK(!udisks::hasMountedSibling(safe.objects(), DRV "a"));
        const auto encryptedSlot = block("sdb1", DRV "b", "", false, encrypted(DEV "dm_2d1"));
        const auto mounted = block("dm_2d1", "/", "", false, filesystem("/mnt/b"), DEV "sdb1");
        const Tree busy(drives + ", " + selected + ", " + outside + ", " + encryptedSlot + ", " + mounted);
        CHECK(udisks::hasMountedSibling(busy.objects(), DRV "a"));
        CHECK(!udisks::hasMountedSibling(busy.objects(), DRV "c"));
    }
    if (!failures) std::printf("ok\n");
    return failures ? 1 : 0;
}
