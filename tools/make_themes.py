#!/usr/bin/env python3
"""Generate the menu themes of DreamAdvance (original artwork, drawn here).

    python3 tools/make_themes.py cd/themes

Each theme is a folder with 320x240 24-bit BMP backgrounds (shown at
640x480), two 16x14 icons and a theme.xml. Layout coordinates in theme.xml
are in 640x480 screen pixels.
"""
import math
import os
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

W, H = 640, 480
FONT = "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"

# Shared layout (640x480 coordinates)
TITLE = (56, 34)                  # title text position (top)
MENU_PANEL = (40, 84, 600, 452)   # options / controllers / themes
MAIN_PANEL = (40, 84, 340, 452)
MINI = (372, 168, 224, 150)       # 3:2 like the GBA screen       # paused game picture (x, y, w, h)
ROM_PANEL = (32, 84, 348, 452)
BOX_PANEL = (360, 84, 608, 452)


def gradient(c0, c1, vertical=True):
    t = np.linspace(0.0, 1.0, H if vertical else W)
    col = (np.outer(1 - t, c0) + np.outer(t, c1))
    if vertical:
        img = np.repeat(col[:, None, :], W, axis=1)
    else:
        img = np.repeat(col[None, :, :], H, axis=0)
    return Image.fromarray(img.astype(np.uint8), "RGB")


def panel(img, box, fill, outline, radius=14, width=3):
    layer = Image.new("RGBA", img.size, (0, 0, 0, 0))
    d = ImageDraw.Draw(layer)
    d.rounded_rectangle(box, radius=radius, fill=fill, outline=outline, width=width)
    img.paste(Image.alpha_composite(img.convert("RGBA"), layer).convert("RGB"))


def title_bar(img, color, line):
    d = ImageDraw.Draw(img)
    d.rectangle((0, 0, W, 74), fill=color)
    d.rectangle((0, 74, W, 78), fill=line)


def save(img, path):
    img.resize((320, 240), Image.LANCZOS).save(path, "BMP")


def icons(folder, fcol, rcol, dark):
    f = Image.new("RGB", (16, 14), (255, 0, 255))
    d = ImageDraw.Draw(f)
    d.rectangle((1, 2, 7, 4), fill=fcol, outline=dark)
    d.rectangle((1, 4, 14, 12), fill=fcol, outline=dark)
    f.save(os.path.join(folder, "folder.bmp"), "BMP")
    r = Image.new("RGB", (16, 14), (255, 0, 255))
    d = ImageDraw.Draw(r)
    d.rectangle((2, 1, 13, 12), fill=rcol, outline=dark)
    d.rectangle((4, 3, 11, 6), fill=dark)
    r.save(os.path.join(folder, "rom.bmp"), "BMP")


def text_center(img, y, text, size, fill, shadow=None):
    d = ImageDraw.Draw(img)
    font = ImageFont.truetype(FONT, size)
    w = d.textlength(text, font=font)
    x = (W - w) / 2
    if shadow:
        d.text((x + 3, y + 3), text, font=font, fill=shadow)
    d.text((x, y), text, font=font, fill=fill)


# ----------------------------------------------------------------------
# Themes. Each returns the background generator and theme.xml colours.

