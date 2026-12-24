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
# translated by the "button.<word>" lines of lang/<code>.txt; "/" there: two lines (a space after the word here: one)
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
    ("spr_room_list", 3, 2048, 255, ""): [
        (602, 970, 72, 22, 1, 19, "Owned"),
        (518, 974, 80, 22, 1, 19, "Placed"),
    ],
    ("spr_edit_cmn", 4, 512, 255, "left"): [
        (2, 466, 248, 28, 2, 23, "Editing Options"),
        (570, 462, 126, 22, 1, 19, "Change Settings"),
    ],
    ("spr_edit_cmn", 4, 512, 0, "left"): [
        (1222, 490, 120, 20, 0, 19, "Password"),
    ],
    ("spr_edit_menu", 1, 1024, 255, ""): [            # a plain RGBA texture
        (378, 638, 104, 24, 3, 21, "CUSTOMIZE"),
        (2, 922, 164, 24, 1, 21, "START EDITING"),
        (330, 870, 150, 34, 1, 31, "Measure"),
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
        (498, 1930, 162, 26, 3, 23, "Edit Data"),
    ],
    ("spr_sel_pv", 4, 2048, 54, ""): [
        (1870, 1458, 160, 24, 1, 21, "Favorites"),        # the tab when it is not chosen
    ],
    ("spr_sel_pv", 4, 2048, 62, ""): [
        (666, 1930, 156, 24, 0, 20, "Edit Data"),         # its tab when it is not chosen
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
        (330, 938, 236, 24, 1, 23, "WATCH VIDEO"),
        (2, 938, 324, 24, 1, 23, "WATCH EDIT VIDEO"),
        (1830, 798, 180, 24, 1, 23, "Edit Play"),
        (1894, 106, 92, 16, 1, 15, "Current DP"),
    ],
    ("spr_sel_start", 3, 1024, 239, "left"): [
        (718, 822, 176, 26, 2, 24, "BONUS EVENT "),
        (1402, 914, 146, 20, 1, 19, "BUTTON SOUNDS "),
        (1934, 886, 58, 20, 1, 19, "SKIN"),
    ],
    ("spr_sel_start", 3, 1024, ORANGE, "left"): [
        (570, 938, 166, 22, 2, 20, "CLEAR GRADE"),
        (1238, 930, 160, 20, 1, 19, "HIGH SCORE"),
    ],
    ("spr_sel_record", 2, 1024, 0, "left"): [
        *((18, 246 + 40 * i, 356, 28 if i < 10 else 24, 3, 22, w) for i, w in enumerate((
            "Play Time", "Total DIVA Points", "Rhythm Game Clear %", "Gifts Given", "", "Modules Obtained",
            "Customization Items Obtained", "Skins Obtained", "Room Items Obtained", "Art Gallery Collected",
            "Titles Earned")) if w),
        (514, 646, 160, 24, 3, 22, "Overall"),
    ],
    ("spr_sel_record", 2, 1024, 0, ""): [             # above the columns of a song's records
        (870, 126, 106, 20, 2, 17, "High Score"),
        (750, 130, 114, 18, 2, 17, "Clear Grade"),
        (1882, 86, 154, 20, 2, 17, "Challenge Items"),
        (1986, 50, 48, 20, 1, 16, "Plays"),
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

# Words on a flat colour, in textures of format 11: the colour is drawn again with the word on it.
# Colours: Y, Cb, Cr, alpha.
GREEN, FADED, RED, WHITE = (110, 148, 58, 212), (118, 134, 105, 212), (34, 130, 200, 212), (240, 129, 126, 251)
CYAN, GREY, DARK = (194, 152, 35, 255), (144, 128, 128, 255), (0, 128, 128, 179)
# ... the ribbons across the pictures of the lists: (archive, texture, colour, word)
RIBBONS = [
    ("spr_room_list", 10, GREEN, "EMPTY"), ("spr_room_list", 11, GREEN, "EMPTY"),
    ("spr_cmn_listthmb00", 7, GREEN, "EMPTY"), ("spr_cmn_listthmb00", 8, FADED, "EMPTY"),
    ("spr_room_list", 12, RED, "SOLD OUT"), ("spr_room_list", 13, RED, "SOLD OUT"),
    ("spr_cmn_listthmb00", 9, RED, "SOLD OUT"),
]
# ... the editor's switch, twice: (texture, its size, x, y, w, h, colour, word)
SWITCH = [
    (0, 1024, 256, 704, 224, 80, 16, CYAN, "Position"), (0, 1024, 256, 832, 224, 72, 16, GREY, "Path"),
    (1, 512, 32, 32, 8, 80, 16, GREY, "Position"), (1, 512, 32, 160, 8, 72, 16, CYAN, "Path"),
]
# The bars "EMPTY" and "SOLD OUT" of the lists: a gradient, its colour every 20 px from x = first
# (archive, texture, its height, x in the sprite, y in the texture, w, first, colours, word)
BARS = [
    ("spr_room_list", 3, 2048, 402, 4, 212, 400, [(0, 113, 126, 147), (0, 125, 140, 149), (0, 136, 153, 150), (0, 148, 167, 152),
        (0, 160, 178, 154), (0, 171, 192, 155), (0, 182, 206, 157), (0, 191, 214, 158), (0, 203, 225, 159), (0, 211, 236, 161),
        (0, 217, 244, 162), (0, 224, 249, 162)], "EMPTY"),
    ("spr_shop_cmn", 1, 512, 402, 4, 212, 400, [(93, 0, 24, 143), (107, 0, 24, 146), (123, 0, 33, 148), (140, 0, 35, 150),
        (153, 0, 41, 152), (167, 0, 41, 154), (181, 0, 49, 156), (195, 0, 49, 158), (206, 0, 51, 159), (216, 0, 57, 161),
        (228, 0, 57, 162), (233, 0, 60, 163)], "SOLD OUT"),
]

# The headings of the records, on their gradient: x and y in the texture, (x in the heading, w, side, word)
HEADINGS = [
    (2, 202, [(0, 420, "left", "Play Info")]), (2, 402, [(0, 420, "left", "Collection Info")]),
    (486, 202, [(4, 416, "left", "Character Usage Count")]),
    (486, 402, [(0, 220, "left", "Average Grade Points"), (222, 56, "right", "(of"), (332, 104, "left", "Tracks)")]),
]
HEADING = [(195 + 2.7 * i, 252 + 0.15 * i, 255, 149 - 5.55 * i) for i in range(23)]


def bc4(px):
    """One channel (H, W) in blocks of 8 bytes, between the block's lowest and highest value."""
    H, W = px.shape
    b = px.reshape(H // 4, 4, W // 4, 4).transpose(0, 2, 1, 3).reshape(-1, 16)
    hi, lo = b.max(1).round(), b.min(1).round()
    k = np.rint((hi[:, None] - b) / np.maximum(hi - lo, 1)[:, None] * 7).clip(0, 7).astype(np.uint64)
    k = np.where(k == 0, 0, np.where(k == 7, 1, k + 1)).astype(np.uint64)       # 0 = highest, 1 = lowest, 2.. between
    out = np.zeros((len(b), 8), np.uint8)
    out[:, 0], out[:, 1] = hi, lo
    out[:, 2:] = (k << (3 * np.arange(16, dtype=np.uint64))).sum(1, dtype=np.uint64).astype("<u8").view(np.uint8).reshape(-1, 8)[:, :6]
    return out


def flat(name, tex, height, cells, a, ground, ink, levels=(0, 1), h=8):
    """Records for a word (coverage a, the whole texture) on a flat colour, in the runs (x, y, w) of 8x8 cells given.
    Format 11 has two levels: brightness and alpha, then the two colours at half the size."""
    out = b""
    for x, y, w in cells:
        t = a[y:y + h, x:x + w, None]
        c = np.array(ground) * (1 - t) + np.array(ink) * t
        half = c.reshape(h // 2, 2, w // 2, 2, 4).mean((1, 3))
        for level, px, k in ((0, c, (0, 3)), (1, half, (1, 2))):
            if level not in levels:
                continue
            s = 4 << level
            b = np.concatenate([bc4(px[::-1, :, i]) for i in k], 1)
            out += struct.pack(">32s5I", name, level << 16 | tex, x // s, (height - y - h) // s, w // s, h // s) + b.tobytes()
    return out


def bar(words, x, w, h, first, stops, font, top=5, foot=27, ink=(214, 215, 214)):
    """Words (x, w, side, text) on a gradient: DXT5 blocks from the bar's colour to the words'."""
    a = np.zeros((h, w))
    for x_, w_, side, text in words:
        t = alpha(text, w_ - 4, 26, top, foot, font, side)[:h, :w_] / 255
        a[:len(t), x_:x_ + t.shape[1]] = t
    g = np.array([[np.interp(x + i, first + 20 * np.arange(len(stops)), [s[k] for s in stops]) for k in range(4)] for i in range(w)])
    A = g[:, 3] * (1 - a) + 255 * a
    blocks = lambda p: p[::-1].reshape(h // 4, 4, w // 4, 4).transpose(0, 2, 1, 3).reshape(-1, 16)
    code = np.array([0, 2, 3, 1])[np.rint(blocks(a) * 3).astype(int)]           # 0 = the bar ... 1 = the word
    rgb = lambda c: (int(c[0]) >> 3) << 11 | (int(c[1]) >> 2) << 5 | int(c[2]) >> 3
    out = np.zeros((len(code), 16), np.uint8)
    out[:, :8] = bc4(A[::-1])
    out[:, 8:10] = np.tile(np.array([rgb(g[i:i + 4].mean(0)) for i in range(0, w, 4)], "<u2").view(np.uint8).reshape(-1, 2), (h // 4, 1))
    out[:, 10:12] = np.frombuffer(struct.pack("<H", rgb(ink)), np.uint8)
    out[:, 12:] = (code.astype(np.uint32) << (2 * np.arange(16, dtype=np.uint32))).sum(1, dtype=np.uint32).astype("<u4").view(np.uint8).reshape(-1, 4)
    return out.tobytes()


def ribbon(text, font):
    """The coverage of a word rising across a 512x256 texture, as the game's ribbons (x + y = 260 is their middle)."""
    x0, y0, x1, y1 = font.getbbox(text, anchor="ls")
    cap = -font.getbbox("H", anchor="ls")[1]
    k = min(30 / cap, 40 / (y1 - y0))
    im = Image.new("L", (x1 - x0, y1 - y0))
    ImageDraw.Draw(im).text((-x0, -y0), text, 255, font, "ls")
    im = im.resize((round(min((x1 - x0) * k * 0.92, 196) * 4), round((y1 - y0) * k * 4)), Image.LANCZOS)
    big = Image.new("L", (1200, 1200))
    big.paste(im, ((1200 - im.width) // 2, (1200 - im.height) // 2))
    big = big.rotate(45, Image.BICUBIC).resize((300, 300), Image.BOX)
    out = Image.new("L", (512, 256))
    out.paste(big, (159 - 150, 101 - 150))
    return np.asarray(out, np.float32) / 255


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
                text = words.get(word.rstrip())
                if not text:
                    continue
                if word[-1] == " ":
                    text = text.replace("-/", "-").replace("/", "" if font is sc else " ")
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
                n += 1
                show.append((ink, a, lang))
                if name == "spr_edit_menu":
                    data += struct.pack(">32s5I", f"{lang}:{name}.spr".encode(), tex, (x - 2) // 4, height - y + 2 - H, W // 4, H)
                    data += px[::-1].round().astype(np.uint8).tobytes()
                    continue
                b = np.frombuffer(dxt5(px[::-1]), np.uint8).reshape(-1, 16).copy()
                r, g, l = ink if ink == ORANGE else (ink,) * 3      # one colour
                b[:, 8:12] = np.frombuffer(struct.pack("<H", r >> 3 << 11 | g >> 2 << 5 | l >> 3) * 2, np.uint8)
                b[:, 12:16] = 0
                by = height // 4 - (y - 2) // 4 - H // 4
                data += struct.pack(">32s5I", f"{lang}:{name}.spr".encode(), tex, (x - 2) // 4, by, W // 4, H // 4) + b.tobytes()
    cells = []                                       # of a ribbon: whole ones between its white edges
    for y in range(0, 184, 8):
        xs = [x for x in range(0, 264, 8) if x + y >= 213 and x + y + 14 <= 308]
        cells.append((xs[0], y, 8 * len(xs)))
    foot = [(80, 184, 32)]                           # the S of SOLD OUT ends just above the name's plate
    for lang, (words, font) in langs.items():
        drawn = {w: ribbon(words[w], font) for w in ("EMPTY", "SOLD OUT") if words.get(w)}
        for name, tex, ground, word in RIBBONS:
            if word in drawn:
                data += flat(f"{lang}:{name}.spr".encode(), tex, 256, cells, drawn[word], ground, WHITE)
                if tex in (9, 12):
                    data += flat(f"{lang}:{name}.spr".encode(), tex, 256, foot, drawn[word], ground, WHITE)
                elif tex == 13:                      # lower, the plate's tab is there already
                    data += flat(f"{lang}:{name}.spr".encode(), tex, 256, [(92, 184, 8)], drawn[word], ground, WHITE, (0,), 4)
                n += 1
        for tex, W, H, x, y, w, h, ink, word in SWITCH:
            if words.get(word):
                a = np.zeros((H, W), np.float32)
                t = alpha(words[word], w - 4, h - 4, -1, 12, font, "") / 255
                a[y:y + h, x:x + w] = t[:h, :w]
                data += flat(f"{lang}:spr_edit_cmn.spr".encode(), tex, H, [(x, y + i, w) for i in range(0, h, 8)], a, DARK, ink)
                n += 1
        for name, tex, H, x, y, w, first, stops, word in BARS:
            if words.get(word):
                for word_, x_, w_, h_ in (([(0, w, "right", words[word])], x, w, 32), ([], x + w, 8, 16)):      # past the word: the end of the English one
                    data += struct.pack(">32s5I", f"{lang}:{name}.spr".encode(), tex, (x_ + 2) // 4, (H - y - h_) // 4, w_ // 4, h_ // 4)
                    data += bar(word_, x_, w_, h_, first, stops, font)
                n += 1
        for x, y, places in HEADINGS:                # 7 rows of blocks, between the edges
            if all(words.get(p[-1]) for p in places):
                data += struct.pack(">32s5I", f"{lang}:spr_sel_record.spr".encode(), 2, (x + 22) // 4, (1024 - y - 30) // 4, 110, 7)
                data += bar([(*p[:3], words[p[3]]) for p in places], 22, 440, 28, 22, HEADING, font, 6, 20, (0, 0, 0))
                n += len(places)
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
