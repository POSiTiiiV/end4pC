#!/usr/bin/env python3
"""end4pC session settings: default apps, audio devices, power profile. Everything is read from and applied to the system itself.

Usage:
  system_session.py --apps-get                 kind=desktop-file lines
  system_session.py --apps-list KIND           "desktop-file|Name" lines of the apps that can open that kind
  system_session.py --apps-set KIND DESKTOP    for every type of that kind the app can open, not only the common ones
  system_session.py --terminals-list           "command|Name" lines of the terminals
  system_session.py --chooser on|off|status    Files as the Open / Save dialog of other programs (scripts/fil3s-chooser.sh)
  system_session.py --audio-get                sink=ID, source=ID, micmute=0|1
  system_session.py --audio-list sinks|sources "ID|Name" lines
  system_session.py --audio-set ID | --mic-mute 0|1
  system_session.py --charge-set 80|85|100    set and read back the battery stop threshold
  system_session.py --power-get | --power-list | --power-set PROFILE
  system_session.py --hostname-set NAME        the host name of the computer (hostnamectl asks polkit; the shell's own agent shows the password box)
  system_session.py --time-get | --time-list | --time-zone NAME | --time-ntp 0|1   (time zone and automatic time, through timedatectl)
  system_session.py --greeter-get | --greeter-set 0|1   the end4pC login screen (greetd): read it, or install / undo it (pkexec asks for the password)
  system_session.py --bundle                   everything the System page lists and reads, in one process:
                                               "@@name" lines, each followed by that command's lines
KIND is one of: browser mail files video music image pdf text archive
"""
import glob
import json
import os
import re
import subprocess
import sys

HOME = os.path.expanduser("~")
DATA = os.environ.get("XDG_DATA_HOME", os.path.join(HOME, ".local/share"))
APP_DIRS = [os.path.join(DATA, "applications"), "/usr/local/share/applications", "/usr/share/applications",
            "/var/lib/flatpak/exports/share/applications", os.path.join(DATA, "flatpak/exports/share/applications")]

# kind -> (the mime types it always sets, the one that decides which apps are offered, the others of that kind: set when the app says it opens them)
KINDS = {
    "browser": (["x-scheme-handler/http", "x-scheme-handler/https", "text/html"], "x-scheme-handler/https",
                r"application/xhtml\+xml|application/x-extension-\w+|x-scheme-handler/(about|unknown|chrome)"),
    "mail": (["x-scheme-handler/mailto"], "x-scheme-handler/mailto", r"message/rfc822"),
    "files": (["inode/directory", "application/x-directory"], "inode/directory", r"inode/.*"),
    "video": (["video/mp4", "video/x-matroska", "video/webm", "video/mpeg"], "video/mp4", r"video/.*"),
    "music": (["audio/mpeg", "audio/flac", "audio/x-wav", "audio/ogg", "audio/x-vorbis+ogg", "audio/x-opus+ogg", "audio/x-flac+ogg"], "audio/mpeg", r"audio/.*"),
    "image": (["image/png", "image/jpeg", "image/webp", "image/gif"], "image/png", r"image/.*"),
    "pdf": (["application/pdf"], "application/pdf", r"application/pdf"),
    "text": (["text/plain", "application/json", "application/xml", "application/yaml", "application/toml", "application/x-shellscript",
              "application/x-php", "application/x-perl", "application/x-ruby", "application/sql"], "text/plain", r"text/(?!html|calendar|vcard|csv|tab-).*"),
    "archive": (["application/zip"], "application/zip",
                r"application/(zip|gzip|bzip2|zstd|vnd\.rar|x-(7z-compressed|rar|tar|bzip[123]?|xz|lzma|lzip|lz4|lzop|lha|arj|cpio|compress|.*-compressed-tar))"),
}


def mime_database(name):
    """The lines of a file of the shared mime database ("types", or "aliases": old name, the name files really get)."""
    try:
        with open(os.path.join("/usr/share/mime", name)) as f:
            return f.read().splitlines()
    except OSError:
        return []


def types_of(kind, declared):
    """Every type an app gets when it is chosen for a kind: a text editor all text and code (few of them list it all), the others what they list."""
    always, _, others = KINDS[kind]
    alias = dict(line.split(" ", 1) for line in mime_database("aliases") if " " in line)
    offered = set(declared) | {alias[m] for m in declared if m in alias}
    if kind == "text":
        offered |= set(mime_database("types"))
    return always + sorted(m for m in offered if re.fullmatch(others, m) and m not in always)


