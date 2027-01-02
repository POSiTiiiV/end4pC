# buildtype debugoptimized (-O2 -g): the plain debug build (-O0) made every redraw several times slower
project('end4pC', ['c', 'cpp'], default_options: ['cpp_std=c++20', 'warning_level=2', 'buildtype=debugoptimized'])

fs = import('fs')
add_project_arguments('-DEND4PC_VERSION="' + fs.read('VERSION').strip() + '"', language: ['c', 'cpp'])  # shown by `end4pC --version`; the label of the installed version
cc = meson.get_compiler('c')
wayland_client = dependency('wayland-client')
pangocairo = dependency('pangocairo')
pangoft2 = dependency('pangoft2')
fontconfig = dependency('fontconfig')  # the shell font is chosen by an alias for "Sans" (src/shellfont.h)
gdkpixbuf = dependency('gdk-pixbuf-2.0')
capture_png = dependency('libpng', version: '>=1.6', required: false)
capture_png_args = capture_png.found() ? ['-DEND4PC_HAVE_CAPTURE_PNG'] : []
rsvg = dependency('librsvg-2.0')
threads = dependency('threads')  # wallpaper decoding for transitions runs in worker threads
udev = dependency('libudev', required: false)
sdbus = dependency('libsystemd')  # sd-bus: the notification service talks D-Bus
pam = cc.find_library('pam')
xkb = dependency('xkbcommon')  # turns key codes into text for the launcher's search box

scanner = find_program('wayland-scanner')
xdg_xml = '/usr/share/wayland-protocols/stable/xdg-shell/xdg-shell.xml'
layer_xml = '/usr/share/wlr-protocols/unstable/wlr-layer-shell-unstable-v1.xml'
if not fs.exists(layer_xml)  # Void ships no wlr-protocols package: the vendored copy (the shell binds v1)
  layer_xml = meson.project_source_root() / 'protocols/wlr-layer-shell-unstable-v1.xml'
endif
cursor_xml = '/usr/share/wayland-protocols/staging/cursor-shape/cursor-shape-v1.xml'
tablet_xml = '/usr/share/wayland-protocols/stable/tablet/tablet-v2.xml'
lock_xml = '/usr/share/wayland-protocols/staging/ext-session-lock/ext-session-lock-v1.xml'  # cursor-shape refers to its types
idle_xml = '/usr/share/wayland-protocols/unstable/idle-inhibit/idle-inhibit-unstable-v1.xml'
ftl_xml = '/usr/share/wayland-protocols/staging/ext-foreign-toplevel-list/ext-foreign-toplevel-list-v1.xml'  # the overview: live windows
capsrc_xml = '/usr/share/wayland-protocols/staging/ext-image-capture-source/ext-image-capture-source-v1.xml'
copycap_xml = '/usr/share/wayland-protocols/staging/ext-image-copy-capture/ext-image-copy-capture-v1.xml'
blur_xml = '/usr/share/wayland-protocols/staging/ext-background-effect/ext-background-effect-v1.xml'  # blur behind translucent shell surfaces (niri)
fscale_xml = '/usr/share/wayland-protocols/staging/fractional-scale/fractional-scale-v1.xml'  # sharp drawing at fractional scales (src/hidpi.h)
viewporter_xml = '/usr/share/wayland-protocols/stable/viewporter/viewporter.xml'

generated = []
foreach xml : [xdg_xml, layer_xml, cursor_xml, tablet_xml, lock_xml, idle_xml, blur_xml, ftl_xml, capsrc_xml, copycap_xml, fscale_xml, viewporter_xml]
  name = fs.stem(xml)
  generated += custom_target(name + '-header',
    input: xml,
    output: name + '-client-protocol.h',
    command: [scanner, 'client-header', '@INPUT@', '@OUTPUT@'])
  generated += custom_target(name + '-code',
    input: xml,
    output: name + '-protocol.c',
    command: [scanner, 'private-code', '@INPUT@', '@OUTPUT@'])
endforeach

wallpaper_egl_deps = [dependency('egl', version: '>=1.5', required: false), dependency('glesv2', required: false),
                      dependency('wayland-egl', required: false)]
