#include "../icontheme.h"
// Files: the file manager of the shell. A window of its own (a separate program, like Player) that is light on purpose: one process, folders read in
// a thread, thumbnails decoded in workers, no toolkit. It looks like the rest of the shell and does the everyday things: browse, search, copy, move,
// rename, trash, convert images / video / audio with one click, make and extract archives.
//   end4pC-fil3s [folder]     without arguments it opens the home folder
//   end4pC-fil3s --pick [--dir] [--save NAME] [--multiple] [--title T] [--filter "*.md;*.txt"] [folder]     the file chooser of other programs: writes the choice to stdout
//   end4pC-fil3s --pick-markdown [folder]     the same, for Markdown files
#include <cairo.h>
#include <fcntl.h>
#include <fnmatch.h>
#include <grp.h>
#include <limits.h>
#include <linux/fs.h>
#include <stdio.h>
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <gio/gio.h>
#include <librsvg/rsvg.h>
#include <pango/pangocairo.h>
#include <poll.h>
#include <pwd.h>
#include <sys/file.h>
#include <sys/inotify.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <sys/xattr.h>
#include <unistd.h>
#include <wayland-client.h>
#include <xkbcommon/xkbcommon-keysyms.h>
#include <xkbcommon/xkbcommon.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <csignal>
#include <cstring>
#include <ctime>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "../clipboard.h"
#include "../elastic.h"
#include "../textsel_pango.h"
#include "../hidpi.h"
#include "../i18n.h"
#include "../shellfont.h"
#include "../uri.h"
#include "cursor-shape-v1-client-protocol.h"
#include "drives.h"
#include "gitmodel.h"
#ifdef FIL3S_TERMINAL
#include "../term/session.h"
#endif
#include "xdg-shell-client-protocol.h"
#include "../gui/winctl.h"