def run(*cmd):
    try:
        return subprocess.run(cmd, capture_output=True, text=True, timeout=8).stdout
    except Exception:
        return ""


def desktop_entries():
    """desktop-file -> (name, the mime types it opens, hidden from menus)"""
    out = {}
    for d in APP_DIRS:
        for path in glob.glob(os.path.join(d, "*.desktop")):
            did = os.path.basename(path)
            if did in out:
                continue
            name, mimes, hidden = "", "", False
            try:
                with open(path, errors="ignore") as f:
                    in_entry = False
                    for line in f:
                        line = line.strip()
                        if line.startswith("["):
                            in_entry = line == "[Desktop Entry]"
                        elif in_entry and line.startswith("Name=") and not name:
                            name = line[5:]
                        elif in_entry and line.startswith("MimeType="):
                            mimes = line[9:]
                        elif in_entry and line in ("NoDisplay=true", "Hidden=true"):
                            hidden = True
            except OSError:
                continue
            out[did] = (name or did, set(m for m in mimes.split(";") if m), hidden)
    return out


def default_for(mime):
    """The default app of a mime type, read from the files xdg-mime writes (running xdg-mime itself costs 50 ms each)."""
    cfg = os.environ.get("XDG_CONFIG_HOME", os.path.join(HOME, ".config"))
    for path in (os.path.join(cfg, "mimeapps.list"), "/etc/xdg/mimeapps.list", "/usr/share/applications/mimeapps.list"):
        try:
            sect = ""
            with open(path, errors="ignore") as f:
                for line in f:
                    line = line.strip()
                    if line.startswith("["):
                        sect = line
                    elif sect == "[Default Applications]" and line.startswith(mime + "="):
                        for did in line.split("=", 1)[1].split(";"):
                            if did:
                                return did
        except OSError:
            pass
    for d in APP_DIRS:
        try:
            with open(os.path.join(d, "mimeinfo.cache"), errors="ignore") as f:
                for line in f:
                    if line.startswith(mime + "="):
                        return line.split("=", 1)[1].split(";")[0]
        except OSError:
            pass
    return ""


# ---- the file manager that "Show in folder" uses
# xdg-mime only decides what opens a folder. Firefox's "Open containing folder" (and other apps' "Show in folder") ask the session bus for
# org.freedesktop.FileManager1, and every file manager installed brings a service file for that name: the bus starts the one it finds first
# (Nautilus, when both Nautilus and Dolphin are installed), whatever the default app is. A service file of the user's own wins over the system's,
# so the default file manager gets a copy of its own service file there.
FM_NAME = "org.freedesktop.FileManager1"
SERVICE_DIRS = ["/usr/local/share/dbus-1/services", "/usr/share/dbus-1/services"]


def service_files():
    """(path, Exec program, text) of the system's service files for the FileManager1 name."""
    out = []
    for d in SERVICE_DIRS:
        for path in glob.glob(os.path.join(d, "*.service")):
            try:
                with open(path, errors="ignore") as f:
                    text = f.read()
            except OSError:
                continue
            if not re.search(r"^Name=" + re.escape(FM_NAME) + r"\s*$", text, re.M):
                continue
            m = re.search(r"^Exec=(\S+)", text, re.M)
            if m:
                out.append((path, os.path.basename(m.group(1)), text))
    return out


def exec_program(desktop):
    """The program of the Exec line of a desktop file ("dolphin" for `dolphin %u`)."""
    for d in APP_DIRS:
        try:
            with open(os.path.join(d, desktop), errors="ignore") as f:
                in_entry = False
                for line in f:
                    line = line.strip()
                    if line.startswith("["):
                        in_entry = line == "[Desktop Entry]"
                    elif in_entry and line.startswith("Exec="):
                        for tok in line[5:].split():
                            if tok != "env" and "=" not in tok and not tok.startswith("-"):
                                return os.path.basename(tok)
                        return ""
        except OSError:
            continue
    return ""


def reload_bus():
    """The session bus rereads its service files (it does not watch a folder that did not exist when it started)."""
    run("busctl", "--user", "call", "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", "ReloadConfig")