wallpaper_egl_sources = []
gamepad3d_sources = []
wallpaper_egl_args = []
if wallpaper_egl_deps[0].found() and wallpaper_egl_deps[1].found() and wallpaper_egl_deps[2].found()
  wallpaper_egl_sources = files('src/wallpaper_egl.cpp')
  wallpaper_egl_args = ['-DEND4PC_HAVE_WALLPAPER_EGL']
  gamepad3d_sources = files('src/gamepad3d.cpp')
  executable('pad-picture', 'tests/padd/pad_picture.cpp', gamepad3d_sources, dependencies: [wallpaper_egl_deps, pangocairo], install: false, build_by_default: false)
  test('wallpaper', executable('wallpaper-test', 'tests/wallpaper/test_effects.cpp', dependencies: wallpaper_egl_deps, install: false))
else
  wallpaper_egl_deps = []
endif

test('pace', executable('pace-test', 'tests/wallpaper/test_pace.cpp', install: false))
test('subject', executable('subject-test', 'tests/wallpaper/test_subject.cpp', install: false))
test('wordsearch', executable('wordsearch-test', 'tests/test_word_search.cpp', install: false))
test('thumb', find_program('python3'), args: ['-I', files('tests/test_thumb.py')], timeout: 90)
test('kinds', executable('kinds-test', 'tests/wallpaper/test_kinds.cpp', install: false))
test('picker', executable('picker-test', 'tests/wallpaper/test_picker.cpp', cpp_args: ['-O1'], install: false))
gio = dependency('gio-2.0')
executable('end4pC', 'src/main.cpp', 'src/notify_dbus.c', 'src/tray_dbus.c', 'src/polkit_dbus.c', generated, wallpaper_egl_sources, gamepad3d_sources,
  cpp_args: wallpaper_egl_args + capture_png_args + (udev.found() ? ['-DEND4PC_HAVE_UDEV'] : []),
  dependencies: [wayland_client, pangocairo, pangoft2, fontconfig, gdkpixbuf, capture_png, rsvg, xkb, sdbus, threads, udev, gio] + wallpaper_egl_deps,
  install: false)

# The gamepad service (installer/gamepad, docs/gamepad.md).
test('padmap', executable('padmap-test', 'tests/padd/test_padmap.cpp', install: false))
if udev.found()
  padd = executable('end4pC-padd', 'src/padd/padd.cpp', dependencies: udev, install: false)
  test('padd', find_program('python3'), args: ['-I', files('tests/padd/test_padd.py'), padd], timeout: 60, is_parallel: false)
endif

executable('end4pC-settings', 'src/settings.cpp', generated, wallpaper_egl_sources,
  cpp_args: wallpaper_egl_args,
  dependencies: [wayland_client, pangocairo, pangoft2, fontconfig, gdkpixbuf, rsvg, xkb] + wallpaper_egl_deps,
  install: false)

text_input_xml = '/usr/share/wayland-protocols/unstable/text-input/text-input-unstable-v3.xml'
text_input = [
  custom_target('text-input-v3-header', input: text_input_xml, output: 'text-input-unstable-v3-client-protocol.h',
    command: [scanner, 'client-header', '@INPUT@', '@OUTPUT@']),
  custom_target('text-input-v3-code', input: text_input_xml, output: 'text-input-unstable-v3-protocol.c',
    command: [scanner, 'private-code', '@INPUT@', '@OUTPUT@']),
]
executable('end4pC-tools', 'src/tools.cpp', generated, text_input,
  dependencies: [wayland_client, pangocairo, pangoft2, fontconfig, gdkpixbuf, rsvg, xkb, threads, gio],
  install: false)

executable('end4pC-lock', 'src/lock.cpp', generated,
  dependencies: [wayland_client, pangocairo, pangoft2, fontconfig, gdkpixbuf, rsvg, xkb, pam, threads, gio],
  install: false)

# Test build: unlocks itself after 16 seconds and disables system power requests. Never installed or bound to a key.
executable('end4pC-lock-debug', 'src/lock.cpp', generated,
  cpp_args: ['-DLOCK_DEBUG=16'],
  dependencies: [wayland_client, pangocairo, pangoft2, fontconfig, gdkpixbuf, rsvg, xkb, pam, threads, gio],
  install: false)