namespace {
using Clock = std::chrono::steady_clock;

#include "../gui/draw.h"
#include "../gui/proc.h"
#include "model.h"
#include "convert.h"
#include "find.h"
#include "network.h"
#include "service.h"

struct Field {
    std::string s;
    size_t cur = 0;
    size_t anchor = std::string::npos;  // the other end of the selection (npos or equal to cur: nothing selected)
    double scroll = 0;
    double textX = 0;                   // where the text starts on screen (set when drawn; a click uses it)
};

constexpr int kDefaultW = 1180, kDefaultH = 720, kMinW = 760, kMinH = 480;
constexpr double kPad = 16, kHeaderH = 56, kSideW = 248, kRadius = 28;

enum Id { None, PreviewClose, PreviewOpen, PreviewPrev, PreviewNext, BtnBack, BtnForward, BtnUp, BtnClose, BtnMinimize, BtnMaximize, BtnSettings, BtnSort, BtnSplit, BtnSidebar, BtnNew, BtnNewTab, TabRow, TabClose, AddressBar, AddressField, AddressHint, BtnGo, BtnCopyPath, Crumb, SideEmpty, ScrollThumb, ScrollTrack, PlaceRow, Item, SearchField, SearchClear, MenuRow, DialogOk, DialogCancel, DialogField, DialogField2, DialogButton, DialogCheck, DialogTab, BtnPause, FilterChip, Expand, TreeItem, TreeArrow, TermArea, TermEdge, Scrim, StatusCancel, PickOpen, DiskSpace, EmptyNewFile, EmptyNewFolder, BtnGit, GitBtn, GitCommit, Empty };
struct Hit { Rect r; int id, arg, pane; };

struct AddressHintQuery {
    std::string text, cwd;
    bool showHidden = false;
    bool operator==(const AddressHintQuery&) const = default;
};
struct AddressHintJob {
    AddressHintQuery query;
    std::vector<fs::path> folders;
    std::atomic<bool> cancelled = false, done = false;
};
struct AddressHints {
    std::optional<AddressHintQuery> query;
    std::shared_ptr<AddressHintJob> job;
    std::shared_ptr<AddressHintJob> retiring;
    std::vector<fs::path> folders;
    Clock::time_point refreshAt{};
    Rect anchor;
    uint64_t version = 0, drawnVersion = 0;
    int selected = -1;
};
enum class IconStyle { Classic, Manila, Tonal, Stack, Squircle, Expressive };  // how folders and files are drawn

// One entry of the right-click menu; an entry with `children` opens a second panel beside it.
enum class Act { Undo, Redo, Properties, PasteInto, PasteLink, SelectMatching, InvertSelection, ShowTarget, SetTypeFilter, SetDateFilter, ToggleGroups, ToggleColumn, TogglePanel, Service, Connect, Disconnect, NewFromTemplate, ReopenTab, DuplicateTab, CloseOtherTabs, CloseTab, AddPlace, RemovePlace, ResetPlaces, EjectDrive, TogglePlacesView, HideAppName, OpenPlace, Open, OpenWith, OtherApplications, RunExecutable, SetView, SetIconSize, SetSort, SortOrder, SetDefaultSort, DefaultSortOrder, FoldersFirst, HiddenLast, CopyToPane, MoveToPane, Cut, Copy, CopyPath, CopyFolderPath, EditLocation, CopyPlacePath, CopyNames, Duplicate, NewWindow, Terminal, Paste, Rename, Trash, Delete, Restore, EmptyTrash, NewTab, NewFolder, NewFile, Convert, Compress, Extract, ExtractHere, SelectAll, Refresh, Hidden, ToggleFavorite, FavoritesFirst, SetIconStyle, SetFolderColor, MenuBack, SaveFolderView, None };
struct MenuItem {
    std::string label;
    const char* icon = "";
    Act act = Act::None;
    int arg = 0;
    bool enabled = true, separator = false;
    std::vector<MenuItem> children;
    std::shared_ptr<GAppInfo> application;
    mutable std::shared_ptr<cairo_surface_t> appIcon;
    mutable int appIconSize = 0;
    std::string target;
    bool checked = false;
    std::optional<Color> swatch;
};
enum class Dlg { None, NewFolder, NewFile, Rename, ConfirmDelete, ConfirmEmptyTrash, SaveAs, NewBranch, Unlock, Clash, StopWork, Properties, RenameMany, SelectMatching, PasteData, Connect, Login };
bool isDeleteConfirmation(Dlg dialog) {
    return dialog == Dlg::ConfirmDelete || dialog == Dlg::ConfirmEmptyTrash;
}

// Files as the file chooser of other programs (--pick): the choice is printed, one path per line, and the exit code is 1 when nothing was chosen.
struct Pick {
    bool on = false, dir = false, save = false, multiple = false;
    std::string title, name;         // the window title; the name suggested when saving
    std::vector<std::string> globs;  // the files that can be chosen (empty: any)
    std::vector<std::string> paths;  // what was chosen
    std::string replace;             // a file that exists and was asked to be replaced: asking again confirms it
};

// What the properties dialog shows. A thread measures while the dialog is open, and it can outlive it.
struct Props {
    std::vector<std::string> paths, shown;  // shown: the values of the rows on screen (a click copies one)
    Entry entry;
    struct stat info{};
    std::string target, owner, group, opens;
    std::atomic<uint64_t> bytes{0}, used{0}, files{0}, folders{0};
    std::atomic<bool> measured{false}, cancel{false};
    std::atomic<int> hashing{-1};
    std::mutex mutex;  // for media and hashes
    std::string media, hashes[3];
};

struct Buffer {
    hidpi::Frame frame;
    wl_buffer* buffer = nullptr;
    bool busy = false;
    void clear() {
        if (buffer) wl_buffer_destroy(buffer);
        hidpi::abandon(frame);
        buffer = nullptr;
        busy = false;
    }
};

constexpr const char* kRecent = "recent:";   // the rows of the sidebar that are not folders
constexpr const char* kConnect = "connect:";
struct GroupRow { int first; std::string title; double y; };  // the first entry of a group, and where its heading is

struct Pane : FolderView {
    std::string cwd;
    std::vector<std::string> back, forward, crumbPaths;
    std::vector<Entry> entries;
    std::vector<int> view;
    std::vector<GroupRow> groups;
    std::set<std::string> expanded;  // the folders that are open inside the list (Details)
    std::shared_ptr<Finder> finder;  // a search in the subfolders or in the files, or the recent files: `entries` is what it found
    std::string finderKey, finderAsked;
    Clock::time_point finderAt{}, finderTaken{};
    bool finderDone = false, deep = false, contents = false;
    int typeFilter = 0, dateFilter = 0;
    bool loading = false, viewDirty = true, keepScroll = false;
    std::string loadError;
    uint64_t generation = 0;
    DirectoryView directoryView;
    Field search, address;
    size_t addressAnchor = 0;
    double addressScroll = 0, addressTextX = 0;
    std::shared_ptr<StatusProbe> statusProbe = std::make_shared<StatusProbe>();
    uint64_t statusSerial = 0;
    bool selectionDirty = true, statusPending = false, sizePending = false, sizePartial = false;
    uint64_t selectionBytes = 0;
    size_t visibleFolders = 0, selectionFolders = 0, selectionFiles = 0;
    std::string selectionName, selectionType;
    fs::space_info space{};
    Clock::time_point spaceAt{};
    std::set<std::string> selected, selectAfter;
    int cursor = -1, anchor = -1;
    Elastic band;
    double scroll = 0, scrollMax = 0;
    Rect card, content, scrollTrack;
    double thumbTop = 0, thumbH = 0;
    bool dragScroll = false;
    double dragScrollOffset = 0;
    int columns = 1, rows = 1;
    double cellW = 0, cellH = 0;
    bool lasso = false;
    double lassoX0 = 0, lassoY0 = 0, lassoX1 = 0, lassoY1 = 0;
    std::set<std::string> lassoBase;
    int lastClickIndex = -1;
    Clock::time_point lastClick{}, reloadAt{};
    int inotifyFd = -1, watch = -1;
    std::shared_ptr<Lister> lister = std::make_shared<Lister>();
    std::set<std::string> waitingThumbs;
    std::map<std::string, Clock::time_point> fadingThumbs;
};

// A tab keeps everything its panes know: folder, history, selection, scroll and view.
struct Tab {
    static inline int lastId = 0;
    int id = ++lastId;  // stays with the tab when it moves in the strip
    Pane panes[2];
    int activePane = 0;
    bool split = false;
};

struct App {
    wl_display* display = nullptr;
    wl_registry* registry = nullptr;
    wl_compositor* compositor = nullptr;
    wl_shm* shm = nullptr;
    wl_seat* seat = nullptr;
    wl_pointer* pointer = nullptr;
    wl_keyboard* keyboard = nullptr;
    xdg_wm_base* wm = nullptr;
    wp_viewporter* viewporter = nullptr;
    wp_fractional_scale_manager_v1* fscaleMgr = nullptr;
    wp_cursor_shape_manager_v1* cursorMgr = nullptr;  // the shape of the pointer is asked of the compositor (an arrow, a hand over buttons, a text cursor over fields)
    wp_cursor_shape_device_v1* cursorDev = nullptr;
    uint32_t enterSerial = 0;
    int cursorShape = -1;
    wl_surface* surface = nullptr;
    xdg_surface* xsurface = nullptr;
    xdg_toplevel* toplevel = nullptr;
    wl_callback* frameCallback = nullptr;
    hidpi::SurfaceScale scale;
    Buffer buffers[3];
    int width = kDefaultW, height = kDefaultH;
    bool configured = false, running = true, dirty = true;
    Pick pick;

