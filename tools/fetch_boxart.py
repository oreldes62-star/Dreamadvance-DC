#!/usr/bin/env python3
"""Download box art for the ROMs of a DreamAdvance disc and convert it.

usage: fetch_boxart.py <cd_dir>

For every ROM in <cd_dir>/roms (any depth), looks up the cover in the
libretro-thumbnails collection on GitHub (Named_Boxarts), using the ROM
file name: No-Intro names such as "Advance Wars (Europe).gba"
match directly. Covers are written as 24-bit BMP, at most 256x256, to
<cd_dir>/boxart/<rom name without extension>.bmp (and the title screens to
<cd_dir>/titles/), where DreamAdvance shows them
next to the ROM list.

Your own images: put a PNG/JPG named like the ROM (without extension) in
<cd_dir>/boxart/ and it is converted instead of downloaded.

Needs Pillow (pip install pillow).
"""
import io
import json
import os
import re
import sys
import urllib.parse
import urllib.request

try:
    from PIL import Image
except ImportError:
    raise SystemExit("fetch_boxart: Pillow is needed: pip install pillow")

REPO = "libretro-thumbnails/Nintendo_-_Game_Boy_Advance"
RAW = "https://raw.githubusercontent.com/%s/master/%%s/" % REPO
# libretro folder -> folder on the disc
KINDS = [("Named_Boxarts", "boxart"), ("Named_Titles", "titles")]
TREE = "https://api.github.com/repos/%s/git/trees/master?recursive=1" % REPO
ROM_EXT = {".gba", ".agb", ".bin", ".zip"}
MAX_SIDE = 256
REGION_ORDER = ["Europe", "France", "Germany", "USA", "World", "Japan"]

_listing = {}


def libretro_name(name):
    # libretro-thumbnails replaces these characters with "_"
    return re.sub(r'[&*/:`<>?\\|"]', "_", name)


def fetch(url):
    req = urllib.request.Request(url, headers={"User-Agent": "dreamadvance-boxart"})
    with urllib.request.urlopen(req, timeout=20) as r:
        return r.read()


def try_download(title, kind):
    try:
        return fetch((RAW % kind) + urllib.parse.quote(libretro_name(title) + ".png"))
    except Exception:
        return None


def listing(kind):
    """All picture names of a folder in the collection (one GitHub API call), or []."""
    if not _listing:
        try:
            tree = json.loads(fetch(TREE))["tree"]
        except Exception:
            tree = []
        for k, _ in KINDS:
            _listing[k] = [os.path.splitext(os.path.basename(e["path"]))[0]
                           for e in tree if e["path"].startswith(k + "/")]
    return _listing.get(kind, [])


def base_title(name):
    return name.split(" (")[0].strip().lower()


def find_cover(rom_name, kind):
    # 1. exact No-Intro name, 2. without revision / extra tags
    data = try_download(rom_name, kind)
    if data:
        return data, rom_name
    short = re.sub(r"\s*\((Rev|v)[^)]*\)", "", rom_name)
    if short != rom_name:
        data = try_download(short, kind)
        if data:
            return data, short
    # 3. same game, another region (needs the GitHub API listing)
    candidates = [n for n in listing(kind) if base_title(n) == base_title(rom_name)]

    def rank(n):
        for i, region in enumerate(REGION_ORDER):
            if "(%s" % region in n or ", %s" % region in n:
                return i
        return len(REGION_ORDER)
    for n in sorted(candidates, key=rank):
        data = try_download(n, kind)
        if data:
            return data, n
    return None, None


def save_bmp(img, path):
    img = img.convert("RGB")
    img.thumbnail((MAX_SIDE, MAX_SIDE), Image.LANCZOS)
    img.save(path, "BMP")


def main():
    if len(sys.argv) != 2:
        raise SystemExit(__doc__)
    cd_dir = sys.argv[1]
    roms_dir = os.path.join(cd_dir, "roms")
    for kind, sub in KINDS:
        fetch_kind(roms_dir, os.path.join(cd_dir, sub), kind, sub)


def fetch_kind(roms_dir, out_dir, kind, sub):
    os.makedirs(out_dir, exist_ok=True)
    found = missing = 0
    for root, _, files in os.walk(roms_dir):
        for f in sorted(files):
            name, ext = os.path.splitext(f)
            if ext.lower() not in ROM_EXT:
                continue
            bmp = os.path.join(out_dir, name + ".bmp")
            own = [os.path.join(out_dir, name + e) for e in (".png", ".jpg", ".jpeg")]
            own = next((p for p in own if os.path.exists(p)), None)
            if own:
                save_bmp(Image.open(own), bmp)
                print("  [own]   %s/%s" % (sub, name))
                found += 1
                continue
            if os.path.exists(bmp):
                print("  [ok]    %s/%s" % (sub, name))
                found += 1
                continue
            data, used = find_cover(name, kind)
            if data:
                save_bmp(Image.open(io.BytesIO(data)), bmp)
                note = "" if used == name else "  (from: %s)" % used
                print("  [found] %s/%s%s" % (sub, name, note))
                found += 1
            else:
                print("  [none]  %s/%s" % (sub, name))
                missing += 1
    print("fetch_boxart: %s: %d found, %d missing" % (sub, found, missing))


if __name__ == "__main__":
    main()