# The greetd login screen (src/greet.cpp): the lock screen's face on layer-shell surfaces of the
# greet-session's host compositor. Authentication goes to greetd, never to PAM directly, so no pam dep.
executable('end4pC-greet', 'src/greet.cpp', generated,
  dependencies: [wayland_client, pangocairo, pangoft2, fontconfig, gdkpixbuf, xkb, threads],
  install: false)

# Where the desktop widgets are placed on screens of many sizes (src/deskplace.h): `meson test -C build`, or tests/desk/run.sh
test('deskplace', executable('deskplace-test', 'tests/desk/test_deskplace.cpp', install: false))

# The Markdown formatting of the Notes editor (src/mdedit.h): `meson test -C build`, or tests/md/run.sh
test('mdedit', executable('mdedit-test', 'tests/md/test_mdedit.cpp', install: false))

# The files of the notes (src/tools/notes_store.inc): a note that two programs change
test('notes_store', executable('notes-store-test', 'tests/notes/test_notes_store.cpp', dependencies: gio, install: false))

# What an entry of the clipboard is (src/clipkind.h) and what was dropped on the shelf (src/uri.h)
test('clipkind', executable('clipkind-test', 'tests/clip/test_clipkind.cpp', install: false))

# The search of the settings (src/settingsearch.h): `meson test -C build settingsearch`
test('settingsearch', executable('settingsearch-test', 'tests/settings/test_settingsearch.cpp', install: false))

# The single-line text selection of the text fields (src/textsel.h): `meson test -C build`, or tests/text/run.sh
test('textsel', executable('textsel-test', 'tests/text/test_textsel.cpp', install: false))
test('whentext', executable('whentext-test', 'tests/text/test_whentext.cpp', install: false))

# The geometry of the display arrangement editor (src/displaymap.h): `meson test -C build`, or tests/display/run.sh
test('displaymap', executable('displaymap-test', 'tests/display/test_displaymap.cpp', install: false))

if capture_png.found()
  test('capture_png', executable('capture-png-test', 'tests/capture/test_capture_png.cpp',
    dependencies: [pangocairo, capture_png], install: false))
endif

# The Freeform board of the Tools window: shapes, concept links, undo and the file form (src/freeform.h): `meson test -C build`, or tests/freeform/run.sh
test('freeform', executable('freeform-test', 'tests/freeform/test_freeform.cpp', install: false))

# The widget grid of the dashboard's Home tab (src/dashgrid.h): `meson test -C build dashgrid`
test('dashgrid', executable('dashgrid-test', 'tests/desk/test_dashgrid.cpp', install: false))

# The per-monitor hot corner rules (src/hotcorners.h): `meson test -C build`, or tests/hotcorners/run.sh
test('hotcorners', executable('hotcorners-test', 'tests/hotcorners/test_hotcorners.cpp', install: false))

# What the graphics card is doing, from sysfs and nvidia-smi (src/gpuinfo.h): `meson test -C build`, or tests/gpu/run.sh
test('gpuinfo', executable('gpuinfo-test', 'tests/gpu/test_gpuinfo.cpp', install: false))

# The programs that use the processor most, from /proc (src/procstat.h): `meson test -C build`, or tests/procstat/run.sh
test('procstat', executable('procstat-test', 'tests/procstat/test_procstat.cpp', install: false))
# The most used apps (src/appusage.h)
test('appusage', executable('appusage-test', 'tests/appusage/test_appusage.cpp', install: false))
# The keys in the launcher's grid of apps (src/launchgrid.h)
test('launchgrid', executable('launchgrid-test', 'tests/launchgrid/test_launchgrid.cpp', install: false))
# The last hour and the laptop's sensors (src/syshistory.h)
test('syshistory', executable('syshistory-test', 'tests/syshistory/test_syshistory.cpp', install: false))