def files_sync():
    """Makes the default file manager the one the bus starts for FileManager1. Idempotent; without a matching service file the override goes."""
    mine = os.path.join(DATA, "dbus-1", "services", FM_NAME + ".service")
    if default_for("inode/directory") == CHOOSER_DESKTOP and os.access(CHOOSER_BIN, os.X_OK):
        return  # (Files answers FileManager1 through its chooser service: chooser_sync writes that file)
    prog = exec_program(default_for("inode/directory"))
    text = next((t for _, p, t in service_files() if prog and p == prog), None)
    if text is None:
        if os.path.exists(mine):
            os.remove(mine)
            reload_bus()
        return
    try:
        with open(mine, errors="ignore") as f:
            if f.read() == text:
                return
    except OSError:
        pass
    os.makedirs(os.path.dirname(mine), exist_ok=True)
    with open(mine, "w") as f:
        f.write(text)
    reload_bus()


# ---- the file chooser of other programs
# Firefox, Geany and every GTK / Qt program ask xdg-desktop-portal for their Open and Save dialogs. When Files is the default file manager it
# answers them too (build/end4pC-portal-filechooser opens it in --pick mode); with any other file manager the dialogs are the system's again.
CHOOSER_NAME = "end4pc"
CHOOSER_KEY = "org.freedesktop.impl.portal.FileChooser"
CHOOSER_DESKTOP = "end4pC-fil3s.desktop"
CHOOSER_BIN = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "build", "end4pC-portal-filechooser")
CONFIG = os.environ.get("XDG_CONFIG_HOME", os.path.join(HOME, ".config"))


def portals_conf():
    """The portals.conf that applies to this desktop: the one named after it when it exists (that is the one the portal reads), else the general one."""
    folder = os.path.join(CONFIG, "xdg-desktop-portal")
    for desktop in os.environ.get("XDG_CURRENT_DESKTOP", "").lower().split(":"):
        path = os.path.join(folder, f"{desktop}-portals.conf")
        if desktop and os.path.exists(path):
            return path
    return os.path.join(folder, "portals.conf")


def portals_prefer(path, enabled):
    """Puts the chooser first in the FileChooser line of the [preferred] section (what was there stays after it as the second choice), or takes it out. True when the file changed."""
    try:
        with open(path) as f:
            lines = f.read().splitlines()
    except OSError:
        lines = []
    index = next((i for i, l in enumerate(lines) if l.split("=")[0].strip() == CHOOSER_KEY), None)
    others = []
    if index is not None:
        others = [v for v in lines[index].split("=", 1)[1].strip().split(";") if v and v != CHOOSER_NAME]
    value = ";".join(([CHOOSER_NAME] if enabled else []) + others)
    line = f"{CHOOSER_KEY} = {value}" if value else None
    if index is not None:
        if lines[index] == line:
            return False
        if line is None:
            del lines[index]
        else:
            lines[index] = line
    elif line is not None:
        head = next((i for i, l in enumerate(lines) if l.strip() == "[preferred]"), None)
        if head is None:
            lines = ["[preferred]"] + lines
            head = 0
        lines.insert(head + 1, line)
    else:
        return False
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w") as f:
        f.write("\n".join(lines) + "\n")
    return True


def write_if_changed(path, text):
    try:
        with open(path) as f:
            if f.read() == text:
                return False
    except OSError:
        pass
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w") as f:
        f.write(text)
    return True


FIREFOX_PREF = 'user_pref("widget.use-xdg-desktop-portal.file-picker", 1);'
FIREFOX_ROOTS = [os.path.join(CONFIG, "mozilla", "firefox"), os.path.join(HOME, ".mozilla", "firefox")]


def firefox_portal(enabled):
    """Firefox draws its own dialog unless told to use the portal: the setting goes into the user.js of each profile (and out again). True when a file changed."""
    changed = False
    for root in FIREFOX_ROOTS:
        for prefs in glob.glob(os.path.join(root, "*", "prefs.js")):
            path = os.path.join(os.path.dirname(prefs), "user.js")
            try:
                with open(path) as f:
                    lines = f.read().splitlines()
            except OSError:
                lines = []
            kept = [l for l in lines if l.strip() != FIREFOX_PREF]
            if enabled:
                kept.append(FIREFOX_PREF)
            if kept == lines:
                continue
            if kept:
                with open(path, "w") as f:
                    f.write("\n".join(kept) + "\n")
            else:
                os.remove(path)
            changed = True
    return changed


