"""Buttons and screen titles that are pictures in the game, in the other languages.

Draws our words at the places of the English ones into lang/buttons.bin, which
is embedded in the exe; port/mods.cpp writes them into the player's own copy of
the textures. Our drawings and positions only, nothing of the game's pictures.
Same format as lang/tutorial_fr.bin (see make_tutorial_fr.py), each name with
its language in front: "fr:spr_gam_win.spr".

Usage: python tools/make_buttons.py FONT.ttf KR.ttf SC.ttf [--preview FILE.png]
  (Pillow, numpy; fonts used, SIL OFL: M PLUS Rounded 1c Medium,
  Noto Sans KR for "ko", Noto Sans SC for "zh" and "zhs")
"""
import re
import struct
import sys
import zlib

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

from make_font import languages
from make_tutorial_fr import ROOT, dxt5

SS = 8
ORANGE = (255, 196, 41)
# (archive, texture, its height, colour, side the words stand on): (x, y, w, h, top and foot of the capitals, word);
# translated by the "button.<word>" lines of lang/<code>.txt; "/" there: two lines
SHEETS = {
    ("spr_gam_win", 4, 512, 255, ""): [
        (826, 110, 46, 24, 1, 22, "Yes"),
        (438, 310, 34, 24, 1, 23, "No"),
        (626, 110, 194, 24, 1, 22, "Return to Game"),
        (266, 390, 64, 28, 0, 22, "Retry"),
        (2, 390, 258, 28, 1, 23, "Return to Song Select"),
    ],
    ("spr_shop_cmn", 1, 512, 255, ""): [
        (794, 2, 48, 28, 1, 23, "Buy"),
        (862, 2, 84, 24, 1, 23, "Cancel"),
        (550, 114, 100, 20, 0, 18, "Purchased"),      # how many to buy, in fact
        (950, 2, 72, 24, 2, 20, "Owned"),
    ],
    ("spr_cmn_listthmb00", 3, 512, 255, ""): [
        (306, 82, 72, 22, 1, 19, "Owned"),
    ],
    ("spr_sel_shopsw", 0, 512, 255, ""): [
        (2, 330, 276, 30, 3, 23, "Modules/Customization Items"),
        (282, 330, 128, 26, 2, 22, "Room Items"),
        (902, 2, 66, 28, 2, 22, "Skins"),
    ],
    ("spr_rslt_menu", 5, 2048, 255, ""): [
        (394, 1678, 56, 24, 2, 21, "BACK"),
        (822, 1618, 70, 24, 2, 21, "RETRY"),
        (898, 1614, 70, 24, 2, 21, "GRAPH"),
    ],
    ("spr_sel_pv", 4, 2048, 255, ""): [
        (1362, 1914, 124, 22, 2, 20, "WATCH VIDEO"),
        (1938, 1306, 104, 22, 2, 20, "CUSTOMIZE"),
        (966, 1922, 128, 22, 2, 20, "UNLOCKABLES"),
        (1938, 1334, 84, 24, 1, 23, "PLAY"),
        (1938, 1362, 58, 22, 2, 20, "SORT"),
        (1938, 834, 86, 20, 1, 18, "DEFAULT"),
        (1994, 1682, 52, 20, 1, 18, "NAME"),
        (1994, 1706, 48, 20, 1, 18, "DIFF"),
        (1958, 1902, 76, 20, 1, 18, "CLEARS"),
        (1718, 546, 164, 26, 3, 23, "Favorites"),
    ],
    ("spr_sel_pv", 4, 2048, 54, ""): [
        (1870, 1458, 160, 24, 1, 21, "Favorites"),        # the tab when it is not chosen
    ],
    ("spr_sel_pv", 4, 2048, 0, "right"): [
        (1906, 1654, 138, 22, 1, 17, "High Score:"),
        (1614, 1910, 170, 20, 1, 17, "Times Cleared:"),
    ],
    ("spr_sel_pvsw", 0, 512, 255, ""): [
        (902, 2, 106, 30, 3, 23, "Edit Play"),
        (2, 330, 142, 30, 3, 23, "Rhythm Game"),
        (902, 38, 88, 26, 1, 21, "Tutorial"),
    ],
    ("spr_sel_start", 3, 1024, 255, ""): [
        (1738, 802, 86, 26, 2, 24, "PLAY"),
        (1734, 234, 80, 42, 2, 18, "BUTTON SOUNDS"),
        (1598, 234, 130, 42, 2, 18, "RHYTHM GAME ITEMS"),
        (1818, 234, 66, 42, 2, 18, "BONUS EVENT"),
    ],
    ("spr_sel_start", 3, 1024, ORANGE, "left"): [
        (570, 938, 166, 22, 2, 20, "CLEAR GRADE"),
        (1238, 930, 160, 20, 1, 19, "HIGH SCORE"),
    ],
    ("spr_cmn_info", 2, 512, 0, "left"): [
        (2, 114, 228, 30, 1, 28, "Unlockables"),
        (322, 2, 160, 30, 1, 28, "Network"),
        (2, 150, 192, 30, 1, 28, "Edit Mode"),
        (2, 74, 258, 34, 1, 28, "Rhythm Game"),
        (2, 466, 104, 30, 1, 28, "Home"),
        (298, 38, 194, 30, 1, 28, "Customize"),
        (322, 226, 108, 32, 1, 28, "Other"),
        (178, 186, 150, 36, 1, 28, "Options"),
        (198, 150, 154, 30, 1, 28, "Records"),
        (334, 186, 96, 34, 1, 28, "Shop"),
        (2, 38, 292, 32, 2, 29, "Alarm Clock"),
        (266, 74, 214, 34, 1, 28, "Art Gallery"),
        (2, 2, 314, 30, 1, 28, "Kitchen Timer"),
    ],
    ("spr_cmn_info", 3, 128, 0, "left"): [
        (2, 2, 80, 34, 1, 28, "Play"),
    ],
}