def bg_midnight():
    img = gradient((8, 12, 34), (18, 40, 78))
    d = ImageDraw.Draw(img)
    for x in range(0, W, 32):
        d.line((x, 0, x, H), fill=(26, 50, 90))
    for y in range(0, H, 32):
        d.line((0, y, W, y), fill=(26, 50, 90))
    # soft glow at the bottom right
    glow = Image.new("RGB", (W, H), (0, 0, 0))
    gd = ImageDraw.Draw(glow)
    gd.ellipse((380, 260, 760, 640), fill=(0, 120, 160))
    glow = glow.filter(ImageFilter.GaussianBlur(70))
    img = Image.fromarray(np.clip(np.asarray(img, np.int16) + np.asarray(glow, np.int16) // 2, 0, 255).astype(np.uint8))
    title_bar(img, (6, 10, 28), (0, 200, 230))
    return img


def bg_sunset():
    img = gradient((40, 10, 70), (250, 110, 60))
    d = ImageDraw.Draw(img)
    # sun with stripes
    cx, cy, r = 470, 300, 120
    sun = Image.new("L", (W, H), 0)
    sd = ImageDraw.Draw(sun)
    sd.ellipse((cx - r, cy - r, cx + r, cy + r), fill=255)
    for k in range(6):
        y = cy + 10 + k * 18
        sd.rectangle((0, y, W, y + 3 + k), fill=0)
    sunc = gradient((255, 220, 90), (250, 60, 120))
    img.paste(sunc, (0, 0), sun)
    # perspective grid floor
    hy = 360
    d.rectangle((0, hy, W, H), fill=(30, 8, 50))
    for k in range(1, 9):
        y = hy + int((k / 8) ** 2 * (H - hy))
        d.line((0, y, W, y), fill=(255, 80, 200), width=2)
    for k in range(-12, 13):
        d.line((W / 2 + k * 18, hy, W / 2 + k * 120, H), fill=(255, 80, 200), width=2)
    title_bar(img, (30, 8, 50), (255, 80, 200))
    return img


def bg_grey():
    img = gradient((214, 214, 222), (178, 178, 192))
    d = ImageDraw.Draw(img)
    # four round buttons, colours of the classic pad (generic shapes)
    cols = [(90, 70, 160), (130, 110, 200), (90, 70, 160), (130, 110, 200)]
    for i, (dx, dy) in enumerate(((0, -26), (26, 0), (0, 26), (-26, 0))):
        x, y = 584 + dx, 412 + dy
        d.ellipse((x - 12, y - 12, x + 12, y + 12), fill=cols[i], outline=(60, 50, 110), width=2)
    # stripes
    for k, c in enumerate(((150, 60, 170), (110, 90, 190), (70, 130, 200), (60, 170, 170))):
        d.rectangle((0, 460 + k * 5, W, 464 + k * 5), fill=c)
    title_bar(img, (120, 120, 134), (90, 70, 160))
    return img


def bg_default():
    """Indigo night with soft light bands and a generic handheld outline."""
    img = gradient((26, 14, 64), (70, 40, 140))
    glow = Image.new("RGB", (W, H), (0, 0, 0))
    gd = ImageDraw.Draw(glow)
    for k in range(5):
        x = -200 + k * 190
        gd.polygon([(x, H), (x + 140, H), (x + 420, 0), (x + 280, 0)], fill=(40, 30, 90))
    glow = glow.filter(ImageFilter.GaussianBlur(24))
    img = Image.fromarray(np.clip(np.asarray(img, np.int16) + np.asarray(glow, np.int16), 0, 255).astype(np.uint8))
    d = ImageDraw.Draw(img)
    # generic wide handheld: body, screen, d-pad, two buttons (no logo)
    cx, cy = 500, 410
    d.rounded_rectangle((cx - 110, cy - 40, cx + 110, cy + 40), radius=36, outline=(150, 130, 230), width=3)
    d.rectangle((cx - 44, cy - 28, cx + 44, cy + 28), outline=(150, 130, 230), width=3)
    d.rectangle((cx - 90, cy - 4, cx - 66, cy + 4), fill=(150, 130, 230))
    d.rectangle((cx - 82, cy - 12, cx - 74, cy + 12), fill=(150, 130, 230))
    d.ellipse((cx + 64, cy - 2, cx + 78, cy + 12), outline=(150, 130, 230), width=3)
    d.ellipse((cx + 82, cy - 14, cx + 96, cy), outline=(150, 130, 230), width=3)
    title_bar(img, (18, 10, 44), (170, 120, 255))
    return img


THEMES = {
    "default": dict(
        bg=bg_default, panel=(14, 8, 40, 180), outline=(170, 120, 255, 255),
        title="FFD84A", title_border="1A0A3A", text="F2ECFF", sel="FFD84A",
        border="1A0A3A", folder="C8A8FF", splash_fg=(255, 216, 74), splash_sh=(30, 10, 70),
        icon=((200, 170, 255), (255, 216, 74), (30, 10, 70))),
    "Midnight": dict(
        bg=bg_midnight, panel=(4, 8, 24, 190), outline=(0, 200, 230, 255),
        title="5FE6FF", title_border="none", text="E8F4FF", sel="FFD34A",
        border="none", folder="7FD8FF", splash_fg=(0, 220, 255), splash_sh=(0, 40, 80),
        icon=((90, 200, 255), (200, 230, 255), (10, 30, 60))),
    "Sunset": dict(
        bg=bg_sunset, panel=(30, 8, 50, 170), outline=(255, 120, 210, 255),
        title="FFE15A", title_border="3A0A4A", text="FFFFFF", sel="FFE15A",
        border="3A0A4A", folder="FFB0E0", splash_fg=(255, 230, 100), splash_sh=(80, 10, 90),
        icon=((255, 170, 90), (255, 220, 120), (60, 10, 70))),
    "RetroGris": dict(
        bg=bg_grey, panel=(240, 240, 246, 200), outline=(90, 70, 160, 255),
        title="FFFFFF", title_border="3C3266", text="2A2A3A", sel="7A3CC8",
        border="none", folder="3C64B4", splash_fg=(90, 70, 160), splash_sh=(255, 255, 255),
        icon=((220, 200, 120), (140, 120, 210), (40, 40, 60))),
}


def theme_xml(t):
    mx, my, mw, mh = MINI
    return f"""<THEME>
	<LOAD_ROM_IMAGE file="Loading.bmp"/>
	<MAIN_SCREEN background="Main.bmp">
		<TITLE text="MAIN MENU" x="{TITLE[0]}" y="{TITLE[1]}" color="{t['title']}" border="{t['title_border']}" size="34"/>
		<MENU x="{MAIN_PANEL[0] + 20}" y="{MAIN_PANEL[1] + 22}" max_width="{MAIN_PANEL[2] - MAIN_PANEL[0] - 36}" max_height="{MAIN_PANEL[3] - MAIN_PANEL[1] - 40}" color="{t['text']}" selected_color="{t['sel']}" border="{t['border']}" font_size="28"/>
		<PAUSED_MINI x="{mx}" y="{my}" width="{mw}" height="{mh}"/>
	</MAIN_SCREEN>
	<OPTIONS_SCREEN background="Options.bmp">
		<TITLE text="OPTIONS" x="{TITLE[0]}" y="{TITLE[1]}" color="{t['title']}" border="{t['title_border']}" size="34"/>
		<MENU x="{MENU_PANEL[0] + 20}" y="{MENU_PANEL[1] + 18}" max_width="{MENU_PANEL[2] - MENU_PANEL[0] - 36}" max_height="{MENU_PANEL[3] - MENU_PANEL[1] - 36}" color="{t['text']}" selected_color="{t['sel']}" border="{t['border']}" font_size="26"/>
	</OPTIONS_SCREEN>
	<CONTROLLER_SCREEN background="Options.bmp">
		<TITLE text="CONTROLLERS" x="{TITLE[0]}" y="{TITLE[1]}" color="{t['title']}" border="{t['title_border']}" size="34"/>
		<MENU x="{MENU_PANEL[0] + 20}" y="{MENU_PANEL[1] + 18}" max_width="{MENU_PANEL[2] - MENU_PANEL[0] - 36}" max_height="{MENU_PANEL[3] - MENU_PANEL[1] - 36}" color="{t['text']}" selected_color="{t['sel']}" border="{t['border']}" font_size="26"/>
	</CONTROLLER_SCREEN>
	<THEME_SCREEN background="Options.bmp">
		<TITLE text="THEMES" x="{TITLE[0]}" y="{TITLE[1]}" color="{t['title']}" border="{t['title_border']}" size="34"/>
		<MENU x="{MENU_PANEL[0] + 20}" y="{MENU_PANEL[1] + 18}" max_width="{MENU_PANEL[2] - MENU_PANEL[0] - 36}" max_height="{MENU_PANEL[3] - MENU_PANEL[1] - 36}" color="{t['text']}" selected_color="{t['sel']}" border="{t['border']}" font_size="26"/>
	</THEME_SCREEN>
	<ROM_SCREEN background="RomSelect.bmp" folder_color="{t['folder']}">
		<TITLE text="LOAD GAME" x="{TITLE[0]}" y="{TITLE[1]}" color="{t['title']}" border="{t['title_border']}" size="34"/>
		<MENU x="{ROM_PANEL[0] + 16}" y="{ROM_PANEL[1] + 16}" max_width="{ROM_PANEL[2] - ROM_PANEL[0] - 28}" max_height="{ROM_PANEL[3] - ROM_PANEL[1] - 30}" color="{t['text']}" selected_color="{t['sel']}" border="{t['border']}" font_size="22"/>
		<BOXART x="{BOX_PANEL[0] + 12}" y="{BOX_PANEL[1] + 12}" width="{BOX_PANEL[2] - BOX_PANEL[0] - 24}" height="{BOX_PANEL[3] - BOX_PANEL[1] - 24}"/>
	</ROM_SCREEN>
</THEME>
"""


def make(root, name, t):
    out = os.path.join(root, name)
    os.makedirs(out, exist_ok=True)
    base = t["bg"]()
    p, o = t["panel"], t["outline"]

    img = base.copy()
    panel(img, MAIN_PANEL, p, o)
    mx, my, mw, mh = MINI
    panel(img, (mx - 8, my - 8, mx + mw + 8, my + mh + 8), p, o, radius=8)
    save(img, os.path.join(out, "Main.bmp"))

    img = base.copy()
    panel(img, MENU_PANEL, p, o)
    save(img, os.path.join(out, "Options.bmp"))

    img = base.copy()
    panel(img, ROM_PANEL, p, o)
    panel(img, BOX_PANEL, p, o)
    save(img, os.path.join(out, "RomSelect.bmp"))

    for fname, label in (("splash.bmp", "DreamAdvance"), ("Loading.bmp", "Loading...")):
        img = base.copy()
        text_center(img, 170, label, 64 if fname == "splash.bmp" else 56, t["splash_fg"], t["splash_sh"])
        if fname == "splash.bmp":
            text_center(img, 260, "Game Boy Advance emulator for Dreamcast", 22, t["splash_fg"], t["splash_sh"])
        save(img, os.path.join(out, fname))

    icons(out, *t["icon"])
    with open(os.path.join(out, "theme.xml"), "w") as f:
        f.write(theme_xml(t))


if __name__ == "__main__":
    root = sys.argv[1] if len(sys.argv) > 1 else "cd/themes"
    for name, t in THEMES.items():
        make(root, name, t)
        print("theme", name)
