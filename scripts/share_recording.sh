#!/bin/bash
# share_recording.sh FILE: the notification at the end of a recording, with a Share button. Share puts the recording in the
# clipboard as a file. One that is too big for WhatsApp (16 MB) or that phones may not open goes as a small copy in the cache instead
# (H.264 Main without B-frames, up to 720p and 30 pictures a second), so nothing is added next to the recording.
file=$1
[ -s "$file" ] || exit 1
say() { notify-send -a end4pC "$@"; }
# (up to 15 minutes, as with screenshots: the button also works from the notification panel)
[ "$(timeout 900 notify-send -a end4pC -A share=Share -w "Recording saved" "${file##*/}" 2>/dev/null)" = share ] || exit 0

cache="${XDG_CACHE_HOME:-$HOME/.cache}/end4pC/share"
out=$cache/$(basename "${file%.*}").mp4
video=$(ffprobe -v error -select_streams v:0 -show_entries stream=codec_name,profile,has_b_frames -of csv=p=0 "$file")
if [ "$video" = h264,Main,0 ] && [ "$(stat -c %s "$file")" -le 16000000 ]; then
    out=$file
elif [ ! -s "$out" ] || [ "$file" -nt "$out" ]; then
    seconds=$(ffprobe -v error -show_entries format=duration -of csv=p=0 "$file" | cut -d. -f1)
    # WhatsApp takes 16 MB as a video: the rate that stays below it, but never so low that text on the screen cannot be read
    rate=$((15 * 8000 / (${seconds:-0} + 1) - 96))
    rate=$((rate > 3000 ? 3000 : rate < 500 ? 500 : rate))
    mkdir -p "$cache"
    find "$cache" -type f -mtime +0 -delete  # (copies older than a day: they were pasted long ago)
    say "Making a small copy..." "It will be in the clipboard when it is ready."
    # (a hidden unfinished file: a copy that was interrupted is never taken for a finished one)
    part=$cache/.${out##*/}.part
    if ! nice ffmpeg -v error -y -i "$file" -map 0:v:0 -map '0:a:0?' \
        -vf "scale='min(1280,iw)':'min(1280,ih)':force_original_aspect_ratio=decrease:force_divisible_by=2,fps=30" \
        -c:v libx264 -preset veryfast -profile:v main -bf 0 -pix_fmt yuv420p -crf 26 -maxrate "${rate}k" -bufsize "${rate}k" \
        -c:a aac -b:a 96k -ac 2 -movflags +faststart -f mp4 "$part" || ! mv "$part" "$out"; then
        rm -f "$part"
        say "The small copy could not be made" "The recording itself is safe: ${file##*/}"
        exit 1
    fi
fi
uri=$(python3 -c 'import pathlib, sys; print(pathlib.Path(sys.argv[1]).absolute().as_uri())' "$out")
printf '%s\r\n' "$uri" | wl-copy -t text/uri-list
size=$(du -h --apparent-size "$out" | cut -f1)
say "Ready to paste ($size)" "Press Ctrl+V in a chat."