def chooser_sync(enabled=None):
    """Installs or removes the chooser service: to match the default file manager, or as told (True / False). Idempotent; the portal is restarted only when something changed."""
    if enabled is None:
        enabled = default_for("inode/directory") == CHOOSER_DESKTOP
    enabled = enabled and os.access(CHOOSER_BIN, os.X_OK)
    bus_name = f"org.freedesktop.impl.portal.desktop.{CHOOSER_NAME}"
    service = os.path.join(DATA, "dbus-1", "services", bus_name + ".service")
    manager = os.path.join(DATA, "dbus-1", "services", FM_NAME + ".service")  # ("Show in folder" of Firefox and others: the same service answers it)
    portal = os.path.join(DATA, "xdg-desktop-portal", "portals", CHOOSER_NAME + ".portal")
    changed = portals_prefer(portals_conf(), enabled)
    firefox_portal(enabled)  # (it is read when Firefox starts: it needs no portal restart)
    if enabled:
        changed |= write_if_changed(service, f"[D-BUS Service]\nName={bus_name}\nExec={CHOOSER_BIN}\n")
        changed |= write_if_changed(manager, f"[D-BUS Service]\nName={FM_NAME}\nExec={CHOOSER_BIN}\n")
        changed |= write_if_changed(portal, f"[portal]\nDBusName={bus_name}\nInterfaces={CHOOSER_KEY}\n")
    else:
        for path in (service, portal):
            if os.path.exists(path):
                os.remove(path)
                changed = True
        try:
            with open(manager) as f:
                ours = CHOOSER_BIN in f.read()
        except OSError:
            ours = False
        if ours:  # (the file manager that is the default now brings its own copy: files_sync)
            os.remove(manager)
            changed = True
            files_sync()
    if changed:
        reload_bus()
        run("systemctl", "--user", "restart", "xdg-desktop-portal")


def chooser_command(action):
    """--chooser on | off | status: the same thing the Default Apps setting does, by hand (scripts/fil3s-chooser.sh)."""
    if action == "status":
        installed = os.path.exists(os.path.join(DATA, "xdg-desktop-portal", "portals", CHOOSER_NAME + ".portal"))
        print("on" if installed else "off")
    elif action in ("on", "off"):
        if action == "on" and not os.access(CHOOSER_BIN, os.X_OK):
            sys.exit("build/end4pC-portal-filechooser is missing: build the shell first (ninja -C build)")
        chooser_sync(action == "on")


def apps_get():
    files_sync()  # (what was chosen before this existed gets its service file the first time the page is read)
    chooser_sync()
    for kind, (_, key, _) in KINDS.items():
        print(f"{kind}={default_for(key)}")


def apps_list(kind):
    if kind not in KINDS:
        return
    key = KINDS[kind][1]
    now = default_for(key)
    rows = [(name.lower(), did, name) for did, (name, mimes, hidden) in desktop_entries().items() if key in mimes and (not hidden or did == now)]
    for _, did, name in sorted(rows):
        print(f"{did}|{name}")


def terminals_list():
    """The terminals installed, and the one in use when it is another command (typed with `end4pC "set terminal ..."`)."""
    rows = {}
    for d in APP_DIRS:
        for path in glob.glob(os.path.join(d, "*.desktop")):
            try:
                with open(path, errors="ignore") as f:
                    entry = f.read().split("\n[", 1)[0]
            except OSError:
                continue
            get = lambda key: next(iter(re.findall(rf"^{key}=(.*)$", entry, re.M)), "")
            command = get("Exec").split(" ")[0]
            if "TerminalEmulator" in get("Categories").split(";") and command and get("NoDisplay") != "true":
                rows.setdefault(command, get("Name") or command)
    try:
        with open(os.path.join(DATA, "end4pC", "config.json")) as f:
            now = json.load(f).get("terminal", "")
    except (OSError, ValueError):
        now = ""
    if now:
        rows.setdefault(now, now)
    for command, name in sorted(rows.items(), key=lambda r: r[1].lower()):
        print(f"{command}|{name}")


def drop_file_scheme():
    """An app set for file:// links gets every local file GTK programs open, before the type is looked at: no choice would count."""
    path = os.path.join(CONFIG, "mimeapps.list")
    try:
        with open(path, errors="surrogateescape") as f:
            lines = f.readlines()
    except OSError:
        return
    kept = [line for line in lines if not line.startswith("x-scheme-handler/file=")]
    if kept != lines:
        with open(path + ".new", "w", errors="surrogateescape") as f:
            f.writelines(kept)
        os.replace(path + ".new", os.path.realpath(path))


