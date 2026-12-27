#!/usr/bin/env python3
"""Free, quiet spots for the desktop widgets on a wallpaper, away from people (scripts/widget_places.py runs it; needs OpenCV).
   --layout IMAGE SCREEN_W SCREEN_H JSON   see layout()
   --self-test-layout
The placement code of end4-pC's scripts/images/least_busy_region.py."""
import hashlib
import json
import os
import random

import cv2
import numpy as np


def center_crop(img, target_w, target_h):
    h, w = img.shape[:2]
    if w == target_w and h == target_h:
        return img
    x1 = max(0, (w - target_w) // 2)
    y1 = max(0, (h - target_h) // 2)
    x2 = x1 + target_w
    y2 = y1 + target_h
    return img[y1:y2, x1:x2]

def subject_mask(color):
    """Where the picture's subject is, 0..1, at 320 px wide: people (a face, its hair and the body below it) and,
    weaker, what stands out (spectral residual saliency, e.g. a moon). A person is often calmer than the
    background (skin, a plain top before a bookshelf), so busyness alone would put widgets on them."""
    w = 320
    h = max(1, round(color.shape[0] * w / color.shape[1]))
    small = cv2.resize(color, (w, h), interpolation=cv2.INTER_AREA)
    gray = cv2.cvtColor(small, cv2.COLOR_BGR2GRAY)
    eq = cv2.equalizeHist(gray)
    skin = cv2.inRange(cv2.cvtColor(small, cv2.COLOR_BGR2YCrCb), (0, 133, 77), (255, 173, 127)) > 0
    # black and white or tinted
    mono = skin.mean() < 0.02
    cascade = lambda name: cv2.CascadeClassifier(os.path.join(cv2.data.haarcascades, name))
    front, profile = cascade("haarcascade_frontalface_default.xml"), cascade("haarcascade_profileface.xml")
    faces = []
    # tilted heads too (posed photos)
    for angle in (0, 22, -22, 45, -45):
        rot = cv2.getRotationMatrix2D((w / 2, h / 2), angle, 1)
        img = cv2.warpAffine(eq, rot, (w, h), borderMode=cv2.BORDER_REPLICATE) if angle else eq
        back = cv2.invertAffineTransform(rot)
        for casc, flip in [(front, False)] + ([(profile, False), (profile, True)] if abs(angle) < 30 else []):
            found, votes = casc.detectMultiScale2(cv2.flip(img, 1) if flip else img, 1.15, 2, minSize=(18, 18))
            for (x, y, fw, fh), n in zip(found, votes):
                cx = w - x - fw / 2 if flip else x + fw / 2
                cx, cy = back @ (cx, y + fh / 2, 1)
                q = fw // 4
                middle = skin[max(0, int(cy) - q):int(cy) + q, max(0, int(cx) - q):int(cx) + q]
                # false faces (clouds, foliage, fabric) are rarely skin-coloured in the middle; in a picture with
                # hardly any skin tones, a face must be clearly skin-coloured or one of the surest (tilted ones turn
                # up more false faces)
                skin_ok = middle.size and middle.mean() >= (0.6 if mono else 0.3)
                if skin_ok or (mono and n >= (6 if abs(angle) < 30 else 7)):
                    faces.append((cx, cy, fw))
    mask = np.zeros((h, w), np.float32)
    # the body below a face: shoulders and hair about four face widths wide, down to the bottom; weaker, so the
    # face is avoided first
    for cx, cy, fw in faces:
        cv2.rectangle(mask, (int(cx - 2 * fw), int(cy + fw / 2)), (int(cx + 2 * fw), h), 0.6, -1)
    near = np.zeros((h, w), np.uint8)
    for cx, cy, fw in faces:
        cv2.circle(near, (int(cx), int(cy)), int(3 * fw), 1, -1)
    # arms and hands: skin around a face (posed hands at the cheek, raised arms)
    mask[(near > 0) & skin] = 0.6
    for cx, cy, fw in faces:
        cv2.ellipse(mask, (int(cx), int(cy - fw / 10)), (int(fw * 0.9), int(fw * 1.1)), 0, 0, 360, 1.0, -1)
    ok, sal = cv2.saliency.StaticSaliencySpectralResidual_create().computeSaliency(gray)
    if ok:
        sal = cv2.GaussianBlur(sal.astype(np.float32), (0, 0), 4)
        # only the spots that stand out most, as a light cost: busyness already covers the rest
        mask = np.maximum(mask, 0.25 * np.clip(2 * sal / max(float(sal.max()), 1e-6) - 1, 0, 1))
    return cv2.GaussianBlur(mask, (0, 0), 3)


CLOCK_EDGE = 96     # px the clock keeps from every screen edge (below the bar)
CLOCK_CORNER = 200  # and it is not this close to a side and the top/bottom at once
LAYOUT_CACHE = os.path.join(os.environ.get("XDG_CACHE_HOME") or os.path.expanduser("~/.cache"), "end4pC", "layout")
LAYOUT_CACHE_KEEP = 40  # entries (~3 MB each): the next random picks and recent wallpapers


def _cache_base(image_path, screen_width, screen_height):
    st = os.stat(image_path)
    key = f"{image_path}|{st.st_mtime_ns}|{st.st_size}|{screen_width}x{screen_height}"
    return os.path.join(LAYOUT_CACHE, hashlib.sha1(key.encode()).hexdigest()[:24])


def screen_image(image_path, screen_width, screen_height, warm=False):
    """The wallpaper as the screen shows it (cover-scaled, centre-cropped) and its subject_mask(): the slow
    part of a layout (~0.1 s each for a 4K file). From the cache when --warm prepared it; warm=True fills it."""
    base = _cache_base(image_path, screen_width, screen_height) if os.path.exists(image_path) else None
    if base and not warm and os.path.exists(base + ".npy"):
        color, subject = cv2.imread(base + ".png", cv2.IMREAD_COLOR), np.load(base + ".npy")
        if color is not None and color.shape[:2] == (screen_height, screen_width):
            return color, subject
    color = cv2.imread(image_path, cv2.IMREAD_COLOR)
    if color is None:
        raise FileNotFoundError(f"Image not found: {image_path}")
    oh, ow = color.shape[:2]
    scale = max(screen_width / ow, screen_height / oh)
    size = (int(ow * scale), int(oh * scale))
    color = center_crop(cv2.resize(color, size, interpolation=cv2.INTER_AREA), screen_width, screen_height)
    subject = subject_mask(color)
    if warm and base:
        os.makedirs(LAYOUT_CACHE, exist_ok=True)
        tmp = f"{base}.{os.getpid()}"
        cv2.imwrite(tmp + ".png", color)
        np.save(tmp + ".npy", subject)
        os.replace(tmp + ".png", base + ".png")
        os.replace(tmp + ".npy", base + ".npy")   # last: its presence means the entry is complete
        entries = sorted((e for e in os.scandir(LAYOUT_CACHE) if e.name.endswith(".npy")), key=lambda e: e.stat().st_mtime)
        for e in entries[:-LAYOUT_CACHE_KEEP]:
            for ext in (".npy", ".png"):
                try:
                    os.remove(e.path[:-4] + ext)
                except OSError:
                    pass
    return color, subject


def layout(image_path, screen_width, screen_height, widgets, avoid, gap=24, paddings=(200, 40, 0), stride=12,
           seed=None, tolerance=0.05, margin=48, reserved=None):
    """Places several widgets on one wallpaper without overlap, in least (or most) busy free spots.
    widgets: [{"w","h","busiest"}], with "sizes": [[w, h], ...] to also pick one of those looks, "x","y" to keep
    that spot (only its colour is measured), "alone" to give it a spot of its own (the clock), "optional" if it
    may be left out; avoid: [[x, y, w, h]] taken already (draggable widgets); reserved: {"top", "bottom", "left",
    "right"} strips along the screen edges kept clear (the bar), `margin` counting from them.
    Spots on the subject (people, see subject_mask()) cost extra, quiet or busy ones alike.
    The others are laid out together as one tidy group, the way the community presets
    (github.com/pctrade/end4-pCpresets) do it, instead of scattered over the screen (see compose()). A random one
    of the groups and spots about as quiet as the best one is taken, bigger looks more likely, so placing again
    gives another good arrangement. "alone" widgets (presets keep the clock apart, as the hero) and those no group
    fits get their own spot afterwards: a random one about as quiet as the best. An "optional" widget is left out
    when the group would not stay about as quiet with it.
    Returns, in input order, {"center_x", "center_y", "dominant_color"}, plus "look" (index into "sizes"), or
    {"drop": true} for an optional widget left out."""
    rng = random.Random(seed)
    color, subject = screen_image(image_path, screen_width, screen_height)
    subject = cv2.resize(subject, (color.shape[1], color.shape[0]))
    # the bar's strip is off limits: lay out in the rest of the screen as if it were all of it
    top, bottom, left, right = (max(0, int((reserved or {}).get(k, 0))) for k in ("top", "bottom", "left", "right"))
    color = color[top:color.shape[0] - bottom, left:color.shape[1] - right]
    subject = subject[top:subject.shape[0] - bottom, left:subject.shape[1] - right]
    arr = cv2.cvtColor(color, cv2.COLOR_BGR2GRAY).astype(np.float64)
    H, W = arr.shape
    ii = cv2.integral(arr, sdepth=cv2.CV_64F)
    ii2 = cv2.integral(arr ** 2, sdepth=cv2.CV_64F)
    si = cv2.integral(subject, sdepth=cv2.CV_64F)
    taken = [[int(x) - left, int(y) - top, int(w), int(h)] for x, y, w, h in avoid]
    # "about as quiet as the best": within this share of the whole picture's busyness
    slack = tolerance * max(float(arr.var()), 1.0)
    # covering the subject costs more than the busiest background: a widget over 10% of a face scores as if
    # it were on a stretch as busy as the whole picture
    subject_cost = 10 * max(float(arr.var()), 1.0)
    # a group covers more of the picture, so it gets more room: bigger looks and more layouts qualify
    group_slack = 2 * slack
    sizes = [[(max(1, min(int(sw), W)), max(1, min(int(sh), H))) for sw, sh in wd.get("sizes") or [(wd["w"], wd["h"])]]
             for wd in widgets]

    def mean(t, X, Y, w, h):
        return (t[Y + h, X + w] - t[Y, X + w] - t[Y + h, X] + t[Y, X]) / (w * h)

    def busyness(X, Y, w, h):
        return mean(ii2, X, Y, w, h) - mean(ii, X, Y, w, h) ** 2

    def on_subject(X, Y, w, h):
        return subject_cost * mean(si, X, Y, w, h)

    def free(X, Y, w, h):
        ok = np.ones(len(X), bool)
        for ax, ay, aw, ah in taken:
            ok &= (X + w + gap <= ax) | (ax + aw + gap <= X) | (Y + h + gap <= ay) | (ay + ah + gap <= Y)
        return ok

    def spots(w, h, busiest, pad, use_taken, corner=0):
        """Every free grid spot as (score, xs, ys) arrays; lower score = better. corner: not within this of
        a side and the top/bottom at once."""
        Y, X = (a.ravel() for a in np.meshgrid(np.arange(pad, H - h - pad + 1, stride),
                                                np.arange(pad, W - w - pad + 1, stride), indexing="ij"))
        var = busyness(X, Y, w, h)
        ok = free(X, Y, w, h) if use_taken else np.ones(len(X), bool)
        if corner:
            ok &= (np.minimum(X, W - w - X) >= corner) | (np.minimum(Y, H - h - Y) >= corner)
        return ((-var if busiest else var) + on_subject(X, Y, w, h))[ok], X[ok], Y[ok]

    def stack(dims, m, limit):
        """Offsets of rects `dims` stacked along axis m (1: down a column, 0: along a row) `gap` apart, another
        line beside the last when `limit` is reached; plus the group's size."""
        offs, pos, line, thick = [], 0, 0, 0
        for d in dims:
            if pos and pos + d[m] > limit:
                pos, line, thick = 0, line + thick + gap, 0
            o = [0, 0]
            o[m], o[1 - m] = pos, line
            offs.append(o)
            pos, thick = pos + d[m] + gap, max(thick, d[1 - m])
        return offs, [max(o[k] + d[k] for o, d in zip(offs, dims)) for k in (0, 1)]

    def compose(members):
        """The ways to lay `members` (widget indices) out as one group, as seen in the presets:
        - a column on the left/right edge or on a third line (Frosty, InkGirl, Rosepine, Lucy, Rails, Haimiya),
          more columns side by side when it's too tall (Vince, kurisu, Everforest),
        - two columns, one on each edge, balancing each other (Outline, Endfield, The_1975, Grass, Rosepine),
        - a row along the top/bottom edge or a third line (Leafs, Tokyo_Night, Mountain, Puppy_Duo, Catppuccin).
        A column takes each widget's widest look up to one width (a row: tallest up to one height), so the cards
        line up; wider (taller) ones first, aligned on the screen-edge side, `gap` apart, `margin` from the screen
        edges. Yields (rects [(dx, dy, w, h)] in `members` order, looks, xs, ys): the group's top-left spots,
        sliding along its line."""
        span = (W, H)
        for m in (1, 0):
            c = 1 - m
            for target in sorted({s[c] for i in members for s in sizes[i]}):
                fit = {i: [k for k, s in enumerate(sizes[i]) if s[c] <= target] for i in members}
                looks = {i: max(fit[i], key=lambda k: (sizes[i][k][c], sizes[i][k][0] * sizes[i][k][1])) if fit[i]
                         else min(range(len(sizes[i])), key=lambda k: sizes[i][k][c]) for i in members}
                order = sorted(members, key=lambda i: (-sizes[i][looks[i]][c], -sizes[i][looks[i]][m], rng.random()))
                dims = [sizes[i][looks[i]] for i in order]
                limit = span[m] - 2 * margin
                offs, g = stack(dims, m, limit)
                if max(d[m] for d in dims) > limit or g[c] > span[c] - 2 * margin:
                    continue
                along = np.arange(margin, span[m] - margin - g[m] + 1, stride)
                for at in (0, 1 / 3, 2 / 3, 1):
                    # the far side (right, bottom) aligns on its edge, extra lines growing inward
                    rects = {}
                    for i, o, d in zip(order, offs, dims):
                        r = list(o)
                        if at > 0.5:
                            r[c] = g[c] - o[c] - d[c]
                        rects[i] = (r[0], r[1], d[0], d[1])
                    cross = margin + at * (span[c] - 2 * margin - g[c]) if at in (0, 1) else span[c] * at - g[c] / 2
                    cross = np.full(len(along), int(max(margin, min(cross, span[c] - margin - g[c]))))
                    yield [rects[i] for i in members], looks, *((cross, along) if m == 1 else (along, cross))
                # lone or small cards on each side look scattered: two a side at least, of cards two grid units
                # wide (276) or more, alternating so both sides are alike
                if m == 1 and len(members) >= 4 and target >= 276:
                    cols, heights = ([], []), [0, 0]
                    for n, (i, d) in enumerate(zip(order, dims)):
                        cols[n % 2].append((i, d))
                        heights[n % 2] += d[1] + gap
                    gw = W - 2 * margin
                    if max(heights) - gap > limit or sum(max(d[0] for _, d in col) for col in cols) + gap > gw:
                        continue
                    gh = max(heights) - gap
                    rects = {}
                    for k, col in enumerate(cols):
                        y = (gh - (heights[k] - gap)) // 2
                        for i, d in col:
                            rects[i] = (gw - d[0] if k else 0, y, d[0], d[1])
                            y += d[1] + gap
                    along = np.arange(margin, H - margin - gh + 1, stride)
                    yield [rects[i] for i in members], looks, np.full(len(along), margin), along

    def candidates(members, busiest):
        """compose(members) with each group's free spots scored by its worst card, so none sits on the subject
        (or, busiest, off it): (best, area, rects, looks, scores, xs, ys)."""
        out = []
        for rects, looks, X, Y in compose(members):
            area = sum(w * h for _, _, w, h in rects)
            var = np.array([busyness(X + dx, Y + dy, w, h) for dx, dy, w, h in rects])
            ok = np.logical_and.reduce([free(X + dx, Y + dy, w, h) for dx, dy, w, h in rects])
            if ok.any():
                cover = np.max([on_subject(X + dx, Y + dy, w, h) for dx, dy, w, h in rects], axis=0)
                score = ((-var.min(axis=0) if busiest else var.max(axis=0)) + cover)[ok]
                out.append((score.min(), area, rects, looks, score, X[ok], Y[ok]))
        return out

    out = [None] * len(widgets)

    def put(i, x, y, look=0):
        w, h = sizes[i][look]
        taken.append([x, y, w, h])
        b, g, r = (int(v) for v in color[y:y + h, x:x + w].reshape(-1, 3).mean(axis=0))
        out[i] = {"center_x": left + x + w // 2, "center_y": top + y + h // 2, "dominant_color": f"#{r:02x}{g:02x}{b:02x}"}
        if "sizes" in widgets[i]:
            out[i]["look"] = look

    # kept spots first, so the others are placed around them
    for i, wd in enumerate(widgets):
        if "x" in wd:
            w, h = sizes[i][0]
            put(i, max(0, min(int(wd["x"]) - left, W - w)), max(0, min(int(wd["y"]) - top, H - h)))
    for busiest in (False, True):
        members = [i for i, wd in enumerate(widgets) if "x" not in wd and not wd.get("alone") and bool(wd.get("busiest")) == busiest]
        optional = [i for i in members if widgets[i].get("optional")]
        rng.shuffle(optional)
        members = [i for i in members if i not in optional] + optional
        n = max(1, len(members) - len(optional))
        if not members or not (cands := candidates(members[:n], busiest)):
            continue
        # as many of the optional ones as keep the group about as quiet as without them
        base = min(c[0] for c in cands)
        for more in range(len(members), n, -1):
            if (c := candidates(members[:more], busiest)) and min(x[0] for x in c) <= base + group_slack:
                n, cands = more, c
                break
        for i in members[n:]:
            out[i] = {"drop": True}
        best = min(c[0] for c in cands)
        good = [c for c in cands if c[0] <= best + group_slack]
        # bigger looks more likely: a size first (by area squared), then any good layout of that size
        areas = sorted({c[1] for c in good})
        area = rng.choices(areas, weights=[a ** 2 for a in areas])[0]
        _, _, rects, looks, score, xs, ys = rng.choice([c for c in good if c[1] == area])
        j = rng.choice(np.flatnonzero(score <= best + group_slack))
        for i, (dx, dy, _, _) in zip(members[:n], rects):
            put(i, int(xs[j]) + dx, int(ys[j]) + dy, looks[i])
    # the rest on their own, biggest first
    for i in sorted((i for i in range(len(widgets)) if out[i] is None), key=lambda i: -widgets[i]["w"] * widgets[i]["h"]):
        # roomy margins first; tighter ones if that is where the quiet is or the screen is getting full
        alone = bool(widgets[i].get("alone"))

        def levels(tries):
            out = [[f for f in ((k, *spots(w, h, bool(widgets[i].get("busiest")), pad, use_taken, corner))
                                for k, (w, h) in enumerate(sizes[i])) if len(f[1])]
                   for pad, use_taken, corner in tries]
            return [found for found in out if found]

        def lowest(found):
            return min(f[1].min() for f in found)

        def covers(f):  # how much of the subject its best spot takes, 0..1
            j = f[1].argmin()
            return mean(si, f[2][j], f[3][j], *sizes[i][f[0]])

        # the clock ("alone") never hugs an edge or sits in a corner, unless it would cover the subject or nothing else fits
        fits = levels([(paddings[0], True, CLOCK_CORNER), (CLOCK_EDGE, True, CLOCK_CORNER)] if alone else [(pad, True, 0) for pad in paddings])
        if alone and (not fits or covers(min((f for found in fits for f in found), key=lambda f: f[1].min())) > 0.3):  # (a person counts 0.6 to 1, what only stands out up to 0.25)
            fits += levels([(margin, True, 0)])
        # on top of another widget only when there is no free spot at all
        fits = fits or levels([(0, True, 0)]) or levels([(CLOCK_EDGE, False, CLOCK_CORNER)] if alone else []) or levels([(0, False, 0)])
        best = min(map(lowest, fits))
        found = next(found for found in fits if lowest(found) <= best + slack)
        best = lowest(found)
        look, score, xs, ys = rng.choice([f for f in found if f[1].min() <= best + slack])
        j = rng.choice(np.flatnonzero(score <= best + slack))
        put(i, int(xs[j]), int(ys[j]), look)
    return out


def _layout_self_test():
    import tempfile
    def apart(a, b):
        return a[0] + a[2] <= b[0] or b[0] + b[2] <= a[0] or a[1] + a[3] <= b[1] or b[1] + b[3] <= a[1]
    img = np.full((1080, 1920, 3), 128, np.uint8)
    img[:, :960] = np.random.default_rng(0).integers(0, 255, (1080, 960, 3), dtype=np.uint8)  # busy left half
    path = os.path.join(tempfile.mkdtemp(), "t.png")
    cv2.imwrite(path, img)
    for seed in range(5):
        res = layout(path, 1920, 1080, [{"w": 300, "h": 300}, {"w": 300, "h": 200}, {"w": 400, "h": 150, "busiest": True}], [[1500, 300, 100, 100]], seed=seed)
        rects = [(r["center_x"] - w // 2, r["center_y"] - h // 2, w, h) for r, (w, h) in zip(res, [(300, 300), (300, 200), (400, 150)])]
        for i, a in enumerate(rects):
            for b in rects[i + 1:] + [(1500, 300, 100, 100)]:
                assert apart(a, b), (a, b)
        assert rects[0][0] >= 936 and rects[1][0] >= 936, rects   # quiet widgets on the plain half
        assert rects[2][0] + rects[2][2] <= 960, rects            # busiest one on the noisy half
    # placing again gives other spots, still on the plain half (a sliver over the edge is about as quiet)
    spots = {(r["center_x"], r["center_y"]) for seed in range(10) for r in layout(path, 1920, 1080, [{"w": 300, "h": 300}], [], seed=seed)}
    assert len(spots) >= 5 and all(cx - 150 >= 936 for cx, _ in spots), spots
    kept = layout(path, 1920, 1080, [{"w": 300, "h": 300}, {"w": 200, "h": 200, "x": 1600, "y": 50}], [])
    assert (kept[1]["center_x"], kept[1]["center_y"]) == (1700, 150), kept   # a kept spot stays put
    assert apart((kept[0]["center_x"] - 150, kept[0]["center_y"] - 150, 300, 300), (1600, 50, 200, 200)), kept
    # a look is picked among those that fit the quiet part: a 600x600 calm square in a busy picture
    img = np.random.default_rng(1).integers(0, 255, (1080, 1920, 3), dtype=np.uint8)
    img[240:840, 1100:1700] = 128
    cv2.imwrite(path, img)
    sizes = [[200, 200], [300, 300], [800, 800]]
    looks = []
    for seed in range(10):
        r = layout(path, 1920, 1080, [{"w": 300, "h": 300, "sizes": sizes}], [], seed=seed)[0]
        w, h = sizes[r["look"]]
        x, y = r["center_x"] - w // 2, r["center_y"] - h // 2
        assert 1090 <= x and x + w <= 1710 and 230 <= y and y + h <= 850, (r, x, y)
        looks.append(r["look"])
    # never the one that doesn't fit; the bigger of the others mostly, the small one sometimes
    assert 2 not in looks and looks.count(1) > looks.count(0) > 0, looks
    # several widgets make one tidy group on the plain half: aligned, `gap` apart, away from the edges, mostly big
    img = np.full((1080, 1920, 3), 128, np.uint8)
    img[:, :960] = np.random.default_rng(0).integers(0, 255, (1080, 960, 3), dtype=np.uint8)
    cv2.imwrite(path, img)
    cards = [[132, 120], [276, 120], [420, 120], [276, 252], [420, 252]]
    widgets = [{"w": 132, "h": 120, "sizes": cards} for _ in range(3)] + [
        {"w": 420, "h": 120, "sizes": [[420, 120], [132, 384]]}, {"w": 240, "h": 240, "alone": True}]
    arrangements, share = set(), []
    for seed in range(10):
        res = layout(path, 1920, 1080, widgets, [], seed=seed)
        rects = [(r["center_x"] - w // 2, r["center_y"] - h // 2, w, h)
                 for r, (w, h) in zip(res, [wd["sizes"][r.get("look", 0)] if "sizes" in wd else (wd["w"], wd["h"]) for wd, r in zip(widgets, res)])]
        arrangements.add(tuple(rects))
        for i, a in enumerate(rects):
            assert a[0] >= 936, rects
            for b in rects[i + 1:]:
                assert apart(a, b), (a, b)
        group = rects[:4]
        for i, (x, y, w, h) in enumerate(group):
            assert x >= 48 and y >= 48 and x + w <= 1872 and y + h <= 1032, group
            others = group[:i] + group[i + 1:]
            assert any(x == o[0] or x + w == o[0] + o[2] or y == o[1] or y + h == o[1] + o[3] for o in others), group
            assert any(o[1] - y - h == 24 or y - o[1] - o[3] == 24 or o[0] - x - w == 24 or x - o[0] - o[2] == 24 for o in others), group
        share.append(sum(w * h for *_, w, h in group[:3]) / (3 * 420 * 252))
    assert len(arrangements) >= 3, arrangements
    assert sum(share) / len(share) >= 0.5, share   # not mostly the smallest looks
    # the bar's strip stays clear, `margin` below it for the group
    for seed in range(5):
        res = layout(path, 1920, 1080, widgets, [], seed=seed, reserved={"top": 45})
        for r, wd in zip(res, widgets):
            h = wd["sizes"][r.get("look", 0)][1] if "sizes" in wd else wd["h"]
            assert r["center_y"] - h // 2 >= (45 + CLOCK_EDGE if wd.get("alone") else 45 + 48), res
    # the clock stays off the edges and out of the corners, even when the only quiet patch is a corner
    corner_img = np.random.default_rng(1).integers(0, 255, (1080, 1920, 3), dtype=np.uint8)
    corner_img[:320, :320] = 128
    corner_path = os.path.join(tempfile.mkdtemp(), "c.png")
    cv2.imwrite(corner_path, corner_img)
    for seed in range(5):
        r = layout(corner_path, 1920, 1080, [{"w": 240, "h": 240, "alone": True}], [], seed=seed)[0]
        x, y = r["center_x"] - 120, r["center_y"] - 120
        assert min(x, y, 1920 - 240 - x, 1080 - 240 - y) >= CLOCK_EDGE, r
        assert min(x, 1920 - 240 - x) >= CLOCK_CORNER or min(y, 1080 - 240 - y) >= CLOCK_CORNER, r
    # the clock never goes on top of another widget while there is a free spot, not even when only that one's place is quiet
    pocket = np.random.default_rng(3).integers(0, 255, (1080, 1920, 3), dtype=np.uint8)
    pocket[300:760, 1200:1660] = 128
    pocket_path = os.path.join(tempfile.mkdtemp(), "p.png")
    cv2.imwrite(pocket_path, pocket)
    for seed in range(5):
        res = layout(pocket_path, 1920, 1080, [{"w": 400, "h": 400}, {"w": 240, "h": 240, "alone": True}], [], seed=seed)
        a, b = ((r["center_x"] - w // 2, r["center_y"] - w // 2, w, w) for r, w in zip(res, (400, 240)))
        assert apart(a, b), (a, b)
    # the subject is avoided even when it is calmer than the rest: here a "person" on the plain half
    global subject_mask
    real = subject_mask
    subject_mask = lambda color: np.pad(np.ones((180, 160), np.float32), ((0, 0), (160, 0)))
    try:
        for seed in range(5):
            for r in layout(path, 1920, 1080, [{"w": 300, "h": 300}, {"w": 300, "h": 200}], [], seed=seed):
                assert r["center_x"] + 150 <= 1000, r
    finally:
        subject_mask = real
    # optional widgets are left out when they'd go on the busy part: a calm pocket for two cards on the right
    img = np.random.default_rng(2).integers(0, 255, (1080, 1920, 3), dtype=np.uint8)
    img[300:860, 1430:1890] = 128
    cv2.imwrite(path, img)
    widgets = [{"w": 420, "h": 252}] + [{"w": 420, "h": 252, "optional": True} for _ in range(3)]
    for seed in range(5):
        res = layout(path, 1920, 1080, widgets, [], seed=seed)
        kept = [r for r in res if not r.get("drop")]
        assert not res[0].get("drop") and len(kept) == 2, res
        for r in kept:
            assert 1406 <= r["center_x"] - 210 and r["center_x"] + 210 <= 1914 and 276 <= r["center_y"] - 126 and r["center_y"] + 126 <= 884, res
    # a warmed cache gives the same layout as reading the image
    global LAYOUT_CACHE
    real_cache, LAYOUT_CACHE = LAYOUT_CACHE, tempfile.mkdtemp()
    try:
        ws = [{"w": 300, "h": 300}, {"w": 300, "h": 200}, {"w": 350, "h": 350, "alone": True}]
        cold = layout(path, 1920, 1080, ws, [], seed=3)
        screen_image(path, 1920, 1080, warm=True)
        assert len(os.listdir(LAYOUT_CACHE)) == 2
        assert layout(path, 1920, 1080, ws, [], seed=3) == cold
    finally:
        LAYOUT_CACHE = real_cache
    print("layout self-test ok")


if __name__ == "__main__":
    import sys
    if len(sys.argv) > 1 and sys.argv[1] == "--self-test-layout":
        _layout_self_test()
    elif len(sys.argv) > 1 and sys.argv[1] == "--warm":
        # --warm <image> <screen_w> <screen_h>: prepare screen_image() for a later --layout
        screen_image(sys.argv[2], int(sys.argv[3]), int(sys.argv[4]), warm=True)
    elif len(sys.argv) > 1 and sys.argv[1] == "--layout":
        # --layout <image> <screen_w> <screen_h> <json {"widgets": [...], "avoid": [...], "reserved": {"top": px, ...}}>
        req = json.loads(sys.argv[5])
        print(json.dumps(layout(sys.argv[2], int(sys.argv[3]), int(sys.argv[4]), req["widgets"], req.get("avoid", []),
                                reserved=req.get("reserved"))))
