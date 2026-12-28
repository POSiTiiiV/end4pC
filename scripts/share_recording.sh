#!/bin/bash
# share_recording.sh FILE: puts a finished recording in the clipboard as a file, like the latest screenshot, and says so.
# The recording itself, never a copy: record.sh already makes it in a format that phones open.
file=$1
[ -s "$file" ] || exit 1
uri=$(python3 -c 'import pathlib, sys; print(pathlib.Path(sys.argv[1]).absolute().as_uri())' "$file")
text="Saved, but it could not be put in the clipboard"
printf '%s\r\n' "$uri" | wl-copy -t text/uri-list && text="Copied: paste it with Ctrl+V"
notify-send -a end4pC "Recording saved ($(du -h --apparent-size "$file" | cut -f1))" "$text"$'\n'"${file##*/}"