def terminal_entry(desktop):
    """xdg-open runs apps like Micro and Vim without the terminal they need: the user's own copy of their entry opens it (Terminal=false then)."""
    path = next((p for p in (os.path.join(d, desktop) for d in APP_DIRS) if os.path.exists(p)), None)
    if not path:
        return
    with open(path, errors="surrogateescape") as f:
        entry, bar, actions = f.read().partition("\n[Desktop Action")
    if not re.search(r"^Terminal=true\s*$", entry, re.M):
        return
    opener = os.path.join(os.path.dirname(os.path.abspath(__file__)), "open-default.sh")
    entry = re.sub(r"^Terminal=true\s*$", "Terminal=false", entry, flags=re.M)
    entry = re.sub(r"^Exec=", lambda _: f"Exec={opener} terminal ", entry, flags=re.M)
    os.makedirs(APP_DIRS[0], exist_ok=True)
    with open(os.path.join(APP_DIRS[0], desktop), "w", errors="surrogateescape") as f:
        f.write(entry + bar + actions)


def apps_set(kind, desktop):
    if kind not in KINDS or not desktop.endswith(".desktop"):
        return
    drop_file_scheme()
    terminal_entry(desktop)
    run("xdg-mime", "default", desktop, *types_of(kind, desktop_entries().get(desktop, ("", (), False))[1]))
    if kind == "files":
        files_sync()
        chooser_sync()


# ---- audio
def wpctl_list(section):
    """Lines of `wpctl status` under Sinks: / Sources: -> (id, name, is_default)."""
    out, inside = [], False
    for line in run("wpctl", "status").splitlines():
        if re.search(r"[├└]─ (Sinks|Sources|Filters|Streams|Devices|Sink endpoints|Source endpoints):", line):
            inside = f"─ {section}:" in line
            continue
        if re.match(r"^\S", line) and not line.startswith(" "):
            inside = False
        if inside:
            m = re.search(r"(\*)?\s*(\d+)\.\s+(.*?)\s+\[vol:", line)
            if m:
                out.append((m.group(2), m.group(3).strip(), bool(m.group(1))))
    return out


def audio_get():
    for key, section in (("sink", "Sinks"), ("source", "Sources")):
        items = wpctl_list(section)
        cur = next((i for i, _, d in items if d), "")
        if not cur and items:  # No default marked in the listing: look up the default node directly
            m = re.match(r"id (\d+)", run("wpctl", "inspect", "@DEFAULT_AUDIO_SINK@" if key == "sink" else "@DEFAULT_AUDIO_SOURCE@"))
            if m and any(i == m.group(1) for i, _, _ in items):
                cur = m.group(1)
        print(f"{key}={cur}")
    muted = "[MUTED]" in run("wpctl", "get-volume", "@DEFAULT_AUDIO_SOURCE@")
    print(f"micmute={1 if muted else 0}")


def audio_list(which):
    for i, name, _ in wpctl_list("Sinks" if which == "sinks" else "Sources"):
        print(f"{i}|{name}")


# ---- battery charging limit
def battery_limit():
    def read(path):
        try:
            with open(path, encoding="ascii") as source:
                return source.read().strip()
        except OSError:
            return ""

    batteries = []
    for path in sorted(glob.glob("/sys/class/power_supply/*")):
        if read(f"{path}/type") != "Battery" or read(f"{path}/scope") == "Device" or read(f"{path}/present") == "0":
            continue
        end = f"{path}/charge_control_end_threshold"
        value = read(end)
        start = read(f"{path}/charge_control_start_threshold")
        if value.isdecimal() and 0 <= int(value) <= 100:
            modes = read(f"{path}/charge_types").split()
            mode = next((item[1:-1] for item in modes if item.startswith("[") and item.endswith("]")), "")
            can_switch = {"Custom", "Standard"} <= {item.strip("[]") for item in modes}
            batteries.append((end, value, start if start.isdecimal() else "",
                              f"{path}/charge_types" if can_switch else "", mode))
    # A single preset needs an unambiguous target.
    return batteries[0] if len(batteries) == 1 else ("", "", "", "")


def charge_get():
    _, value, start, mode_path, mode = battery_limit()
    if mode_path and mode != "Custom":
        value, start = ("100" if mode == "Standard" else "inactive"), ""
    print(f"chargeLimit={value}")
    print(f"chargeStart={start if not mode_path or mode == 'Custom' else ''}")
    print(f"chargeMode={mode if mode_path else ''}")


