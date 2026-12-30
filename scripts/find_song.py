#!/usr/bin/env python3
"""Finds out which song is playing, for the shell's "Find song" card (src/parts/14zg_find_song.inc).

  find_song.py desktop|mic [COVER]      listens to the computer's own sound or to the microphone, for 25 seconds at most

songrec (https://github.com/marin-m/SongRec) makes a fingerprint of what is heard and asks Shazam; the recording itself stays here. Prints, tab separated:
pid N | level 0..100 | song TITLE ARTIST ADDRESS COVER | error TEXT. The cover is saved in the file COVER; the field is empty without one.
"""
import array
import json
import os
import re
import select
import shutil
import signal
import subprocess
import sys
import tempfile
import threading
import time
import urllib.request
import wave

RATE, ASK_AT, END = 16000, (4, 7, 11, 16, 21), 25  # seconds
QUIET = 60  # of 32767: below it there is nothing to recognise


def out(*fields):
    print("\t".join(re.sub(r"\s+", " ", str(f)) for f in fields), flush=True)


def song_of(answer):
    """(title, artist, address, cover) in what Shazam says, None: it does not know the song."""
    track = answer.get("track") or {}
    if not track.get("title"):
        return None
    return track["title"], track.get("subtitle", ""), track.get("url", ""), (track.get("images") or {}).get("coverart", "")


def ask(sound, found):
    """Shazam's answer about a recording, into the list found."""
    with tempfile.NamedTemporaryFile(suffix=".wav") as f:
        with wave.open(f, "wb") as w:
            w.setparams((1, 2, RATE, 0, "NONE", ""))
            w.writeframes(sound)
        f.flush()
        try:
            text = subprocess.run(["songrec", "recognize", "--json", f.name], stdin=subprocess.DEVNULL, capture_output=True, text=True, timeout=12).stdout
            found.append(song_of(json.loads(text)))
        except (OSError, ValueError, subprocess.SubprocessError):
            found.append("no answer")


def save_cover(address, file):
    try:
        if not address.startswith("https://"):
            return ""
        with urllib.request.urlopen(address, timeout=6) as answer, open(file, "wb") as f:
            f.write(answer.read(5_000_000))
        return file
    except OSError:
        return ""


def main(source, cover=""):
    device = "@DEFAULT_SOURCE@" if source == "mic" else "@DEFAULT_MONITOR@"
    if not shutil.which("songrec"):
        return out("error", "songrec is not installed")
    recorder = subprocess.Popen(["parec", "-d", device, "--format=s16le", f"--rate={RATE}", "--channels=1", "--latency-msec=40"], stdin=subprocess.DEVNULL,
                                stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
    signal.signal(signal.SIGTERM, lambda *_: (recorder.kill(), os._exit(0)))  # (the card was closed: the microphone goes off at once)
    out("pid", os.getpid())
    sound, loudest, found, asked, begin = bytearray(), 0, [], 0, time.monotonic()
    try:
        while (now := time.monotonic() - begin) < END:
            if select.select([recorder.stdout], [], [], 0.2)[0]:
                piece = os.read(recorder.stdout.fileno(), 65536)
                if not piece:
                    return out("error", "The sound could not be recorded")
                sound += piece
                peak = max(map(abs, array.array("h", bytes(piece[:len(piece) // 2 * 2]))), default=0)
                loudest = max(loudest, peak)
                out("level", min(100, round(100 * (peak / 32767) ** 0.5)))
            for song in found:
                if song and song != "no answer":
                    return out("song", *song[:3], save_cover(song[3], cover) if cover else "")
            if asked < len(ASK_AT) and now > ASK_AT[asked] and loudest > QUIET:
                asked += 1
                threading.Thread(target=ask, args=(bytes(sound[-12 * RATE * 2:]), found), daemon=True).start()
        if loudest <= QUIET:
            out("error", "It is silent: play something first" if source != "mic" else "The microphone hears nothing")
        elif found and all(song == "no answer" for song in found):
            out("error", "No answer from Shazam. Are you online?")
        else:
            out("error", "Shazam does not know this one")
    finally:
        recorder.kill()


if __name__ == "__main__":
    try:
        main(*sys.argv[1:3])
    except FileNotFoundError:
        out("error", "parec is not installed")
    os._exit(0)  # (without waiting for a question that is still open)
