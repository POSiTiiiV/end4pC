#!/bin/sh
# The previews of the wallpaper picker.
#   thumb.sh PICTURE OUT [hero]   one preview (hero: the 1280x720 one of the full-screen styles)
#   thumb.sh all LIST             those of LIST (lines "PICTURE<tab>OUT"), one after another with the lowest priority, on the charger only;
#                                 it ends when LIST is deleted, and deletes it at the end
make() {
    mkdir -p "$(dirname "$2")" && case "$1$3" in
    *.[mM][pP]4hero | *.[wW][eE][bB][mM]hero | *.[mM][kK][vV]hero | *.[mM][oO][vV]hero) ffmpeg -nostdin -loglevel error -y -i "$1" -frames:v 1 -vf scale=1280:720:force_original_aspect_ratio=increase,crop=1280:720 "$2.tmp.png" ;;
    *.[mM][pP]4 | *.[wW][eE][bB][mM] | *.[mM][kK][vV] | *.[mM][oO][vV]) ffmpeg -nostdin -loglevel error -y -i "$1" -frames:v 1 -vf scale=-2:360 "$2.tmp.png" ;;
    *hero) magick "$1[0]" -thumbnail '1280x720^' -gravity center -extent 1280x720 "$2.tmp.png" ;;
    *) magick -define jpeg:size=1400x1400 "$1[0]" -thumbnail 'x360>' "$2.tmp.png" ;;
    esac && mv "$2.tmp.png" "$2"
}
if [ "$1" = all ]; then
    exec 9> "$2.lock" && flock -n 9 || exit 0
    renice -n 19 $$ > /dev/null; chrt -i -p 0 $$; ionice -c3 -p $$
    while IFS="$(printf '\t')" read -r from to; do
        while [ -e "$2" ] && cat /sys/class/power_supply/*/online 2> /dev/null | grep -q . && ! grep -qx 1 /sys/class/power_supply/*/online; do sleep 15; done
        [ -e "$2" ] || exit 0
        [ -e "$to" ] || MAGICK_THREAD_LIMIT=1 make "$from" "$to" 9>&- 2> /dev/null
    done < "$2"
    rm -f "$2"
else
    make "$@"
    echo done
fi
