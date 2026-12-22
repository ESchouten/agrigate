"""Makes the fonts and the pictures of the buttons' screens, for LVGL.

The output (src/ui/) is committed, so a build needs none of this. Run it again only to change a font, a
size, an icon or a picture (needs Chrome or Chromium, numpy and Pillow):

    npm install lv_font_conv@1.5.3 @fontsource/inter@5.1.1 three@0.170.0      # once, in any folder
    NODE_MODULES=<that folder>/node_modules CHROME=<chrome> python3 firmware/make_ui_assets.py [fonts|art]

Fonts: Inter (SIL Open Font License 1.1, rsms/inter), ASCII and the accented letters of western
Europe, plus the FontAwesome Free icons (SIL OFL 1.1, as LVGL ships them) listed in
ICONS; src/Icons.h names them for the code. 4 bits per pixel (anti-aliased).

Pictures: the robot of art/robot.html, taken as ART says, in the screen's own colours (RGB565, dithered).
They stay in flash: drawing one takes no memory.
"""
import base64
import concurrent.futures
import glob
import hashlib
import io
import os
import re
import subprocess
import sys

FW = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(FW, "src", "ui")
NM = os.environ.get("NODE_MODULES", "node_modules")
INTER = os.path.join(NM, "@fontsource", "inter", "files", "inter-latin-{}-normal.woff")
# The icons the screens use: name -> FontAwesome 5 code point. src/Icons.h is written from it.
ICONS = {
    "OK": 0xF00C, "WARNING": 0xF071, "PLAY": 0xF04B, "STOP": 0xF04D, "BATTERY": 0xF240, "UP": 0xF062, "DOWN": 0xF063,
    "PREV": 0xF053, "NEXT": 0xF054, "PLUS": 0xF067, "MINUS": 0xF068, "DELETE": 0xF55A,
}
SYMBOLS = ",".join("0x%X" % c for c in ICONS.values())

# name: (weight, px, characters, icons); weight None = icons only
ALL, ASCII = "0x20-0x7E,0xC0-0xFF", "0x20-0x7E"
FIGURES = "0x20,0x2D-0x2E,0x30-0x3A,0x41-0x5A,0x61-0x7A"   # and letters
FONTS = {
    "ui_font_body": (400, 18, ALL, True),
    "ui_font_bold": (600, 18, ALL, True),
    "ui_font_title": (700, 26, ALL, True),
    "ui_font_big": (700, 44, FIGURES, False),
    "ui_font_small": (600, 13, ASCII, False),
    "ui_font_icon": (None, 40, None, True),
}

# The pictures of a robot that stands [how], w * h large at the top left of the screen, fading into the background
# next to words and above keys. With cuts (x, y, w, h: more of [how]) it is an array: the whole one, and then the
# parts of it that go over that.
BLACK = (255 / 31, 255 * 2 / 63, 255 / 31)   # ui::kBg, as the screen shows it
FULL, FILM, LEFT, RIGHT, AHEAD, BACK = (320, 150), (100, 50, 220, 98), (0, 30, 44, 60), (88, 30, 44, 60), (44, 0, 44, 24), (44, 88, 44, 26)
BESIDE = {"left": 60, "right": 0, "bottom": 26}
ALONE = {"left": 0, "right": 16, "bottom": 10}
HAND = "turn=180&far=4.6&high=7.6&at=.1&wide=33&shine=1.1&lamp=2.6"
MOTORS = [(LEFT, "left=1"), (RIGHT, "right=1"), (AHEAD, "to=ahead"), (BACK, "to=back")]
ART = {
    "home": (FULL, BESIDE, "x=1.5&at=.5", []),
    "asks": (FULL, BESIDE, "light=ffad1f&pool=2.2&turn=-38&x=1.65&at=.55", []),
    "wrong": ((320, 120), BESIDE, "light=ff2a3c&pool=2.4&turn=-30&x=2.55&z=-1.2&at=.35", []),
    "drives": (FULL, BESIDE, "light=26e07a&pool=2.6&turn=-24&x=1.55&z=.5&high=1.7&at=.55",   # and the floor that goes by, until it looks the same again
               [(FILM, "driven=%g" % (i / 8)) for i in range(8)]),
    "hand": ((132, 114), ALONE, HAND, MOTORS),
    "hand_drives": ((132, 114), ALONE, HAND + "&light=26e07a&pool=2", MOTORS),
}


def awesome():
    """FontAwesome as shipped with the LVGL version the firmware uses."""
    hits = glob.glob(os.path.join(FW, ".pio", "libdeps", "*", "lvgl", "scripts", "built_in_font",
                                  "FontAwesome5-Solid+Brands+Regular.woff"))
    hits += glob.glob(os.path.join(os.path.dirname(FW), "build", "lvgl-*", "scripts", "built_in_font",
                                   "FontAwesome5-Solid+Brands+Regular.woff"))
    if not hits:
        sys.exit("FontAwesome not found: build the firmware once (pio run) so LVGL is fetched")
    return hits[0]