# The order and visibility of the Tools tabs (src/tools_tabs.h): `meson test -C build`, or tests/tools_tabs/run.sh
test('tools_tabs', executable('tools_tabs-test', 'tests/tools_tabs/test_tools_tabs.cpp', install: false))

# The workspaces a bar shows with several screens (src/wsmonitors.h): `meson test -C build`, or tests/wsmonitors/run.sh
test('wsmonitors', executable('wsmonitors-test', 'tests/wsmonitors/test_wsmonitors.cpp', install: false))

lua = find_program('lua5.5', 'lua5.4', 'lua5.3', 'lua5.2', 'lua', required: false)
if lua.found()
  # Lua 5.1 lacks the loadfile environment argument used by the test.
  lua_supports_env = run_command(lua, '-e', 'assert(_VERSION ~= "Lua 5.1")', check: false)
  if lua_supports_env.returncode() == 0
    test('hyprland-launcher', lua, args: files('tests/wsmonitors/test_launcher.lua'), workdir: meson.project_source_root())
  endif
endif

# The display name and the host name (src/identity.h): `meson test -C build`, or tests/identity/run.sh
test('identity', executable('identity-test', 'tests/identity/test_identity.cpp', install: false))

# The remembered power profile per power source (src/power_profile.h)
test('power_profile', executable('power-profile-test', 'tests/power_profile/test_power_profile.cpp', install: false))

# Wind speed in the weather panel (src/weather_units.h)
test('weather_units', executable('weather-units-test', 'tests/weather/test_weather_units.cpp', install: false))

# The login screen's users, sessions, host configs and greetd wire shapes (src/greetdata.h, src/greetproto.h)
test('greetdata', executable('greetdata-test', 'tests/greet/test_greetdata.cpp', install: false, dependencies: threads))

# Headless media integration: real shell code with a temporary fake playerctl.
test('media', executable('media-test', 'tests/media/test_media.cpp',
  'src/notify_dbus.c', 'src/tray_dbus.c', 'src/polkit_dbus.c', generated,
  cpp_args: ['-O0', '-g0'] + capture_png_args,
  dependencies: [wayland_client, pangocairo, pangoft2, fontconfig, gdkpixbuf, capture_png, rsvg, xkb, sdbus, threads],
  install: false))

# The separate programs of the shell are optional (meson_options.txt): `apps` says which ones are built.
apps = get_option('apps')

# Player: the music player. ffmpeg decodes, PipeWire plays, TagLib reads the tags (src/player/). It is built only when the three libraries are there:
# a machine without them gets the rest of the shell (and no Player) instead of a failed build.
pipewire = dependency('libpipewire-0.3', required: false)
avformat = dependency('libavformat', required: false)
avcodec = dependency('libavcodec', required: false)
avutil = dependency('libavutil', required: false)
swresample = dependency('libswresample', required: false)
taglib = dependency('taglib', required: false)
if 'play3r' in apps and pipewire.found() and avformat.found() and avcodec.found() and avutil.found() and swresample.found() and taglib.found()
  player_audio = [pipewire, avformat, avcodec, avutil, swresample, taglib, threads]

  executable('end4pC-play3r', 'src/player/player.cpp', 'src/player/engine.cpp', 'src/player/mpris.cpp', generated,
    dependencies: [wayland_client, pangocairo, pangoft2, fontconfig, gdkpixbuf, rsvg, xkb, sdbus, player_audio],
    install: false)

  # The audio engine of Player without a sound card: `meson test -C build` (it plays a file of ~/Music through a fake output and skips without one)
  test('player_engine', executable('player-engine-test', 'tests/player/test_engine.cpp', 'src/player/engine.cpp', dependencies: player_audio, install: false), timeout: 60)
  # The editing of the queue of Player (moving, removing, favorites): plain C++, no libraries.
  test('player_queue', executable('player-queue-test', 'tests/player/test_queue.cpp', install: false))
  test('player_download', executable('player-download-test', 'tests/player/test_download.cpp', install: false))
elif 'play3r' in apps
  message('Player (the music player) is not built: it needs libpipewire, ffmpeg (libavformat, libavcodec, libswresample) and taglib')
endif

