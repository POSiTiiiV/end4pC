#!/usr/bin/env python3
"""Default apps: which file types an app gets when it is chosen for a kind (scripts/system_session.py)."""
import importlib.util
import os
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
spec = importlib.util.spec_from_file_location("system_session", os.path.join(ROOT, "scripts/system_session.py"))
ss = importlib.util.module_from_spec(spec)
spec.loader.exec_module(ss)
ss.mime_database = lambda name: {"types": ["text/x-python", "text/html", "text/csv", "image/png"], "aliases": ["audio/x-m4a audio/mp4"]}[name]

text = ss.types_of("text", ["text/plain"])
assert "text/x-python" in text and "application/json" in text, "a text editor opens code too, listed or not"
assert not {"text/html", "text/csv", "image/png"} & set(text), "web pages and tables keep their own app"

video = ss.types_of("video", ["video/x-flv", "audio/flac"])
assert "video/x-flv" in video and "audio/flac" not in video, "a video player does not take the music"
assert "video/ogg" not in video, "a type the app does not list keeps its app"

assert "audio/mp4" in ss.types_of("music", ["audio/x-m4a"]), "old names count as the name files really get"
archive = ss.types_of("archive", ["application/x-7z-compressed", "application/x-xz-compressed-tar", "application/vnd.debian.binary-package"])
assert archive == ["application/zip", "application/x-7z-compressed", "application/x-xz-compressed-tar"], archive
for kind, (always, key, _) in ss.KINDS.items():
    assert key in always, kind

with tempfile.TemporaryDirectory() as tmp:
    ss.CONFIG, ss.APP_DIRS = tmp, [os.path.join(tmp, "mine"), os.path.join(tmp, "system")]
    os.mkdir(ss.APP_DIRS[1])
    with open(os.path.join(tmp, "mimeapps.list"), "w") as f:
        f.write("[Default Applications]\nx-scheme-handler/file=dolphin.desktop\ntext/plain=micro.desktop\n")
    ss.drop_file_scheme()
    assert open(os.path.join(tmp, "mimeapps.list")).read() == "[Default Applications]\ntext/plain=micro.desktop\n"
    for name, text in {"micro": "[Desktop Entry]\nExec=micro %F\nTerminal=true\n", "kate": "[Desktop Entry]\nExec=kate %U\nTerminal=false\n"}.items():
        with open(os.path.join(ss.APP_DIRS[1], name + ".desktop"), "w") as f:
            f.write(text)
        ss.terminal_entry(name + ".desktop")
    assert os.listdir(ss.APP_DIRS[0]) == ["micro.desktop"], "only apps that need a terminal get a copy"
    mine = open(os.path.join(ss.APP_DIRS[0], "micro.desktop")).read()
    assert "open-default.sh terminal micro %F\nTerminal=false" in mine, mine
print("ok")