    xkb_context* xkbCtx = nullptr;
    xkb_keymap* xkbMap = nullptr;
    xkb_state* xkbState = nullptr;
    int kbRate = 25, kbDelay = 500;
    uint32_t repeatKey = 0;
    Clock::time_point repeatAt;

    double px = 0, py = 0;
    bool inside = false;
    int hoverId = None, hoverArg = 0;
    std::vector<Hit> hits;

    Pane panes[2];
    int activePane = 0, hitPane = -1, hoverPane = -1;
    bool split = false;
    std::vector<Tab> tabs = std::vector<Tab>(1);
    int tab = 0;  // the tab on screen: its state is in panes / activePane / split above, its slot in `tabs` is only a placeholder
    Rect tabStrip;            // where the strip was drawn, and the distance from one tab to the next
    double tabStep = 0;
    FolderView defaultView;
    bool clock24 = true;
    bool placesOpen = true, compactPlaces = false, spaceAsPercent = true, favoritesFirst = true;
    IconStyle iconStyle = IconStyle::Expressive;
    int iconSize = 1;
    AddressHints addressHints;
    bool grouped = false, infoOpen = false, treeOpen = false, termOpen = false, termDrag = false;
    double termH = 250, sideScroll = 0;
    int columns = 0;  // the extra columns of Details, a bit each (kColumns in ui.h)
    FolderCounts counts;
    std::shared_ptr<Connection> connection;  // the one that is being made
    std::vector<Place> connections;
    std::string springDest;                  // files are held over this folder: after a moment it opens
    Clock::time_point springAt{};
    int dndTree = -1;
    std::set<std::string> favorites;  // folders marked as favorites
    std::string terminal = "kitty";
    int focus = 0;
    bool caretOn = true;
    Clock::time_point caretReset = Clock::now();
    std::vector<std::string> clip;   // the files this window copied or cut (src/files/clip.h)
    std::set<std::string> cutPaths;  // the same when they were cut: they are drawn faded
    bool clipCut = false;
    wl_data_source* clipSource = nullptr;
    wl_data_offer* selOffer = nullptr;  // the clipboard of another program
    uint32_t inputSerial = 0;
    bool focused = false;