def fonts():
    conv = os.path.join(NM, ".bin", "lv_font_conv")
    for name, (weight, px, characters, symbols) in FONTS.items():
        cmd = [conv, "--bpp", "4", "--size", str(px), "--no-compress", "--format", "lvgl"]
        if weight:
            cmd += ["--font", INTER.format(weight), "-r", characters]
        if symbols:
            cmd += ["--font", awesome(), "-r", SYMBOLS]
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
             "// SIL OFL 1.1), as UTF-8 strings: text(ICON_OK \" Done\", ...).", "#pragma once"]
    for name, cp in ICONS.items():
        lines.append('#define ICON_%s "%s"' % (name, "".join("\\x%02X" % b for b in chr(cp).encode())))
    with open(os.path.join(FW, "src", "Icons.h"), "w") as f:
        f.write("\n".join(lines) + "\n")
    print("wrote Icons.h")


def photo(size, how, fade):
    """The robot as [how] says, as an array of RGB."""
    import numpy as np
    from PIL import Image
    w, h = size
    page = "file://%s?three=file://%s&w=%d&h=%d&%s" % (os.path.join(FW, "art", "robot.html"), os.path.abspath(os.path.join(NM, "three")), 4 * w, 4 * h, how)
    dom = subprocess.run([os.environ.get("CHROME", "chromium"), "--headless", "--no-sandbox", "--allow-file-access-from-files", "--use-angle=swiftshader",
                          "--enable-unsafe-swiftshader", "--virtual-time-budget=20000", "--dump-dom", page], check=True, capture_output=True, text=True).stdout
    png = base64.b64decode(re.search(r"data:image/png;base64,([^\"]+)", dom)[1])
    seen = np.asarray(Image.open(io.BytesIO(png)).convert("RGB").resize(size, Image.LANCZOS), float)

    def ease(x):
        x = np.clip(x, 0, 1)
        return x * x * (3 - 2 * x)
    x, y = np.arange(w)[None, :, None], np.arange(h)[:, None, None]
    keep = ease((h - y) / fade["bottom"])
    if fade["left"]:
        keep = keep * (.25 + .75 * ease((x - fade["left"]) / 110))
    if fade["right"]:
        keep = keep * ease((w - x) / fade["right"]) * ease((x + 1) / fade["right"])
    return BLACK + (seen - BLACK) * keep


def rgb565(seen):
    """In the 65 thousand colours of the screen: a fixed pattern hides the steps between them."""
    import numpy as np
    pattern = (np.array([[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]]) + .5) / 16
    h, w, _ = seen.shape
    most = np.array([31, 63, 31])
    c = np.clip(np.floor(seen / 255 * most + np.tile(pattern, (h // 4 + 1, w // 4 + 1))[:h, :w, None]), 0, most).astype("<u2")
    return (c[..., 0] << 11 | c[..., 1] << 5 | c[..., 2]).tobytes()


def art():
    """src/ui/ui_art.c.565 (the pixels), ui_art.c (what is where in it) and Art.h."""
    def one(name, cut, how):
        size, fade, stands, _ = ART[name]
        x, y, w, h = cut or (0, 0, *size)
        return x, y, w, h, rgb565(photo(size, stands + how, fade)[y:y + h, x:x + w])
    made = "// Made by firmware/make_ui_assets.py: the robot of art/robot.html on the screens.\n"
    header = [made + "#pragma once", '#include "lvgl.h"', "", "typedef struct {", "  int16_t x, y;   // where it goes on the screen", "  lv_image_dsc_t image;", "} Art;", "",
              "#ifdef __cplusplus", 'extern "C" {', "#endif"]
    code = [made + '#include "Art.h"', "",
            '__asm__(".section .rodata.ui_art,\\"a\\"\\n.balign 4\\nui_art_pixels: .incbin \\"" __FILE__ ".565\\"\\n.previous");', "extern const uint8_t ui_art_pixels[];",
            "#define ART(x, y, width, height, at) \\", "  {x, y, {.header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB565, .w = width, .h = height, .stride = 2 * width}, \\",
            "          .data_size = 2 * width * height, .data = ui_art_pixels + at}}"]
    pixels = b""
    with concurrent.futures.ThreadPoolExecutor(4) as pool:
        for name, pictures in [(name, [pool.submit(one, name, cut, how) for cut, how in [(None, "")] + [(cut, "&" + more) for cut, more in a[3]]]) for name, a in ART.items()]:
            header.append("extern const Art ui_art_%s[%d];" % (name, len(pictures)))
            code.append("const Art ui_art_%s[] = {" % name)
            for picture in pictures:
                *place, data = picture.result()
                code.append("  ART(%d, %d, %d, %d, %d)," % (*place, len(pixels)))
                pixels += data
            code.append("};")
    header += ["#ifdef __cplusplus", "}", "#endif"]
    code.append("// %s" % hashlib.sha256(pixels).hexdigest())   # so that a build notices other pixels
    with open(os.path.join(OUT, "ui_art.c.565"), "wb") as f:
        f.write(pixels)
    for path, lines in (("Art.h", header), ("ui_art.c", code)):
        with open(os.path.join(OUT, path), "w") as f:
            f.write("\n".join(lines) + "\n")
    print("wrote the pictures: %d KB" % (len(pixels) // 1024))


if __name__ == "__main__":
    os.makedirs(OUT, exist_ok=True)
    which = sys.argv[1:] or ["fonts", "art"]
    if "fonts" in which:
        fonts()
        icons()
    if "art" in which:
        art()