if 'fil3s' in apps
  # Files: the file manager (src/files/). Light on purpose: no libraries beyond the ones every window of the shell already uses.
  # The terminal panel (F4) needs libvterm; without it F4 opens the terminal program.
  files_vterm = dependency('vterm', required: false)
  executable('end4pC-fil3s', 'src/files/fil3s.cpp', generated,
    dependencies: [wayland_client, pangocairo, pangoft2, fontconfig, gdkpixbuf, rsvg, xkb, threads, gio, files_vterm],
    cpp_args: files_vterm.found() ? ['-DFIL3S_TERMINAL'] : [],
    install: false)
  test('files-tabs', executable('files-tabs-test', 'tests/files/test_tabs.cpp', generated,
    dependencies: [wayland_client, pangocairo, pangoft2, fontconfig, gdkpixbuf, rsvg, xkb, threads, gio], install: false), timeout: 30)
  test('files-transfer', executable('files-transfer-test', 'tests/files/test_transfer.cpp', generated,
    dependencies: [wayland_client, pangocairo, pangoft2, fontconfig, gdkpixbuf, rsvg, xkb, threads, gio], install: false), timeout: 60)
  test('files-manager', executable('files-manager-test', 'tests/files/test_manager.cpp', generated,
    dependencies: [wayland_client, pangocairo, pangoft2, fontconfig, gdkpixbuf, rsvg, xkb, threads, gio], install: false), timeout: 60)
  test('files-drives', executable('files-drives-test', 'tests/files/test_drives.cpp', dependencies: [gio, threads], install: false), timeout: 30)
  test('files-git', executable('files-git-test', 'tests/files/test_git.cpp', cpp_args: ['-O1'], install: false), timeout: 30)

  # The file chooser of the system (src/portal_chooser.c): xdg-desktop-portal asks it for the dialogs of other programs and it opens Files in --pick mode.
  executable('end4pC-portal-filechooser', 'src/portal_chooser.c', dependencies: [sdbus], install: false)
endif

if 't3xt' in apps
  # Text: the text editor (src/editor/). Its own libraries are only the ones every window of the shell uses; the highlighter and the document are tested alone.
  executable('end4pC-t3xt', 'src/editor/editor.cpp', generated,
    dependencies: [wayland_client, pangocairo, pangoft2, fontconfig, gdkpixbuf, rsvg, xkb, threads],
    install: false)
  test('editor', executable('editor-test', 'tests/editor/test_editor.cpp', cpp_args: ['-O1'], install: false), timeout: 30)
endif

if 't3rminal' in apps
  # Terminal: the terminal (src/term/). The session (a shell on a pty, understood by libvterm) is tested alone.
  vterm = dependency('vterm', required: false)
  if vterm.found()
    executable('end4pC-t3rminal', 'src/term/terminal.cpp', generated,
      dependencies: [wayland_client, pangocairo, pangoft2, fontconfig, gdkpixbuf, rsvg, xkb, threads, vterm],
      install: false)
    test('term', executable('term-test', 'tests/term/test_term.cpp', dependencies: [vterm], cpp_args: ['-O1'], install: false), timeout: 30)
  else
    warning('libvterm not found: Terminal is left out of the build')
  endif
endif

if 'imag3s' in apps
  # Images: the image viewer with annotations (src/images/). The model of the edits (marks, undo, turn and mirror) is tested alone.
  executable('end4pC-imag3s', 'src/images/images.cpp', generated,
    dependencies: [wayland_client, pangocairo, pangoft2, fontconfig, gdkpixbuf, rsvg, xkb, threads, gio],
    install: false)
  test('images', executable('images-test', 'tests/images/test_images.cpp', cpp_args: ['-O1'], install: false), timeout: 30)
endif

if 'calculat3' in apps
  # Calculator: the calculator (src/calc/). The maths (parser, functions, bases, number format) is in engine.h and is tested alone.
  executable('end4pC-calculat3', 'src/calc/calculat3.cpp', generated,
    dependencies: [wayland_client, pangocairo, pangoft2, fontconfig, gdkpixbuf, rsvg, xkb, threads],
    install: false)
  test('calc', executable('calc-test', 'tests/calc/test_calc.cpp', cpp_args: ['-O1'], install: false), timeout: 30)