# The names of the cubes of the Home menu (spr_sel_home), each a plain RGBA texture 64 high:
# (texture, w, h, top and foot of the capitals, colour, shadow, word)
HOME = [
    (45, 196, 44, 7, 30, (240, 23, 225), (177, 54, 158), "Edit Mode"),
    (46, 164, 44, 7, 30, (145, 27, 255), (94, 51, 128), "Network"),
    (47, 116, 48, 8, 31, (0, 192, 154), (48, 154, 83), "Other"),
    (48, 160, 44, 7, 30, (25, 139, 227), (48, 106, 154), "Records"),
    (50, 92, 48, 7, 30, (255, 0, 81), (255, 90, 90), "Play"),
    (51, 108, 48, 7, 30, (164, 234, 65), (48, 111, 64), "Shop"),
]


def home(text, w, h, top, foot, ink, shade, font):
    """The word in its colour, a white edge around it and a soft shadow; RGBA."""
    a = np.zeros((h, w), np.float32)
    t = alpha(text, w - 12, h - 8, top - 2, foot - 2, font, "") / 255
    a[:t.shape[0], 4:4 + t.shape[1]] = t
    edge = np.max([np.roll(a, (round(2.4 * np.sin(k * np.pi / 8)), round(2.4 * np.cos(k * np.pi / 8))), (0, 1)) for k in range(16)], 0)
    edge = np.maximum(edge, a)
    soft = Image.fromarray((np.roll(edge, (2, 2), (0, 1)) * 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(1.6))
    s = np.asarray(soft, np.float32) / 255 * 0.7 * (1 - edge)
    out = edge + s
    word = np.array(ink) * a[..., None] + 255 * (1 - a[..., None])
    rgb = (word * edge[..., None] + np.array(shade) * s[..., None]) / np.maximum(out, 1e-3)[..., None]
    rgb[out < 1 / 255] = shade
    return np.dstack((rgb, out * 255)).round().clip(0, 255).astype(np.uint8)


def alpha(text, w, h, top, foot, font, side):
    """The word's coverage, capitals from top to foot, centred or on a side, in whole 4x4 blocks with the 2 px margin."""
    W, H = (w + 5) // 4 * 4, (h + 5) // 4 * 4
    cap = -font.getbbox("H", anchor="ls")[1]
    x0, y0, x1, y1 = font.getbbox(text, anchor="ls")
    ky = min((foot - top) / cap, h / (y1 - y0))       # accents and tails stay inside
    kx = min(ky * 0.92, (w - 2) / (x1 - x0))
    if kx < ky * 0.62:
        print(f"  narrow ({kx / ky:.2f}): {text}")
    im = Image.new("L", (x1 - x0, y1 - y0))
    ImageDraw.Draw(im).text((-x0, -y0), text, 255, font, "ls")
    im = im.resize((round((x1 - x0) * kx * SS), round((y1 - y0) * ky * SS)), Image.LANCZOS)
    out = Image.new("L", (W * SS, H * SS))
    y = max(0, min(round((foot + y0 * ky) * SS), h * SS - im.height))
    out.paste(im, (2 * SS + {"left": SS, "right": (w - 1) * SS - im.width}.get(side, (w * SS - im.width) // 2), 2 * SS + y))
    return np.asarray(out.resize((W, H), Image.BOX), np.float32)


def main():
    round_, kr, sc = (ImageFont.truetype(p, 200) for p in sys.argv[1:4])
    for f in (kr, sc):
        f.set_variation_by_axes([500])
    langs = {c: (dict(re.findall(r"^button\.(.*?)\t(.*?)\r?$", raw, re.M)), {"ko": kr, "zh": sc, "zhs": sc}.get(c, round_))
             for c, raw in languages().items()}
    for words, font in langs.values():                   # a letter the font lacks would vanish silently
        absent = bytes(font.getmask("\U0010fffe"))
        for c in set("".join(words.values())) - {" ", "/"}:
            assert bytes(font.getmask(c)) != absent, f"not in the font: {c}"
    data, n, show = b"", 0, []
    for (name, tex, height, ink, side), places in SHEETS.items():
        for x, y, w, h, top, foot, word in places:
            assert x % 4 == 2 and y % 4 == 2, (name, x, y)
            for lang, (words, font) in langs.items():
                text = words.get(word)
                if not text:
                    continue
                one, _, two = text.partition("/") if h > 40 else (text, "", "")
                if two:
                    one, two = (alpha(t, w, 20, top, foot, font, side) for t in (one, two))     # 22 px apart, as the game's
                    a = np.zeros(((h + 5) // 4 * 4, one.shape[1]), np.float32)
                    a[:24] = one
                    a[22:] = np.maximum(a[22:], two[:len(a) - 22])
                elif h > 40:                         # one line where the game has two: in the middle
                    a = alpha(one, w, h, 12, 30, font, side)
                else:
                    a = alpha(one, w, h, top, foot, font, side)
                H, W = a.shape
                px = np.full((H, W, 4), 255, np.float32)
                px[..., 3] = a
                b = np.frombuffer(dxt5(px[::-1]), np.uint8).reshape(-1, 16).copy()
                r, g, l = ink if ink == ORANGE else (ink,) * 3      # one colour
                b[:, 8:12] = np.frombuffer(struct.pack("<H", r >> 3 << 11 | g >> 2 << 5 | l >> 3) * 2, np.uint8)
                b[:, 12:16] = 0
                by = height // 4 - (y - 2) // 4 - H // 4
                data += struct.pack(">32s5I", f"{lang}:{name}.spr".encode(), tex, (x - 2) // 4, by, W // 4, H // 4) + b.tobytes()
                n += 1
                show.append((ink, a, lang))
    homes = []
    for tex, w, h, top, foot, ink, shade, word in HOME:
        for lang, (words, font) in langs.items():
            if words.get(word):
                px = home(words[word], w, h, top, foot, ink, shade, font)
                data += struct.pack(">32s5I", f"{lang}:spr_sel_home.spr".encode(), tex, 0, 64 - h, w // 4, h) + px[::-1].tobytes()
                n += 1
                homes.append((px, list(langs).index(lang), tex - 45))
    if "--preview" in sys.argv:
        sheet = Image.new("RGB", (1400, 1250), (170, 200, 230))
        for px, c, r in homes:
            m = Image.fromarray(px)
            sheet.paste(m, (r * 200, c * 50), m)
        sheet.save(sys.argv[-1] + ".home.png")
        sheet = Image.new("RGB", (len(langs) * 330, 40 * (len(show) // len(langs) + 4)), (70, 90, 110))
        row, last = 0, -1
        for ink, a, lang in show:
            c = list(langs).index(lang)
            row, last = row + (c <= last), c
            m = Image.fromarray(a.astype(np.uint8))
            sheet.paste(ink if ink == ORANGE else (ink,) * 3, (c * 330 + 4, row * 40 + 2), m)
        sheet.save(sys.argv[-1])
    out = ROOT / "lang" / "buttons.bin"
    out.write_bytes(b"TBFR" + struct.pack(">I", len(data)) + zlib.compress(data, 9))
    print(f"{out}: {n} words, {out.stat().st_size} bytes ({len(data)} unpacked)")


if __name__ == "__main__":
    main()
