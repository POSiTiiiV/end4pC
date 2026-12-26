#!/usr/bin/env python3
"""Translates the text of a screenshot, for the shell's screen translator (src/parts/14ze_translate.inc). A port of end4-pC's.

  screen_translate.py IMAGE LANGUAGE      reads the picture, then deletes it

Google Cloud Vision finds the text and Google Cloud Translation translates it, with the service account key saved in end4-pC's
screen translator (in the keyring). Prints: stage TEXT | box X Y W H BACKGROUND INK TRANSLATION | error TEXT, tab separated.
"""
import base64
import json
import os
import re
import subprocess
import sys
import urllib.error
import urllib.request

BREAKS = {"SPACE": " ", "UNKNOWN": " ", "SURE_SPACE": "\u3000", "EOL_SURE_SPACE": "\n", "LINE_BREAK": "\n", "HYPHEN": "-\n"}
VISION = "https://vision.googleapis.com/v1/images:annotate"
TRANSLATE = "https://translation.googleapis.com/v3/projects/{}:translateText"


def out(*fields):
    print("\t".join(re.sub(r"\s+", " ", str(f)) for f in fields), flush=True)


def language(name):
    """The locale or language of the shell as Google names it: "en_IN.UTF-8" is en, but Chinese and Portuguese keep their region."""
    lang, _, region = re.split(r"[.@]", name)[0].replace("_", "-").partition("-")
    if lang in ("", "C", "POSIX"):
        return "en"
    return f"{lang}-{region}" if lang in ("zh", "pt") and region else lang


def paragraphs(answer):
    """(text, x, y, w, h) of every paragraph Vision is reasonably sure of."""
    found = []
    for page in answer.get("fullTextAnnotation", {}).get("pages", []):
        for block in page.get("blocks", []):
            for para in block.get("paragraphs", []) if block.get("confidence", 0) > 0.5 else []:
                text = "".join(s.get("text", "") + BREAKS.get(s.get("property", {}).get("detectedBreak", {}).get("type"), "")
                               for word in para.get("words", []) for s in word.get("symbols", [])).strip()
                xs, ys = ([v.get(k, 0) for v in para["boundingBox"].get("vertices", [])] or [0] for k in "xy")
                if text and max(xs) > min(xs) and max(ys) > min(ys):
                    found.append((text, max(0, min(xs)), max(0, min(ys)), max(xs) - max(0, min(xs)), max(ys) - max(0, min(ys))))
    return found


def colours(crop):
    """The background (its corners) and the ink (the pixels furthest from it) of a piece of the picture."""
    import numpy as np
    px = crop[:, :, ::-1]
    back = np.median([px[0, 0], px[0, -1], px[-1, 0], px[-1, -1]], axis=0)
    px = px.reshape(-1, 3).astype(float)
    far = np.linalg.norm(px - back, axis=1)
    ink = np.median(px[far >= np.percentile(far, 95)], axis=0)
    return ["#%02x%02x%02x" % tuple(int(c) for c in colour) for colour in (back, ink)]


def account():
    """(token, project) of the service account key in the keyring."""
    import google.auth.transport.requests
    import google.oauth2.service_account
    try:
        stored = subprocess.run(["secret-tool", "lookup", "application", "illogical-impulse"], capture_output=True, text=True, timeout=60).stdout
        key = json.loads(stored)["googleCloud"]["serviceAccountKey"]
        project = key["project_id"]
    except (OSError, ValueError, KeyError, TypeError, subprocess.SubprocessError):
        raise ValueError("Set your Google Cloud service account key") from None
    creds = google.oauth2.service_account.Credentials.from_service_account_info(key, scopes=["https://www.googleapis.com/auth/cloud-platform"])
    creds.refresh(google.auth.transport.requests.Request())
    return creds.token, project


def post(url, body, token, project):
    request = urllib.request.Request(url, json.dumps(body).encode(), {"Authorization": "Bearer " + token, "x-goog-user-project": project,
                                                                     "Content-Type": "application/json"})
    try:
        with urllib.request.urlopen(request, timeout=60) as r:
            return json.load(r)
    except urllib.error.HTTPError as e:
        raise ValueError(json.load(e)["error"]["message"]) from None


def main(image, lang):
    with open(image, "rb") as f:
        data = f.read()
    os.unlink(image)
    import cv2
    import numpy as np
    out("stage", "Getting ready")
    token, project = account()
    out("stage", "Reading image")
    answer = post(VISION, {"requests": [{"image": {"content": base64.b64encode(data).decode()}, "features": [{"type": "DOCUMENT_TEXT_DETECTION"}]}]},
                  token, project)["responses"][0]
    if "error" in answer:
        raise ValueError(answer["error"].get("message", "The image could not be read"))
    found = paragraphs(answer)
    if not found:
        raise ValueError("No text found")
    out("stage", "Translating")
    done = post(TRANSLATE.format(project), {"targetLanguageCode": language(lang), "contents": [p[0] for p in found], "mimeType": "text/plain"}, token, project)
    picture = cv2.imdecode(np.frombuffer(data, np.uint8), cv2.IMREAD_COLOR)
    for (text, x, y, w, h), t in zip(found, done["translations"]):
        crop = picture[y:y + h, x:x + w]
        if t["translatedText"] != text and crop.size:
            out("box", x, y, w, h, *colours(crop), t["translatedText"])


if __name__ == "__main__":
    try:
        main(*sys.argv[1:3])
    except Exception as e:
        out("error", e if isinstance(e, ValueError) and str(e) else "The translation failed: " + type(e).__name__)
