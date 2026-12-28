"""Makes the fonts of the buttons' screens and the app's mark on them, as C files for LVGL.

The output (src/ui/*.c) is committed, so a build needs none of this. Run it again only to
change a font, a size, an icon or the mark:

    npm install lv_font_conv@1.5.3 @fontsource/inter@5.1.1 @resvg/resvg-js-cli@2.6.2-beta.1      # once, in any folder
    pip install pypng lz4
    NODE_MODULES=<that folder>/node_modules python3 firmware/make_ui_assets.py

Fonts: Inter (SIL Open Font License 1.1, rsms/inter), ASCII, the accented letters of western
Europe and a phone's apostrophe, plus the FontAwesome Free icons (SIL OFL 1.1, as LVGL ships them) listed in
ICONS; src/Icons.h names them for the code. 4 bits per pixel (anti-aliased).
"""
import glob
import os
import subprocess
import sys
import tempfile

FW = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(FW)
OUT = os.path.join(FW, "src", "ui")
NM = os.environ.get("NODE_MODULES", "node_modules")
INTER = os.path.join(NM, "@fontsource", "inter", "files", "inter-latin-{}-normal.woff")
# The icons the screens use: name -> FontAwesome 5 code point. src/Icons.h is written from it.
ICONS = {
    "UP": 0xF062, "DOWN": 0xF063, "PREV": 0xF053, "NEXT": 0xF054, "PLUS": 0xF067, "MINUS": 0xF068, "DELETE": 0xF55A,
}
SYMBOLS = ",".join("0x%X" % c for c in ICONS.values())

# name: (weight, px, characters, icons)
ALL = "0x20-0x7E,0xC0-0xFF,0x2019"
FIGURES = "0x20,0x2D-0x2E,0x30-0x3A,0x41-0x5A,0x61-0x7A"   # and letters
HUGE = "0x2D,0x30-0x3A," + ",".join("0x%X" % ord(c) for c in sorted(set("RijdtDriving")))   # a time, and that it drives
FONTS = {
    "ui_font_body": (400, 18, ALL, True),
    "ui_font_bold": (600, 18, ALL, True),
    "ui_font_title": (700, 32, ALL, True),
    "ui_font_big": (700, 44, FIGURES, False),
    "ui_font_huge": (700, 62, HUGE, False),
    "ui_font_small": (600, 13, ALL, False),
}

MARKS = {"ui_cow": 26, "ui_cow_large": 132}   # px, with the room the tile has around it


def from_lvgl(*path):
    """A file of the LVGL version the firmware uses."""
    hits = glob.glob(os.path.join(FW, ".pio", "libdeps", "*", "lvgl", "scripts", *path))
    hits += glob.glob(os.path.join(ROOT, "build", "lvgl-*", "scripts", *path))
    if not hits:
        sys.exit(path[-1] + " not found: build the firmware once (pio run) so LVGL is fetched")
    return hits[0]


def fonts():
    conv = os.path.join(NM, ".bin", "lv_font_conv")
    for name, (weight, px, characters, symbols) in FONTS.items():
        cmd = [conv, "--bpp", "4", "--size", str(px), "--no-compress", "--format", "lvgl",
               "--font", INTER.format(weight), "-r", characters]
        if symbols:
            cmd += ["--font", from_lvgl("built_in_font", "FontAwesome5-Solid+Brands+Regular.woff"), "-r", SYMBOLS]
        path = os.path.join(OUT, name + ".c")
        cmd += ["--lv-include", "lvgl.h", "--lv-font-name", name, "-o", path]
        subprocess.check_call(cmd)
        # the converter writes its command line into the file: keep only the file names
        with open(path) as f:
            text = f.read()
        for arg in cmd:
            if os.path.isabs(arg):
                text = text.replace(arg, os.path.basename(arg))
        with open(path, "w") as f:
            f.write(text)
        print("wrote", name)


def icons():
    """src/Icons.h: each icon as a UTF-8 string, to put in any text of these fonts."""
    lines = ["// Made by firmware/make_ui_assets.py: the icons in the screen fonts (FontAwesome Free,",
             "// SIL OFL 1.1), as UTF-8 strings: text(ICON_UP \" Up\", ...).", "#pragma once"]
    for name, cp in ICONS.items():
        lines.append('#define ICON_%s "%s"' % (name, "".join("\\x%02X" % b for b in chr(cp).encode())))
    with open(os.path.join(FW, "src", "Icons.h"), "w") as f:
        f.write("\n".join(lines) + "\n")
    print("wrote Icons.h")


def mark():
    """The app's mark, in both sizes: how much of each pixel it covers."""
    svg = os.path.join(ROOT, "native", "iosApp", "App", "Assets.xcassets", "Cow.imageset", "cow.svg")
    for name, px in MARKS.items():
        with tempfile.TemporaryDirectory() as folder:
            png = os.path.join(folder, name + ".png")
            subprocess.check_call([os.path.join(NM, ".bin", "resvg-js-cli"), "--fit-width", str(px), svg, png])
            subprocess.check_call([sys.executable, from_lvgl("LVGLImage.py"), "--ofmt", "C", "--cf", "A8", "-o", OUT, png])
        print("wrote", name)


if __name__ == "__main__":
    os.makedirs(OUT, exist_ok=True)
    fonts()
    icons()
    mark()
