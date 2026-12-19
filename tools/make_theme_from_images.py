#!/usr/bin/env python3
"""Build a DreamAdvance menu theme from your own pictures.

    python3 make_theme_from_images.py <theme name> <image> [image ...] [--music file] [--cd cd]

Use screenshots of your own games (the emulator saves them on the SD card
in dreamadvance/screens, menu L+R+Start > Screenshot) or any picture you like.
With one picture, every screen uses it; with several, they are used in
turn for: main menu, options, ROM list, splash, loading.

The theme is written to <cd>/themes/<theme name>/ (default ./cd), ready
for make_cdi.py. --music: an MP3/OGG/WAV played in the menus (converted by
make_cdi.py if it is not OGG).
"""
import os
import shutil
import sys

from PIL import Image, ImageDraw, ImageEnhance, ImageFilter

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

W, H = 320, 240
# layout in 640x480 coordinates (same as the built-in themes)
TITLE = (56, 34)
MENU_PANEL = (40, 84, 600, 452)
MAIN_PANEL = (40, 84, 340, 452)
MINI = (372, 150, 224, 196)
ROM_PANEL = (32, 84, 348, 452)
BOX_PANEL = (360, 84, 608, 452)


def fit(img):
    """Scale and crop to fill 320x240 (GBA 240x160 pictures are stretched
    a little, like on a TV)."""
    img = img.convert("RGB")
    w, h = img.size
    if (w, h) in ((256, 224), (256, 239), (512, 448), (512, 478)):
        return img.resize((W, H), Image.NEAREST)
    s = max(W / w, H / h)
    nw, nh = int(w * s + 0.5), int(h * s + 0.5)
    img = img.resize((nw, nh), Image.LANCZOS)
    x, y = (nw - W) // 2, (nh - H) // 2
    return img.crop((x, y, x + W, y + H))


