#!/usr/bin/env bash
# Video wallpapers with mpvpaper.
#   video_wallpaper.sh still FILE     print the path of a still picture of FILE (its first frame, cached); the shell paints it and builds the palette from it
#   video_wallpaper.sh start FILE     play FILE as the wallpaper on every screen and remember it
#   video_wallpaper.sh prepare FILE   the same, but the player waits, without a window, until it is told to load FILE (videoPlay in src/parts/05_icons_tray_quick.inc)
#   video_wallpaper.sh stop           stop the video and forget it (a picture was chosen)
#   video_wallpaper.sh hide           stop the video but remember it (a picture is being previewed; restore brings it back)
#   video_wallpaper.sh restore        play again what was playing (at login or after the shell restarts)
#   video_wallpaper.sh pause|resume   stop / continue the player (the shell does it: fullscreen window, battery, lock screen)
#   video_wallpaper.sh covered        print 1 when every screen has an exclusive fullscreen window (not a maximized one), else 0
# The shell keeps drawing its own wallpaper (the still) underneath; mpvpaper covers it. A transition to a video plays in the shell, up to the still, and
# the waiting player takes over at its end. One from a video starts with the picture the player shows, asked over $sock (videoFrame in src/parts/05_icons_tray_quick.inc).
set -u
state="${XDG_STATE_HOME:-$HOME/.local/state}/end4pC"
cache="${XDG_CACHE_HOME:-$HOME/.cache}/end4pC/video-stills"
remembered="$state/video-wallpaper.txt"
# No sound, loops, the picture fills the screen. load-scripts=no keeps the user's mpv scripts out of it.
sock="${XDG_RUNTIME_DIR:-/tmp}/end4pC-video.sock"
opts="no-audio loop hwdec=auto panscan=1.0 load-scripts=no screenshot-jpeg-quality=97 input-ipc-server=$sock"
# Only the player started here: the YouTube wallpaper (scripts/kpop.py) is an mpvpaper too, with sound, and must never be paused or killed from here.
# Nor one of another desktop of the same user.
ours() {
    local p
    for p in $(pgrep -u "$(id -u)" -f "^mpvpaper .*no-audio loop"); do
        tr '\0' '\n' 2>/dev/null < "/proc/$p/environ" | grep -qxF "XDG_RUNTIME_DIR=${XDG_RUNTIME_DIR:-}" && echo "$p"
    done
}
tell() { local p; p="$(ours)"; [ -z "$p" ] || kill "-$1" $p 2>/dev/null; return 0; }

still() {
    local file key out w h space shape
    file="$(realpath "$1")" || exit 1
    key="$(printf '%s|%s|2' "$file" "$(stat -c '%Y.%s' "$file")" | sha1sum | cut -c1-16)"
    out="$cache/$key.png"
    if [ ! -s "$out" ]; then
        mkdir -p "$cache"
        # The very colours and shape the player shows, or the wallpaper jumps when it takes over: mpv takes a large video without a colour matrix for BT.709.
        IFS=, read -r w h space _ < <(ffprobe -v error -select_streams v:0 -show_entries stream=width,height,color_space -of csv=p=0 "$file")
        shape="scale=w='trunc(iw*if(sar,sar,1)/2)*2':h=ih:flags=accurate_rnd+full_chroma_int+bicubic"
        [ "$space" = unknown ] && { [ "${w:-0}" -ge 1280 ] || [ "${h:-0}" -gt 576 ]; } && shape="$shape:in_color_matrix=bt709"
        ffmpeg -nostdin -loglevel error -y -i "$file" -vf "$shape" -frames:v 1 "$out.tmp.png" && mv "$out.tmp.png" "$out" || { rm -f "$out.tmp.png"; exit 1; }
    fi
    printf '%s\n' "$file" > "$out.src"  # (which video this still belongs to: a preset saved with only the still can find it again)
    printf '%s\n' "$out"
}

stop_player() { tell KILL; }  # (KILL: a stopped player would not hear TERM)

play() {  # FILE [more options]
    command -v mpvpaper >/dev/null 2>&1 || { echo "mpvpaper is not installed" >&2; exit 1; }
    stop_player
    # -f: mpvpaper detaches itself. ALL: every output.
    setsid -f mpvpaper -f -o "$opts${2:+ $2}" ALL "$1" >/dev/null 2>&1
}

# 1 when every screen has an exclusive fullscreen window (Hyprland: 1 is maximized, the wallpaper still shows around it), else 0.
covered() {
    command -v hyprctl >/dev/null 2>&1 && command -v jq >/dev/null 2>&1 || { echo 0; return; }
    local m c
    m="$(hyprctl -j monitors 2>/dev/null)"; c="$(hyprctl -j clients 2>/dev/null)"
    [ -n "$m" ] && [ -n "$c" ] || { echo 0; return; }
    jq -n --argjson m "$m" --argjson c "$c" '($m | map(.activeWorkspace.id)) as $ws | if ($ws | length) > 0 and all($ws[]; . as $w | any($c[]; .mapped and .fullscreen >= 2 and .workspace.id == $w)) then 1 else 0 end'
}

case "${1:-}" in
    still) [ -f "${2:-}" ] || exit 1; still "$2" ;;
    start) [ -f "${2:-}" ] || exit 1; mkdir -p "$state"; realpath "$2" > "$remembered"; play "$(realpath "$2")" ;;
    prepare) [ -f "${2:-}" ] || exit 1; play "$(realpath "$2")" "idle=yes vid=no" ;;
    stop) stop_player; rm -f "$remembered" ;;
    hide) stop_player ;;
    pause) tell STOP ;;
    resume) tell CONT ;;
    covered) covered ;;
    restore) [ -f "$remembered" ] || exit 0; [ -z "$(ours)" ] || exit 0; f="$(cat "$remembered")"; [ -f "$f" ] && play "$f" ;;
    *) echo "usage: video_wallpaper.sh still|start|prepare FILE | stop | hide | restore" >&2; exit 2 ;;
esac
