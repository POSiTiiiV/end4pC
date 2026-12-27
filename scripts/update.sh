#!/usr/bin/env bash
# end4pC update: brings the shell (a git checkout of ~/.config/end4pC) to the latest published version and rebuilds it. Only the shell's own
# code and assets change (this folder); the user's settings (~/.config/end4pC-user), the dotfiles and every compositor config are never touched.
#
#   end4pC update              look for a newer version; show what changed and ask before applying it
#   end4pC update --check      only say whether there is one
#   end4pC update -y           apply it without asking
#   end4pC update --rollback   go back to the version and the build that ran before the last update
#   end4pC update --enable-t3rminal  build and register T3rminal without changing other app selections
# It follows the `stable` branch of the checkout's own `origin` (`main` when there is no `stable`); END4PC_BRANCH picks another.
set -euo pipefail

PROJECT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD="$PROJECT/build"
ROLLBACK="$BUILD/.rollback"
BINS=(end4pC end4pC-settings end4pC-tools end4pC-lock end4pC-greet end4pC-play3r end4pC-fil3s end4pC-t3xt end4pC-t3rminal end4pC-imag3s end4pC-calculat3 end4pC-view3r end4pC-part3d end4pC-part3d-write end4pC-diskmanag3r end4pC-diskmanag3r-write end4pC-vid3os end4pC-softwar3)

if [ -t 1 ]; then B=$'\e[1m'; G=$'\e[32m'; R=$'\e[31m'; N=$'\e[0m'; else B= G= R= N=; fi
die() { echo "${R}error:${N} $*" >&2; exit 1; }
say() { echo "${B}==>${N} $*"; }
git() { command git --no-pager -C "$PROJECT" "$@"; }  # (no pager: a machine without less would fail on git log)

CHECK=0 YES=0 BACK=0 ENABLE_TERMINAL=0
for a in "$@"; do
    case "$a" in
        --check) CHECK=1 ;;
        -y|--yes) YES=1 ;;
        --rollback) BACK=1 ;;
        --enable-t3rminal) ENABLE_TERMINAL=1 ;;
        -h|--help) sed -n '2,10p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'; exit 0 ;;
        *) die "unknown option: $a (try --help)" ;;
    esac
done

restore_apps() {
    if [ -f "$ROLLBACK/apps" ]; then
        meson configure "$BUILD" "-Dapps=$(cat "$ROLLBACK/apps")"
    fi
}
restore_bins() { for b in "${BINS[@]}"; do [ -f "$ROLLBACK/$b" ] && install -m755 "$ROLLBACK/$b" "$BUILD/$b"; done; return 0; }
restart_hint() { echo "Restart the shell to load it: SUPER + R, or  end4pC restart"; }
version() { tr -d '[:space:]' < "$PROJECT/VERSION" 2>/dev/null || git rev-parse --short HEAD; }

[ -d "$PROJECT/.git" ] || die "$PROJECT is not a git checkout: install with  git clone <repository> ~/.config/end4pC  and run installer/install.sh"
command -v git >/dev/null || die "git is needed"
command -v ninja >/dev/null || die "ninja is needed (the installer sets it up)"

configured_apps() {
    meson introspect "$BUILD" --buildoptions | python3 -c '
import json, sys
apps = next(option for option in json.load(sys.stdin) if option["name"] == "apps")
print(",".join(apps["value"]))
'
}

if [ "$ENABLE_TERMINAL" = 1 ]; then
    [ "$CHECK" = 0 ] && [ "$BACK" = 0 ] || die "--enable-t3rminal cannot be combined with --check or --rollback"
    [ -f "$PROJECT/assets/end4pC-t3rminal.desktop" ] || die "update the shell first"
    [ -f "$BUILD/meson-info/intro-buildoptions.json" ] || die "run the installer first"
    pkg-config --exists vterm || die "T3rminal needs libvterm (Arch: libvterm; Fedora/Void: libvterm-devel)"
    apps="$(configured_apps)" || die "could not read the current app selection"
    case ",$apps," in
        *,t3rminal,*) terminal_apps="$apps" ;;
        *) terminal_apps="${apps:+$apps,}t3rminal" ;;
    esac
    if ! meson setup --reconfigure "$BUILD" "-Dapps=$terminal_apps" || ! ninja -C "$BUILD" end4pC-t3rminal; then
        if [ "$apps" != "$terminal_apps" ]; then
            meson configure "$BUILD" "-Dapps=$apps" || die "could not restore the original app selection"
        fi
        die "T3rminal could not be built"
    fi
    "$PROJECT/scripts/install-desktop-entries.sh" || die "could not register the application menu entries"
    say "T3rminal is available in your application menu"
    exit 0
fi

terminal_hint() {
    if [ -f "$PROJECT/assets/end4pC-t3rminal.desktop" ] && [ ! -x "$BUILD/end4pC-t3rminal" ]; then
        echo "To add or rebuild T3rminal, run  end4pC update --enable-t3rminal"
    fi
}

if [ "$BACK" = 1 ]; then
    [ -f "$ROLLBACK/commit" ] || die "there is no previous version to go back to"
    git reset --hard "$(cat "$ROLLBACK/commit")" >/dev/null
    restore_apps
    restore_bins
    "$PROJECT/scripts/install-desktop-entries.sh" >/dev/null 2>&1 || true
    say "went back to $(version)"
    restart_hint
    exit 0
