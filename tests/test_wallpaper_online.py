#!/usr/bin/env python3
"""scripts/wallpaper_online.py, uhdpaper.com: the three kinds of posts, albums cut into pages, nothing marked NSFW, and a download that goes through the page."""
import pathlib, sys, tempfile
sys.dont_write_bytecode = True
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent.parent / "scripts"))
import wallpaper_online as w

IMG = "https://img.uhdpaper.com/wallpaper/"


def post(title, content, *labels):
    return {"title": {"$t": title}, "content": {"$t": content}, "category": [{"term": l} for l in labels], "link": [{"rel": "alternate", "href": "https://www.uhdpaper.com/2026/12/p.html"}]}


one = post("Night, Sky, Wallpaper, #6115u", f'<b>Tree,</b><img alt="" src="{IMG}night-sky-611@5@u"/><i>6115ujpg</i>', "#PC0", "SFW")
album = post("Band Album", '<img alt="" src="https://img.uhdpaper.com/album/band-preview-a1jpg.jpg">' + "".join(
    f'<p><img alt="" src="{IMG}{who}-band-{n}@5@q-4k-thumb.jpg"><b>{who.title()} &amp; co,</b><i>x</i></p>' for n in range(100, 130) for who in ("ann", "bea")), "#Album", "SFW")
old = post("#3.3080, Ann, 4K", '<img alt="" src="https://blogger.example/s320/ann-wp.thumbnail.jpg"/><p>x</p><i>ann-uhdpaper.com-4K-3.3080.jpg</i>', "Image_3")
hidden = post("Other", f'<img src="{IMG}other-1@1@a"/>', "NSFW")

got = w.uhd_pictures(one, "", "hd")
assert len(got) == 1 and got[0]["id"] == "night-sky-4k-wallpaper-uhdpaper.com-611@5@u" and got[0]["full"] == IMG + "night-sky-611@5@u-pc-hd.jpg" and got[0]["title"] == "Night, Sky", got
assert len(w.uhd_pictures(album, "", "4k")) == 60 == len(w.uhd_pictures(album, "nobody", "4k")) and len(w.uhd_pictures(album, "ann band", "4k")) == 30
assert w.uhd_pictures(album, "ann", "4k")[0]["title"] == "Ann & co" and not w.uhd_pictures(hidden, "", "4k")
assert w.uhd_pictures(old, "", "hd")[0]["id"] == "ann-uhdpaper.com-4K-3.3080"

w.http_get = lambda url, headers=None, binary=False: {"feed": {"entry": [one, hidden, album, old]}}
items, pages, seed = w.search_uhdpaper("", 1, 1920)  # one picture, none (NSFW), then 23 of the album
assert (len(items), pages, seed) == (24, 2, "3:23"), (len(items), pages, seed)
w.http_get = lambda url, headers=None, binary=False: {"feed": {"entry": [album, old] if "start-index=3" in url else []}}
more, pages, seed = w.search_uhdpaper("", 2, 1920, "", seed)
assert more[0]["id"] not in {i["id"] for i in items} and (len(more), pages, seed) == (24, 3, "3:47"), (len(more), pages, seed)
last, pages, seed = w.search_uhdpaper("", 3, 1920, "", seed)
assert (len(last), pages, seed) == (14, 3, ""), (len(last), pages, seed)

asked = []
def site(url, headers=None, binary=False):
    asked.append((url, (headers or {}).get("Referer")))
    if url.endswith(".html"):
        return b"<a href='//img.uhdpaper.com/image/3/wallpaper-hd.jpg?hd=https://b/x.jpg'>", "text/html", url
    return b"\xff\xd8", "image/jpeg", "https://image3.uhdpaper.com/wallpaper/ann-hd-3.3080.jpg"
w.http_get = site
with tempfile.TemporaryDirectory() as d:
    assert w.download("uhdpaper", "x", "hd", "https://p/p.html", d + "/uhdpaper_x") == 0 and (pathlib.Path(d) / "ann-hd-3.3080.jpg").exists()
    assert asked[1] == ("https://img.uhdpaper.com/image/3/wallpaper-hd.jpg?hd=https://b/x.jpg", "https://p/p.html"), asked
    w.http_get = lambda url, headers=None, binary=False: (b"<html>", "text/html", url)
    assert w.download("uhdpaper", "x", IMG + "a-1@1@a-pc-hd.jpg", "https://p/p.html", d + "/uhdpaper_x") == 1 and len(list(pathlib.Path(d).iterdir())) == 1
print("ok")