def write_charge_setting(path, value):
    try:
        with open(path, "w", encoding="ascii") as setting:
            setting.write(value + "\n")
    except PermissionError:
        # Authorize the system tee executable with the discovered sysfs path.
        subprocess.run(
            ["/usr/bin/pkexec", "--disable-internal-agent", "/usr/bin/tee", path],
            input=value + "\n", text=True, stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL, check=True, timeout=120,
        )


def charge_set(value):
    path, current, start, mode_path, mode = battery_limit()
    use_standard = bool(mode_path) and value == "100"
    if not path or value not in ("80", "85", "100") or (not use_standard and start and int(value) <= int(start)):
        print("rejected")
    else:
        try:
            if use_standard:
                if mode != "Standard":
                    write_charge_setting(mode_path, "Standard")
            else:
                if value != current:
                    write_charge_setting(path, value)
                if mode_path and mode != "Custom":
                    write_charge_setting(mode_path, "Custom")
        except (OSError, subprocess.SubprocessError):
            print("failed")
        else:
            print("ok")
    charge_get()


# ---- power profile (via power-profiles-daemon on the system bus; powerprofilesctl takes 250 ms to start)
PP = ["busctl", "--system"]
PP_OBJ = ["net.hadess.PowerProfiles", "/net/hadess/PowerProfiles", "net.hadess.PowerProfiles"]


def power_get():
    m = re.search(r'"([\w-]+)"', run(*PP, "get-property", *PP_OBJ, "ActiveProfile"))
    print(m.group(1) if m else "")


def power_list():
    for name in re.findall(r'"Profile" s "([\w-]+)"', run(*PP, "get-property", *PP_OBJ, "Profiles")):
        print(name)


def power_set(name):
    run(*PP, "set-property", *PP_OBJ, "ActiveProfile", "s", name)


# ---- time zone and automatic time (timedatectl asks polkit; the shell's own agent shows the password box)
def time_get():
    for line in run("timedatectl", "show", "-p", "Timezone", "-p", "NTP").splitlines():
        key, _, value = line.partition("=")
        if key == "Timezone" and value:
            print("timezone=" + value)
        elif key == "NTP":
            print("ntp=" + ("1" if value == "yes" else "0"))


def time_list():
    for name in run("timedatectl", "list-timezones").split():
        print(name + "|" + name.replace("_", " "))


def run_wait(*cmd):
    """For the changes that ask for the password: the box of the polkit agent stays open for as long as the person takes."""
    try:
        subprocess.run(cmd, capture_output=True, text=True, timeout=300)
    except Exception:
        pass


def time_zone(name):
    run_wait("timedatectl", "set-timezone", name)


def time_ntp(on):
    run_wait("timedatectl", "set-ntp", "true" if on == "1" else "false")


# ---- the login screen (installer/greetd/install-system.sh does the root part; polkit asks for the password)
GREETD_CONF = "/etc/greetd/config.toml"
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GREET_INSTALLER = os.path.join(ROOT, "installer/greetd/install-system.sh")
GREET_BIN = os.path.join(ROOT, "build/end4pC-greet")


def greeter_get():
    """Printed only when the project has the installer (the switch is shown even where greetd is not installed yet)."""
    if not os.path.isfile(GREET_INSTALLER):
        return
    try:
        with open(GREETD_CONF, encoding="utf-8") as f:
            ours = f.readline().startswith("# end4pC:")
    except OSError:
        ours = False
    print("greeter=" + ("1" if ours else "0"))


# the packages that bring greetd, by package manager (the text greeter, agreety, is the fallback of the login screen)
GREETD_PACKAGES = [("pacman", ["pacman", "-S", "--needed", "--noconfirm", "greetd", "greetd-agreety"]),
                   ("dnf", ["dnf", "install", "-y", "greetd"]),
                   ("apt-get", ["apt-get", "install", "-y", "greetd"]),
                   ("zypper", ["zypper", "--non-interactive", "install", "greetd"]),
                   ("xbps-install", ["xbps-install", "-y", "greetd"]),
                   ("apk", ["apk", "add", "greetd", "greetd-agreety"])]