fi

git remote get-url origin >/dev/null 2>&1 || die "this checkout has no 'origin' remote to update from"
say "installed: $(version). Looking for news on origin ..."
git fetch --quiet --prune origin || die "could not reach the repository (no network, or it is private)"
BRANCH="${END4PC_BRANCH:-}"
if [ -z "$BRANCH" ]; then
    if git rev-parse --verify --quiet "refs/remotes/origin/stable" >/dev/null; then BRANCH=stable; else BRANCH=main; fi
fi
git rev-parse --verify --quiet "refs/remotes/origin/$BRANCH" >/dev/null || die "origin has no branch '$BRANCH'"
TARGET="origin/$BRANCH"

BEHIND="$(git rev-list --count "HEAD..$TARGET")"
AHEAD="$(git rev-list --count "$TARGET..HEAD")"
if [ "$BEHIND" = 0 ]; then
    [ "$AHEAD" = 0 ] && say "${G}you are up to date${N} ($(version))" || say "nothing newer on $TARGET (this checkout has $AHEAD commit(s) of its own)"
    [ "$CHECK" = 1 ] || terminal_hint
    exit 0
fi
[ "$AHEAD" = 0 ] || die "this checkout has $AHEAD commit(s) that $TARGET does not: update it by hand (git pull --rebase) so they are not lost"
say "${G}$BEHIND new commit(s)${N} on $TARGET:"
git log --max-count=20 --format='  %h %s' "HEAD..$TARGET"  # (not piped into head: with pipefail the SIGPIPE ended the whole script when more than 20 commits were new)
[ "$BEHIND" -le 20 ] || echo "  ... and $((BEHIND - 20)) more"
[ "$CHECK" = 0 ] || exit 0

# Files of the shell edited here (for example binds uncommented in hyprland/end4pC.lua) would be overwritten: they are set aside with
# `git stash` once the update is confirmed, and can be brought back afterwards.
CHANGED="$(git status --porcelain --untracked-files=no)"
if [ -n "$CHANGED" ]; then
    echo "${R}These files of the shell were changed here:${N}"
    echo "$CHANGED" | sed 's/^/  /'
    echo "The update would overwrite them, so it sets them aside first (git stash) and keeps going."
fi
if [ "$YES" = 0 ]; then
    [ -t 0 ] || die "it asks before updating: run it in a terminal, or add -y"
    read -r -p "Update now? Only the shell's code and assets change; your settings and dotfiles stay. [y/N] " ans
    case "$ans" in y|Y|yes|s|S|si) ;; *) echo "nothing changed"; exit 0 ;; esac
fi
STASHED=0
if [ -n "$CHANGED" ]; then
    git stash push --quiet -m "end4pC update $(date +%F-%H%M)" || die "could not set the changed files aside (git stash)"
    STASHED=1
fi

say "keeping the current version and build for --rollback"
PREV="$(git rev-parse HEAD)"
rm -rf "$ROLLBACK"; mkdir -p "$ROLLBACK"
echo "$PREV" > "$ROLLBACK/commit"
for b in "${BINS[@]}"; do [ -f "$BUILD/$b" ] && cp -p "$BUILD/$b" "$ROLLBACK/$b"; done

say "pulling"
git merge --ff-only --quiet "$TARGET" || { [ "$STASHED" = 1 ] && git stash pop --quiet; die "the fast-forward was refused"; }

say "building"
cd "$PROJECT"
if ! { [ -d "$BUILD" ] || meson setup "$BUILD"; } || ! ninja -C "$BUILD"; then
    echo "${R}the build failed:${N} going back to the previous version" >&2
    git reset --hard "$PREV" >/dev/null
    [ "$STASHED" = 1 ] && git stash pop --quiet
    restore_apps
    restore_bins
    exit 1
fi
say "${G}updated to $(version)${N}"
# The programs of the shell that were built (the installer asks which ones you want: meson option `apps`): their entries in the application menu
# (the shell also does this by itself at its next start)
"$PROJECT/scripts/install-desktop-entries.sh" >/dev/null 2>&1 || true
chosen="$(meson introspect "$BUILD" --buildoptions 2>/dev/null | python3 -c 'import json, sys; print(" ".join(next((o["value"] for o in json.load(sys.stdin) if o["name"] == "apps"), [])))' 2>/dev/null || true)"
if [ -x "$BUILD/end4pC-play3r" ]; then
    echo "The programs you chose (Play3r, Fil3s, T3xt...) are in your application menu: look for them in the launcher"
elif [[ "$chosen" == *play3r* ]]; then
    echo "Play3r (the music player) was not built: it needs ffmpeg, taglib and the PipeWire headers (Arch: pacman -S ffmpeg taglib pipewire; Fedora: dnf install ffmpeg-free-devel taglib-devel pipewire-devel), then  end4pC update  or  ninja -C $BUILD"
fi
terminal_hint
if [ "$STASHED" = 1 ]; then
    echo "Your changes to the shell's files were set aside, not lost. To see them:  git -C \"$PROJECT\" stash show -p"
    echo "To bring them back (it may need a hand where the same lines changed):  git -C \"$PROJECT\" stash pop"
fi
restart_hint