    std::vector<Undo> undo, redo;  // src/files/actions.h
    ClashQuestion clash;
    std::shared_ptr<Props> props;
    std::vector<std::string> dialogPaths;
    bool dialogCheck[2] = {false, false};
    int dialogTab = 0;
    std::vector<Tab> closedTabs;

    // The preview that Space opens (src/files/preview.h).
    textsel::Clicks fieldClicks;   // the clicks on a one-line field (double: a word, triple: all)
    textsel::Drag fieldDrag;
    int fieldDragging = 0;         // which field the pointer is selecting in: 0 none, 1 search, 2 dialog, 3 address
    bool previewOpen = false, previewLoading = false, previewFailed = false;
    int previewKind = 0;  // 1 picture, 2 video, 3 text, 4 PDF
    int previewIndex = -1;
    std::string previewPath, previewName, previewMeta;
    cairo_surface_t* previewImage = nullptr;
    std::vector<std::string> previewLines;
    double previewScroll = 0;
    uint64_t previewSerial = 0;
    struct PreviewResult { uint64_t serial = 0; cairo_surface_t* surface = nullptr; std::vector<std::string> lines; std::string meta; bool ok = false; };
    std::mutex previewMutex;
    std::vector<PreviewResult> previewDone;

    // Drag and drop (src/files/dnd.h).
    wl_data_device_manager* ddm = nullptr;
    wl_data_device* dd = nullptr;
    uint32_t buttonSerial = 0;
    bool dragPending = false;  // a button is down on an item: moving a little starts a drag
    double dragX0 = 0, dragY0 = 0;
    int collapseOn = -1;       // an item of a selection of several was pressed: if it is not dragged, the selection shrinks to it on release
    wl_data_source* dragSource = nullptr;
    wl_data_source* tabSource = nullptr;  // the drag that carries a tab, until its target answers
    int pressedTab = 0, tabDrag = 0;      // ids: the tab under the button, the tab being dragged
    bool tabAccepted = false;             // a Files window under the pointer takes it
    int dndTabAt = -1, dndReadTabAt = -1; // where a dragged tab would land here
    wl_surface* dragIcon = nullptr;
    std::vector<std::string> dragPaths;
    struct DragTransfer {
        std::string data;
        Clock::time_point retiredAt{};
    };
    std::map<wl_data_source*, DragTransfer> dragTransfers;
    uint32_t dragAction = 0;
    struct OfferInfo { std::set<std::string> mimes; uint32_t actions = 0; };
    std::map<wl_data_offer*, OfferInfo> offers;
    wl_data_offer* dndOffer = nullptr;
    uint32_t dndSerial = 0, dndAction = 0;
    bool dndActive = false, dndOk = false;
    int dndPane = -1, dndItem = -1, dndPlace = -1, dndTab = -1;
    std::string dndDest;
    int dndReadFd = -1;
    std::string dndBuf, dndReadDest;
    uint32_t dndReadAction = 0, dndReadFinishAction = 0;
    wl_data_offer* dndReadOffer = nullptr;
    Clock::time_point dndReadAt{};
    Rect sidebar, treeArea;

