#!/bin/sh
# The previews of the wallpaper picker.
#   thumb.sh PICTURE OUT   one preview (OUT ends in .hero.jpg: the 1280x720 one of the full-screen styles)
#   thumb.sh all LIST      those of LIST (lines "PICTURE<tab>OUT"), one after another with the lowest priority, on the charger only;
#                          it ends when LIST is deleted, and deletes it at the end
make() {
    part="${2%.*}.tmp.${2##*.}"
    hero=$(case "$2" in *.hero.*) echo hero ;; esac)
    mkdir -p "$(dirname "$2")" && case "$1$hero" in
    *.[mM][pP]4hero | *.[wW][eE][bB][mM]hero | *.[mM][kK][vV]hero | *.[mM][oO][vV]hero) ffmpeg -nostdin -loglevel error -y -i "$1" -frames:v 1 -q:v 3 -vf scale=1280:720:force_original_aspect_ratio=increase,crop=1280:720 "$part" ;;
    *.[mM][pP]4 | *.[wW][eE][bB][mM] | *.[mM][kK][vV] | *.[mM][oO][vV]) ffmpeg -nostdin -loglevel error -y -i "$1" -frames:v 1 -vf scale=-2:360 "$part" ;;
    *hero) magick -define jpeg:size=2560x1440 "$1[0]" -thumbnail '1280x720^' -gravity center -extent 1280x720 -quality 88 "$part" ;;
    *) magick -define jpeg:size=1400x1400 "$1[0]" -thumbnail 'x360>' "$part" ;;
    esac && mv "$part" "$2"
}
if [ "$1" = all ]; then
    exec 9> "$2.lock" && flock -n 9 || exit 0
    renice -n 19 $$ > /dev/null; chrt -i -p 0 $$; ionice -c3 -p $$
    while [ -e "$2" ]; do  # (again when a new LIST has come meanwhile: a restarted shell writes one, and its own job ends at the lock)
        cp "$2" "$2.now"
        while IFS="$(printf '\t')" read -r from to; do
            while [ -e "$2" ] && cat /sys/class/power_supply/*/online 2> /dev/null | grep -q . && ! grep -qx 1 /sys/class/power_supply/*/online; do sleep 15; done
            [ -e "$2" ] || break
            [ -e "$to" ] || MAGICK_THREAD_LIMIT=1 make "$from" "$to" 9>&- 2> /dev/null
        done < "$2.now"
        cmp -s "$2" "$2.now" && rm -f "$2"
    done
    rm -f "$2.now"
else
    make "$@"
    echo done
fi
