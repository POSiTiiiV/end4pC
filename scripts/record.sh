#!/bin/bash
# wf-recorder with the encoder of the integrated GPU (AMD, Intel), or the CPU one where there is none or it refuses (tiny regions).
# "Main" profile without B-frames: WhatsApp on Android opens nothing above it.
# The CPU encoder slows the whole computer down while recording. SIGINT to this script ends the recording, as with wf-recorder.
stop=0
trap 'stop=1; kill -INT "$child" 2>/dev/null' INT TERM
record() {
    wf-recorder "$@" &
    child=$!
    while kill -0 "$child" 2>/dev/null; do wait "$child"; code=$?; done
    return "$code"
}
for node in /dev/dri/renderD*; do
    case $(basename "$(readlink "/sys/class/drm/${node##*/}/device/driver")") in
    amdgpu | i915 | xe)
        began=$SECONDS
        # (its own filter gives full-range colours, but the shell asks for the limited range that players expect)
        record -c h264_vaapi -p profile=main -d "$node" -F scale_vaapi=format=nv12:out_range=limited "$@" && exit 0
        [ $stop = 1 ] || [ $((SECONDS - began)) -ge 3 ] && exit "$code"
        break ;;
    esac
done
record -p profile=main -b 0 "$@"