def panel(img, box640, alpha=150):
    x0, y0, x1, y1 = [v // 2 for v in box640]
    # blurred and darkened inside the panel so the text stays readable
    region = img.crop((x0, y0, x1, y1)).filter(ImageFilter.GaussianBlur(2))
    region = ImageEnhance.Brightness(region).enhance(1.0 - alpha / 255.0)
    img.paste(region, (x0, y0))
    d = ImageDraw.Draw(img)
    d.rectangle((x0, y0, x1, y1), outline=(255, 255, 255))
    d.rectangle((x0 + 2, y0 + 2, x1 - 2, y1 - 2), outline=(150, 150, 170))
    return img


def title_bar(img):
    top = img.crop((0, 0, W, 37))
    top = ImageEnhance.Brightness(top).enhance(0.35)
    img.paste(top, (0, 0))
    ImageDraw.Draw(img).line((0, 37, W, 37), fill=(255, 210, 60))
    return img


def icons(folder):
    f = Image.new("RGB", (16, 14), (255, 0, 255))
    d = ImageDraw.Draw(f)
    d.rectangle((1, 2, 7, 4), fill=(255, 210, 60), outline=(60, 40, 0))
    d.rectangle((1, 4, 14, 12), fill=(255, 210, 60), outline=(60, 40, 0))
    f.save(os.path.join(folder, "folder.bmp"), "BMP")
    r = Image.new("RGB", (16, 14), (255, 0, 255))
    d = ImageDraw.Draw(r)
    d.rectangle((2, 1, 13, 12), fill=(170, 170, 190), outline=(40, 40, 60))
    d.rectangle((4, 3, 11, 6), fill=(90, 70, 160))
    r.save(os.path.join(folder, "rom.bmp"), "BMP")


THEME_XML = """<THEME>
	<LOAD_ROM_IMAGE file="Loading.bmp"/>
	<MAIN_SCREEN background="Main.bmp">
		<TITLE text="MAIN MENU" x="{tx}" y="{ty}" color="FFD23C" border="000000" size="34"/>
		<MENU x="{m0}" y="{m1}" max_width="{m2}" max_height="{m3}" color="FFFFFF" selected_color="FFD23C" border="000000" font_size="28"/>
		<PAUSED_MINI x="{px}" y="{py}" width="{pw}" height="{ph}"/>
	</MAIN_SCREEN>
	<OPTIONS_SCREEN background="Options.bmp">
		<TITLE text="OPTIONS" x="{tx}" y="{ty}" color="FFD23C" border="000000" size="34"/>
		<MENU x="{o0}" y="{o1}" max_width="{o2}" max_height="{o3}" color="FFFFFF" selected_color="FFD23C" border="000000" font_size="26"/>
	</OPTIONS_SCREEN>
	<CONTROLLER_SCREEN background="Options.bmp">
		<TITLE text="CONTROLLERS" x="{tx}" y="{ty}" color="FFD23C" border="000000" size="34"/>
		<MENU x="{o0}" y="{o1}" max_width="{o2}" max_height="{o3}" color="FFFFFF" selected_color="FFD23C" border="000000" font_size="26"/>
	</CONTROLLER_SCREEN>
	<THEME_SCREEN background="Options.bmp">
		<TITLE text="THEMES" x="{tx}" y="{ty}" color="FFD23C" border="000000" size="34"/>
		<MENU x="{o0}" y="{o1}" max_width="{o2}" max_height="{o3}" color="FFFFFF" selected_color="FFD23C" border="000000" font_size="26"/>
	</THEME_SCREEN>
	<ROM_SCREEN background="RomSelect.bmp" folder_color="FFD23C">
		<TITLE text="LOAD GAME" x="{tx}" y="{ty}" color="FFD23C" border="000000" size="34"/>
		<MENU x="{r0}" y="{r1}" max_width="{r2}" max_height="{r3}" color="FFFFFF" selected_color="FFD23C" border="000000" font_size="22"/>
		<BOXART x="{b0}" y="{b1}" width="{b2}" height="{b3}"/>
	</ROM_SCREEN>
</THEME>
"""


def theme_xml():
    mx, my, mw, mh = MINI
    return THEME_XML.format(
        tx=TITLE[0], ty=TITLE[1],
        m0=MAIN_PANEL[0] + 20, m1=MAIN_PANEL[1] + 22, m2=MAIN_PANEL[2] - MAIN_PANEL[0] - 36,
        m3=MAIN_PANEL[3] - MAIN_PANEL[1] - 40, px=mx, py=my, pw=mw, ph=mh,
        o0=MENU_PANEL[0] + 20, o1=MENU_PANEL[1] + 18, o2=MENU_PANEL[2] - MENU_PANEL[0] - 36,
        o3=MENU_PANEL[3] - MENU_PANEL[1] - 36,
        r0=ROM_PANEL[0] + 16, r1=ROM_PANEL[1] + 16, r2=ROM_PANEL[2] - ROM_PANEL[0] - 28,
        r3=ROM_PANEL[3] - ROM_PANEL[1] - 30,
        b0=BOX_PANEL[0] + 12, b1=BOX_PANEL[1] + 12, b2=BOX_PANEL[2] - BOX_PANEL[0] - 24,
        b3=BOX_PANEL[3] - BOX_PANEL[1] - 24)


def build(out, images, music=None):
    os.makedirs(out, exist_ok=True)
    pics = [fit(Image.open(p)) for p in images]
    pick = lambda i: pics[i % len(pics)].copy()

    img = title_bar(pick(0))
    img = panel(img, MAIN_PANEL)
    mx, my, mw, mh = MINI
    img = panel(img, (mx - 8, my - 8, mx + mw + 8, my + mh + 8), 200)
    img.save(os.path.join(out, "Main.bmp"), "BMP")
    panel(title_bar(pick(1)), MENU_PANEL).save(os.path.join(out, "Options.bmp"), "BMP")
    img = panel(title_bar(pick(2)), ROM_PANEL)
    panel(img, BOX_PANEL).save(os.path.join(out, "RomSelect.bmp"), "BMP")
    pick(3).save(os.path.join(out, "splash.bmp"), "BMP")
    ImageEnhance.Brightness(pick(4)).enhance(0.6).save(os.path.join(out, "Loading.bmp"), "BMP")
    icons(out)
    with open(os.path.join(out, "theme.xml"), "w") as f:
        f.write(theme_xml())
    if music:
        ext = os.path.splitext(music)[1].lower()
        shutil.copy(music, os.path.join(out, "music" + ext))


def main():
    args = sys.argv[1:]
    music = None
    cd = "cd"
    if "--music" in args:
        i = args.index("--music")
        music = args[i + 1]
        del args[i:i + 2]
    if "--cd" in args:
        i = args.index("--cd")
        cd = args[i + 1]
        del args[i:i + 2]
    if len(args) < 2:
        raise SystemExit(__doc__)
    name, images = args[0], args[1:]
    out = os.path.join(cd, "themes", name)
    build(out, images, music)
    print("theme written to", out)


if __name__ == "__main__":
    main()