endif

if 'diskmanag3r' in apps or 'part3d' in apps
  # Disk Manager: the disk manager (src/disks/). `lsblk` is read in a thread of its own; the reading and the rules of what may be written to are tested alone.
  executable('end4pC-diskmanag3r', 'src/disks/part3d.cpp', generated,
    dependencies: [wayland_client, pangocairo, pangoft2, fontconfig, gdkpixbuf, rsvg, xkb, threads],
    install: false)
  # The program that runs as root to write an image to a drive (started with pkexec by Disk Manager); it checks the drive again by itself.
  executable('end4pC-diskmanag3r-write', 'src/disks/bootwrite.cpp', install: false)
  test('disks', executable('disks-test', 'tests/disks/test_disks.cpp', cpp_args: ['-O1'], install: false), timeout: 30)
endif

# Viewer: the document viewer (src/pdf/). poppler reads and draws the pages in a thread of its own; where the pages go (zoom, turn, fit) is tested alone.
poppler_glib = dependency('poppler-glib', required: false)
if 'view3r' in apps and poppler_glib.found()
  gesture_xml = '/usr/share/wayland-protocols/unstable/pointer-gestures/pointer-gestures-unstable-v1.xml'
  gesture_header = custom_target('pointer-gestures-header', input: gesture_xml,
    output: 'pointer-gestures-unstable-v1-client-protocol.h', command: [scanner, 'client-header', '@INPUT@', '@OUTPUT@'])
  gesture_code = custom_target('pointer-gestures-code', input: gesture_xml,
    output: 'pointer-gestures-unstable-v1-protocol.c', command: [scanner, 'private-code', '@INPUT@', '@OUTPUT@'])
  poppler_core = dependency('poppler', required: false)
  view3r_deps = [wayland_client, pangocairo, pangoft2, fontconfig, gdkpixbuf, rsvg, xkb, threads, poppler_glib]
  view3r_args = []
  # The Splash and catalog headers are optional on distributions that ship only the GLib API.
  if poppler_core.found() and meson.get_compiler('cpp').has_header('SplashOutputDev.h', dependencies: poppler_core)
    view3r_deps += [poppler_core]
    view3r_args += ['-DVIEW3R_HAVE_FORM_APPEARANCES']
  endif
  executable('end4pC-view3r', 'src/pdf/view3r.cpp', generated, gesture_header, gesture_code,
    dependencies: view3r_deps,
    cpp_args: view3r_args,
    install: false)
  test('pdf', executable('pdf-test', 'tests/pdf/test_pdf.cpp', cpp_args: ['-O1'], install: false), timeout: 30)
endif

# Videos: the video player (src/video/). libmpv decodes and renders in software into the shared-memory buffers; the controls are drawn over it.
mpv_lib = dependency('mpv', required: false)
if 'vid3os' in apps and mpv_lib.found()
  executable('end4pC-vid3os', 'src/video/vid3os.cpp', generated,
    dependencies: [wayland_client, pangocairo, pangoft2, fontconfig, gdkpixbuf, rsvg, xkb, threads, mpv_lib],
    install: false)
  test('video', executable('video-test', 'tests/video/test_video.cpp', cpp_args: ['-O1'], install: false), timeout: 30)
endif

if 'softwar3' in apps
  # Software: the software store (src/software/). It asks flatpak, pacman and (when switched on) the AUR helper; the parsers of what they print are tested alone.
  software_jxl = dependency('libjxl', required: false)
  software_args = []
  software_deps = [wayland_client, pangocairo, pangoft2, fontconfig, gdkpixbuf, rsvg, xkb, threads]
  if software_jxl.found()
    software_args += ['-DSOFTWAR3_HAVE_JXL']
    software_deps += [software_jxl]
  endif
  executable('end4pC-softwar3', 'src/software/softwar3.cpp', generated,
    cpp_args: software_args, dependencies: software_deps, install: false)
  test('software', executable('software-test', 'tests/software/test_software.cpp', cpp_args: ['-O1'], install: false), timeout: 30)
endif
