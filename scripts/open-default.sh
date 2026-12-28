#!/bin/sh
# Opens an app of Settings > System > Default Apps, for the keyboard shortcuts.
#   open-default.sh browser | mail | files | text        opens that app
#   open-default.sh terminal [command...]                opens the terminal, with the command in it
kind=$1; shift
case $kind in
    terminal)
        t=$(sed -n 's/^ *"terminal": *"\([^"]*\)".*/\1/p' "${XDG_DATA_HOME:-$HOME/.local/share}/end4pC/config.json" 2>/dev/null)
        for t in "$t" kitty "$(dirname "$0")/../build/end4pC-t3rminal" foot alacritty konsole xterm; do
            command -v "${t:-none}" >/dev/null || continue
            [ $# -gt 0 ] && exec "$t" -e "$@"
            [ "${t##*/}" = kitty ] && exec "$t" -1  # (one process for all its windows: opens faster)
            exec "$t"
        done ;;
    browser) type=x-scheme-handler/https ;;
    mail) type=x-scheme-handler/mailto ;;
    files) type=inode/directory ;;
    text) type=text/plain ;;
esac
app=$(xdg-mime query default "${type:-none/none}")
[ -n "$app" ] && exec gtk-launch "${app%.desktop}"
exec notify-send -a end4pC "No default app" "Choose one in Settings > System > Default Apps."