    // Menu and dialog.
    bool menuOpen = false;
    double menuX = 0, menuY = 0;
    std::vector<MenuItem> menu;
    int menuOffset = 0;
    int menuNested = -1;                 // the entry opened inside the second panel
    int menuSub = -1;                    // the entry whose panel is open
    int subPending = -2;                 // the entry the pointer rests on while another one's panel is open (-2: none): it takes over after a moment
    Clock::time_point subPendingAt{};
    Rect menuRect, subRect;
    Dlg dialog = Dlg::None;
    Field dialogField, dialogField2;
    std::string dialogTarget;
    std::string toast;
    Clock::time_point toastAt{};

    udisks::Watch volumes;               // the removable drives, mounted or not (src/files/drives.h)
    struct DriveOpen { int pane; std::string folder; bool unlock = false; };
    std::map<std::string, DriveOpen> openingDrives;
    int unlockPane = 0;
    bool unlocking = false;              // the passphrase was sent and the answer has not come yet
    std::vector<Place> places, drives;   // places: the ones the user can edit (add, remove, reorder with a long press)
    // A long press on a place picks it up: it follows the pointer and the others make room; letting go drops it there.
    int pressedPlace = -1;               // the row of the sidebar under the button (-1 none, -2 the press was cancelled)
    Clock::time_point pressAt{};
    double pressX = 0, pressY = 0;
    bool placeDrag = false;
    int dropIndex = 0;
    double placeRowsY0 = 0, placeStep = 46;
    int placeCount = 0;
    Clock::time_point drivesAt{};
    bool animating = false;
    Thumbnailer thumbs;
    Worker worker;
    std::string status;
    Clock::time_point start = Clock::now(), lastTick = Clock::now();
} g;

int g_wakeFd = -1;
void say(const std::string& msg);
void drawRepoDashboard(cairo_t* cr, const Rect& area);
#include "git.h"

Pane& pane() { return g.panes[g.hitPane >= 0 ? g.hitPane : g.activePane]; }
bool dashboardOpen() {
    return !g.pick.on && pane().search.s.empty() && !pane().finder && !pane().typeFilter && !pane().dateFilter && isRepoRoot(pane().cwd) && gitDashboardPreferred(pane().cwd);
}
struct FileIconSize {
    const char* key;
    const char* label;
    const char* icon;
    double grid, details, compact;
};

constexpr FileIconSize kFileIconSizes[] = {
    {"small", "Small", "minimize", 64, 24, 16},
    {"default", "Default", "crop-minimalistic", 96, 36, 22},
    {"large", "Large", "scale", 120, 48, 32},
    {"extra-large", "Extra Large", "full-screen", 144, 64, 44},
};

bool horizontal() { return pane().mode == ViewMode::Compact && !dashboardOpen(); }

#include "ui.h"
#include "sheets.h"
#include "panels.h"
#include "gitui.h"
#include "window.h"
}  // namespace

int main(int argc, char** argv) { return run(argc, argv); }