def greeter_set(on):
    import getpass
    import shutil
    if on == "1":
        if not shutil.which("greetd"):
            for tool, cmd in GREETD_PACKAGES:
                if shutil.which(tool):
                    run_wait("pkexec", *cmd)
                    break
        if not shutil.which("greetd"):
            return  # no package manager known, or the install was refused: nothing changes
        cmd = ["pkexec", GREET_INSTALLER, "--system", getpass.getuser()]
        if os.path.isfile(GREET_BIN):
            cmd += ["--bin", GREET_BIN]
        run_wait(*cmd)
        if os.path.isfile(GREET_BIN):
            run(GREET_BIN, "--sync")  # the look the login screen shows
    else:
        run_wait("pkexec", GREET_INSTALLER, "--uninit")


def hostname_set(name):
    run_wait("hostnamectl", "set-hostname", name)


def bundle():
    """One run for the whole page (nineteen separate Python starts made opening Settings visibly slower)."""
    import contextlib
    import io
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import system_appearance as ap

    def section(name, fn, *args):
        buf = io.StringIO()
        try:
            with contextlib.redirect_stdout(buf):
                fn(*args)
        except Exception:
            pass
        print(f"@@{name}")
        print(buf.getvalue(), end="")

    section("get-appearance", ap.get)
    section("get-apps", apps_get)
    section("get-audio", audio_get)
    section("get-power", power_get)
    section("get-charge", charge_get)
    section("get-time", time_get)
    section("get-greeter", greeter_get)
    section("sys:cursor", lambda: print("\n".join(ap.themes("cursors"))))
    section("sys:icons", lambda: print("\n".join(ap.themes("icons"))))
    section("sys:font", lambda: print("\n".join(ap.fonts(False))))
    section("sys:mono", lambda: print("\n".join(ap.fonts(True))))
    for kind in KINDS:
        section("sys:app:" + kind, apps_list, kind)
    section("terminal", terminals_list)
    section("sys:sink", audio_list, "sinks")
    section("sys:source", audio_list, "sources")
    section("sys:power", power_list)
    section("sys:timezone", time_list)


def main(a):
    if a[:1] == ["--bundle"]:
        bundle()
    elif a[:1] == ["--apps-get"]:
        apps_get()
    elif a[:1] == ["--apps-list"] and len(a) > 1:
        apps_list(a[1])
    elif a[:1] == ["--terminals-list"]:
        terminals_list()
    elif a[:1] == ["--apps-set"] and len(a) > 2:
        apps_set(a[1], a[2])
    elif a[:1] == ["--chooser"] and len(a) > 1:
        chooser_command(a[1])
    elif a[:1] == ["--audio-get"]:
        audio_get()
    elif a[:1] == ["--audio-list"] and len(a) > 1:
        audio_list(a[1])
    elif a[:1] == ["--audio-set"] and len(a) > 1 and a[1].isdigit():
        run("wpctl", "set-default", a[1])
    elif a[:1] == ["--mic-mute"] and len(a) > 1:
        run("wpctl", "set-mute", "@DEFAULT_AUDIO_SOURCE@", "1" if a[1] == "1" else "0")
    elif a[:1] == ["--charge-set"] and len(a) == 2:
        charge_set(a[1])
    elif a[:1] == ["--power-get"]:
        power_get()
    elif a[:1] == ["--power-list"]:
        power_list()
    elif a[:1] == ["--power-set"] and len(a) > 1 and re.fullmatch(r"[\w-]+", a[1]):
        power_set(a[1])
    elif a[:1] == ["--time-get"]:
        time_get()
    elif a[:1] == ["--time-list"]:
        time_list()
    elif a[:1] == ["--time-zone"] and len(a) > 1 and re.fullmatch(r"[A-Za-z0-9_+/-]+", a[1]):
        time_zone(a[1])
    elif a[:1] == ["--time-ntp"] and len(a) > 1 and a[1] in ("0", "1"):
        time_ntp(a[1])
    elif a[:1] == ["--greeter-get"]:
        greeter_get()
    elif a[:1] == ["--greeter-set"] and len(a) > 1 and a[1] in ("0", "1"):
        greeter_set(a[1])
    elif a[:1] == ["--hostname-set"] and len(a) > 1 and len(a[1]) <= 64 and re.fullmatch(r"[A-Za-z0-9]([A-Za-z0-9.-]*[A-Za-z0-9])?", a[1]) and ".." not in a[1] and ".-" not in a[1] and "-." not in a[1]:
        hostname_set(a[1])
    else:
        print(__doc__)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
