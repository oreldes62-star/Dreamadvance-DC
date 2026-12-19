#!/usr/bin/env python3
"""Pixel-art 16-bit style themes for DreamAdvance (original artwork, drawn here).

    python3 tools/make_themes_pixel.py cd/themes

Scenes in the spirit of 16-bit era games (platformer plains, RPG
dungeon, mode 7 race track, space shooter), drawn pixel by pixel at the
320x240 background resolution. No existing game character or logo.
Layout and theme.xml come from make_themes.py.
"""
import math
import os
import random
import sys

from PIL import Image, ImageDraw, ImageFont

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import make_themes as mt   # noqa: E402

W, H = 320, 240
FONT = "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"


def lerp(a, b, t):
    return tuple(int(a[i] + (b[i] - a[i]) * t) for i in range(3))


def banded_sky(img, top, bottom, y0, y1, bands=8):
    d = ImageDraw.Draw(img)
    for k in range(bands):
        a = y0 + (y1 - y0) * k // bands
        b = y0 + (y1 - y0) * (k + 1) // bands
        d.rectangle((0, a, W, b), fill=lerp(top, bottom, k / (bands - 1)))


def cloud(d, x, y, s, col=(255, 255, 255), shade=(200, 220, 255)):
    for dx, dy, r in ((0, 4, 6), (7, 0, 8), (16, 3, 7), (23, 6, 5)):
        r = r * s // 4
        d.ellipse((x + dx * s // 4 - r, y + dy * s // 4 - r, x + dx * s // 4 + r, y + dy * s // 4 + r), fill=col)
    d.rectangle((x - 4 * s // 4, y + 6 * s // 4, x + 27 * s // 4, y + 9 * s // 4), fill=shade)


def panel(img, box640, fill, outline):
    x0, y0, x1, y1 = [v // 2 for v in box640]
    layer = Image.new("RGBA", img.size, (0, 0, 0, 0))
    d = ImageDraw.Draw(layer)
    d.rectangle((x0, y0, x1, y1), fill=fill)
    # 16-bit style double border
    d.rectangle((x0, y0, x1, y1), outline=outline)
    d.rectangle((x0 + 2, y0 + 2, x1 - 2, y1 - 2), outline=outline[:3] + (140,))
    return Image.alpha_composite(img.convert("RGBA"), layer).convert("RGB")


# ----------------------------------------------------------------------
# Scenes

def scene_plains(rng):
    img = Image.new("RGB", (W, H))
    banded_sky(img, (92, 148, 252), (170, 210, 255), 0, 170, 10)
    d = ImageDraw.Draw(img)
    for x, y, s in ((30, 40, 5), (150, 28, 4), (250, 55, 6), (210, 18, 3)):
        cloud(d, x, y, s)
    # far hills
    for cx, r, col in ((60, 70, (60, 170, 90)), (200, 90, (50, 150, 80)), (300, 60, (70, 180, 100))):
        d.ellipse((cx - r, 170 - r, cx + r, 170 + r), fill=col)
        for k in range(5):     # little stripes on the hills
            yy = 170 - r + 12 + k * 14
            d.line((cx - r // 3, yy, cx + r // 3, yy), fill=(40, 120, 70))
    # ground: grass + bricks
    d.rectangle((0, 196, W, 200), fill=(80, 200, 60))
    d.rectangle((0, 200, W, H), fill=(196, 112, 52))
    for y in range(200, H, 8):
        off = 8 if (y // 8) % 2 else 0
        for x in range(-16, W, 16):
            d.rectangle((x + off, y, x + off + 15, y + 7), outline=(120, 60, 24))
            d.line((x + off + 1, y + 1, x + off + 14, y + 1), fill=(232, 160, 96))
    # floating block platforms and coins (generic)
    for bx, by, n in ((40, 150, 4), (210, 130, 3)):
        for i in range(n):
            x = bx + i * 16
            d.rectangle((x, by, x + 15, by + 15), fill=(212, 136, 60), outline=(90, 45, 15))
            d.line((x + 1, by + 1, x + 14, by + 1), fill=(250, 190, 120))
            d.line((x + 7, by + 2, x + 7, by + 7), fill=(120, 60, 24))
            d.line((x + 2, by + 8, x + 13, by + 8), fill=(120, 60, 24))
    for cx in (60, 80, 230, 250, 290):
        d.ellipse((cx - 4, 110 - 6, cx + 4, 110 + 6), fill=(255, 210, 40), outline=(160, 110, 0))
        d.line((cx, 106, cx, 114), fill=(255, 245, 170))
    # a wooden signpost and bushes
    d.rectangle((292, 172, 296, 196), fill=(120, 70, 30))
    d.rectangle((278, 160, 310, 176), fill=(200, 140, 70), outline=(90, 50, 20))
    d.line((282, 166, 306, 166), fill=(120, 70, 30))
    d.line((282, 170, 300, 170), fill=(120, 70, 30))
    for bx in (120, 136, 152):
        d.ellipse((bx - 10, 184, bx + 10, 204), fill=(40, 160, 40))
    return img


def scene_dungeon(rng):
    img = Image.new("RGB", (W, H), (30, 26, 40))
    d = ImageDraw.Draw(img)
    # stone wall
    for y in range(0, 190, 12):
        off = 10 if (y // 12) % 2 else 0
        for x in range(-20, W, 20):
            v = rng.randint(-10, 10)
            c = (70 + v, 64 + v, 86 + v)
            d.rectangle((x + off, y, x + off + 19, y + 11), fill=c, outline=(40, 36, 52))
            d.line((x + off + 1, y + 1, x + off + 18, y + 1), fill=(96 + v, 90 + v, 112 + v))
    # floor
    for y in range(190, H, 10):
        for x in range(0, W, 20):
            v = rng.randint(-8, 8)
            d.rectangle((x, y, x + 19, y + 9), fill=(54 + v, 46 + v, 40 + v), outline=(30, 26, 22))
    # arch doorway
    d.rectangle((134, 110, 186, 190), fill=(10, 8, 16))
    d.ellipse((134, 86, 186, 136), fill=(10, 8, 16))
    # torches with glow
    glow = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    gd = ImageDraw.Draw(glow)
    for tx in (60, 260):
        for r, a in ((46, 30), (30, 50), (16, 80)):
            gd.ellipse((tx - r, 80 - r, tx + r, 80 + r), fill=(255, 160, 40, a))
    img = Image.alpha_composite(img.convert("RGBA"), glow).convert("RGB")
    d = ImageDraw.Draw(img)
    for tx in (60, 260):
        d.rectangle((tx - 3, 84, tx + 3, 104), fill=(110, 70, 30))
        d.polygon([(tx - 6, 84), (tx, 64), (tx + 6, 84)], fill=(255, 150, 30))
        d.polygon([(tx - 3, 84), (tx, 72), (tx + 3, 84)], fill=(255, 240, 120))
    # treasure chest
    d.rectangle((228, 170, 268, 196), fill=(150, 80, 30), outline=(60, 30, 10))
    d.rectangle((228, 162, 268, 176), fill=(176, 100, 40), outline=(60, 30, 10))
    for x in (236, 260):
        d.rectangle((x - 2, 162, x + 2, 196), fill=(220, 180, 60))
    d.rectangle((245, 174, 251, 182), fill=(250, 220, 80), outline=(80, 60, 10))
    # generic sword and round shield on the wall
    d.line((40, 150, 70, 120), fill=(200, 210, 230), width=3)
    d.line((44, 140, 52, 148), fill=(150, 110, 40), width=3)
    d.ellipse((76, 128, 104, 156), fill=(60, 90, 170), outline=(220, 200, 90), width=2)
    d.line((90, 132, 90, 152), fill=(220, 200, 90), width=2)
    d.line((80, 142, 100, 142), fill=(220, 200, 90), width=2)
    return img


def scene_track(rng):
    img = Image.new("RGB", (W, H))
    banded_sky(img, (40, 110, 230), (150, 200, 255), 0, 100, 8)
    d = ImageDraw.Draw(img)
    # distant mountains
    pts = [(0, 100)]
    for x in range(0, W + 20, 20):
        pts.append((x, 100 - rng.randint(10, 34)))
    pts.append((W, 100))
    d.polygon(pts, fill=(90, 120, 160))
    for x, y, s in ((40, 30, 4), (230, 20, 5)):
        cloud(d, x, y, s)
    # mode 7 style ground: perspective checkerboard track
    horizon = 100
    px = img.load()
    for y in range(horizon, H):
        dz = (y - horizon) + 1
        z = 3000.0 / dz
        for x in range(W):
            wx = (x - W / 2) * z / 160.0
            road = abs(wx) < 22
            u = int(math.floor(wx / 6.0)) + int(math.floor(z / 6.0))
            if road:
                edge = abs(wx) > 19
                if edge:
                    col = (230, 40, 40) if int(z / 4) % 2 else (240, 240, 240)
                else:
                    col = (120, 120, 128) if u % 2 else (110, 110, 118)
            else:
                col = (60, 170, 70) if u % 2 else (50, 150, 60)
            px[x, y] = col
    # start line
    for x in range(W):
        y = 200
        z = 3000.0 / (y - horizon + 1)
        wx = (x - W / 2) * z / 160.0
        if abs(wx) < 19:
            for yy in range(198, 204):
                px[x, yy] = (255, 255, 255) if ((x // 4) + (yy // 3)) % 2 else (20, 20, 20)
    return img


def scene_space(rng):
    img = Image.new("RGB", (W, H), (4, 4, 18))
    d = ImageDraw.Draw(img)
    for _ in range(260):
        x, y = rng.randrange(W), rng.randrange(H)
        b = rng.choice((90, 140, 200, 255))
        d.point((x, y), fill=(b, b, min(255, b + 30)))
    for _ in range(14):
        x, y = rng.randrange(W), rng.randrange(H)
        d.line((x - 2, y, x + 2, y), fill=(200, 220, 255))
        d.line((x, y - 2, x, y + 2), fill=(200, 220, 255))
    # planet with rings
    for r in range(46, 0, -1):
        t = r / 46
        d.ellipse((240 - r, 70 - r, 240 + r, 70 + r), fill=lerp((250, 180, 90), (180, 70, 50), t))
    d.ellipse((178, 60, 302, 82), outline=(230, 210, 160), width=2)
    # small moon
    d.ellipse((70, 170, 100, 200), fill=(150, 150, 170), outline=(90, 90, 110))
    d.ellipse((78, 178, 86, 186), fill=(120, 120, 140))
    # generic pixel spaceship
    ship = [(150, 150), (176, 158), (150, 166), (156, 158)]
    d.polygon(ship, fill=(210, 220, 235), outline=(80, 90, 120))
    d.polygon([(150, 150), (140, 146), (146, 158)], fill=(60, 110, 220))
    d.polygon([(150, 166), (140, 170), (146, 158)], fill=(60, 110, 220))
    d.rectangle((134, 156, 142, 160), fill=(255, 160, 40))
    d.rectangle((126, 157, 134, 159), fill=(255, 230, 120))
    return img


SCENES = {
    "Plaines16": dict(scene=scene_plains, panel=(20, 30, 90, 175), outline=(255, 255, 255, 255),
                      title="FFFFFF", title_border="20305A", text="FFFFFF", sel="FFD030",
                      border="20305A", folder="FFD030", splash="DreamAdvance", sub="16-bit Plains",
                      fg=(255, 255, 255), sh=(32, 48, 90),
                      icon=((255, 200, 40), (210, 130, 60), (60, 30, 10))),
    "Donjon": dict(scene=scene_dungeon, panel=(16, 24, 96, 205), outline=(220, 220, 255, 255),
                   title="F0D060", title_border="000000", text="FFFFFF", sel="F0D060",
                   border="000000", folder="F0D060", splash="DreamAdvance", sub="Dungeon",
                   fg=(240, 208, 96), sh=(0, 0, 0),
                   icon=((240, 200, 90), (160, 160, 200), (20, 20, 40))),
    "Circuit7": dict(scene=scene_track, panel=(20, 20, 30, 170), outline=(255, 60, 60, 255),
                     title="FFFFFF", title_border="B01010", text="FFFFFF", sel="FFE040",
                     border="000000", folder="FFE040", splash="DreamAdvance", sub="Grand Prix",
                     fg=(255, 255, 255), sh=(176, 16, 16),
                     icon=((255, 220, 60), (230, 60, 60), (30, 30, 30))),
    "Galaxie": dict(scene=scene_space, panel=(10, 14, 40, 175), outline=(120, 170, 255, 255),
                    title="9FD0FF", title_border="000020", text="E8F0FF", sel="FFB040",
                    border="000020", folder="9FD0FF", splash="DreamAdvance", sub="Space Squadron",
                    fg=(160, 210, 255), sh=(0, 0, 40),
                    icon=((150, 200, 255), (230, 230, 255), (10, 10, 40))),
}


def text_center(img, y, text, size, fill, shadow):
    d = ImageDraw.Draw(img)
    font = ImageFont.truetype(FONT, size)
    w = d.textlength(text, font=font)
    x = (W - w) / 2
    for dx, dy in ((2, 2), (-1, 0), (1, 0), (0, -1), (0, 1)):
        d.text((x + dx, y + dy), text, font=font, fill=shadow)
    d.text((x, y), text, font=font, fill=fill)


def make(root, name, t, seed):
    out = os.path.join(root, name)
    os.makedirs(out, exist_ok=True)
    rng = random.Random(seed)
    base = t["scene"](rng)
    p, o = t["panel"], t["outline"]

    img = panel(base, mt.MAIN_PANEL, p, o)
    mx, my, mw, mh = mt.MINI
    img = panel(img, (mx - 8, my - 8, mx + mw + 8, my + mh + 8), p, o)
    img.save(os.path.join(out, "Main.bmp"), "BMP")
    panel(base, mt.MENU_PANEL, p, o).save(os.path.join(out, "Options.bmp"), "BMP")
    img = panel(base, mt.ROM_PANEL, p, o)
    panel(img, mt.BOX_PANEL, p, o).save(os.path.join(out, "RomSelect.bmp"), "BMP")
    img = base.copy()
    text_center(img, 70, t["splash"], 40, t["fg"], t["sh"])
    text_center(img, 118, t["sub"], 16, t["fg"], t["sh"])
    img.save(os.path.join(out, "splash.bmp"), "BMP")
    img = base.copy()
    text_center(img, 100, "Loading...", 28, t["fg"], t["sh"])
    img.save(os.path.join(out, "Loading.bmp"), "BMP")
    mt.icons(out, *t["icon"])
    with open(os.path.join(out, "theme.xml"), "w") as f:
        f.write(mt.theme_xml(t))


if __name__ == "__main__":
    root = sys.argv[1] if len(sys.argv) > 1 else "cd/themes"
    for i, (name, t) in enumerate(SCENES.items()):
        make(root, name, t, 100 + i)
        print("theme", name)
