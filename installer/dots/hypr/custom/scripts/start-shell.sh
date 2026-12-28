#!/bin/sh
# Starts endpc++ at login (custom/endpcpp.lua). Three crashes within 30 s of starting: back to endpc for this session.
# To go back for good, remove the "At login" part of custom/endpcpp.lua.
pp="$HOME/.config/end4pC/build/end4pC"
crashes=0
while [ -x "$pp" ] && [ $crashes -lt 3 ]; do
    t0=$(date +%s)
    "$pp"
    code=$?
    # 0: quit; 143, 137: stopped on purpose (its own restart does that)
    case $code in 0 | 137 | 143) exit 0 ;; esac
    if [ $(($(date +%s) - t0)) -lt 30 ]; then crashes=$((crashes + 1)); else crashes=0; fi
    sleep 1
done
(sleep 5; notify-send "endpc++ did not start" "This session uses endpc.") &
exec qs -c "${qsConfig:-end4-pC}"
