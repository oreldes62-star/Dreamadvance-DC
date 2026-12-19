#!/usr/bin/env python3
"""Build a self-boot CDI image (flycast, redream, CD-R burning, GDEMU).

usage: make_cdi.py [--boxart] <cd_dir> <IP.BIN> <1ST_READ.BIN scrambled> <out.cdi>

--boxart   first download the covers of the ROMs (fetch_boxart.py)

Menu music: a theme folder may hold music.mp3 (or .wav, .flac, .m4a,
.opus) instead of music.ogg; it is converted to music.ogg on the disc
image with ffmpeg (must be installed). If both exist, the MP3 (etc.) wins,
so dropping a music.mp3 in a theme replaces its music.

Why CDI and not GDI: KallistiOS mounts /cd on the last data track of the
TOC it reads, which on a GD-ROM is the small low-density track 1, not the
game data in track 3. A CD-R style image (audio session + data session
at LBA 11702) is what KOS homebrew expects.

The boot binary must be SCRAMBLED (KOS utils/scramble), as for any CD-R.
Needs genisoimage/mkisofs and cdi4dc (img4dc) in PATH or next to this script.
"""
import os
import shutil
import subprocess
import sys
import tempfile

DATA_LBA = 11702  # start of the data session on an audio/data CD-R


def find_tool(names):
    here = os.path.dirname(os.path.abspath(__file__))
    for name in names:
        local = os.path.join(here, name)
        if os.path.isfile(local) and os.access(local, os.X_OK):
            return local
        path = shutil.which(name)
        if path:
            return path
    raise SystemExit("make_cdi: none of %s found" % ", ".join(names))


MUSIC_SOURCES = (".mp3", ".wav", ".flac", ".m4a", ".opus", ".aac")


def convert_theme_music(themes_dir):
    if not os.path.isdir(themes_dir):
        return
    ffmpeg = None
    for theme in sorted(os.listdir(themes_dir)):
        folder = os.path.join(themes_dir, theme)
        if not os.path.isdir(folder):
            continue
        for name in sorted(os.listdir(folder)):
            base, ext = os.path.splitext(name)
            if base.lower() != "music" or ext.lower() not in MUSIC_SOURCES:
                continue
            if ffmpeg is None:
                ffmpeg = shutil.which("ffmpeg") or shutil.which("ffmpeg.exe")
                if not ffmpeg:
                    print("make_cdi: ffmpeg not found, %s/%s left as is (only music.ogg is played)"
                          % (theme, name))
                    return
            src = os.path.join(folder, name)
            dst = os.path.join(folder, "music.ogg")
            print("make_cdi: %s/%s -> music.ogg" % (theme, name))
            subprocess.run([ffmpeg, "-y", "-loglevel", "error", "-i", src, "-vn",
                            "-ac", "2", "-ar", "44100", "-c:a", "libvorbis", "-q:a", "3", dst],
                           check=True)
            os.remove(src)      # only on the copy used for the image
            break


def main():
    args = sys.argv[1:]
    boxart = "--boxart" in args
    args = [a for a in args if a != "--boxart"]
    if len(args) != 4:
        raise SystemExit(__doc__)
    cd_dir, ip_bin, first_read, out_cdi = args
    if boxart:
        here = os.path.dirname(os.path.abspath(__file__))
        subprocess.run([sys.executable, os.path.join(here, "fetch_boxart.py"), cd_dir], check=True)
    iso_tool = find_tool(["genisoimage", "mkisofs", "xorrisofs"])
    cdi4dc = find_tool(["cdi4dc", "cdi4dc.exe"])

    with tempfile.TemporaryDirectory() as tmp:
        data = os.path.join(tmp, "data")
        shutil.copytree(cd_dir, data, ignore=shutil.ignore_patterns(
            "IP.BIN", "1ST_READ.BIN", "*.iso", "*.cdi", "*.gdi"))
        shutil.copy(first_read, os.path.join(data, "1ST_READ.BIN"))
        convert_theme_music(os.path.join(data, "themes"))
        iso = os.path.join(tmp, "data.iso")
        subprocess.run([iso_tool, "-quiet", "-C", "0,%d" % DATA_LBA,
                        "-V", "DREAMADVANCE", "-G", ip_bin, "-l", "-r", "-J", "-joliet-long",
                        "-o", iso, data], check=True,
                       stderr=subprocess.DEVNULL)
        subprocess.run([cdi4dc, iso, os.path.abspath(out_cdi)], check=True,
                       stdout=subprocess.DEVNULL)
    print("make_cdi: wrote %s (%.1f MB)" % (out_cdi, os.path.getsize(out_cdi) / 1e6))


if __name__ == "__main__":
    main()
