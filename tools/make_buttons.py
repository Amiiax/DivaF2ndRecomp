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
from PIL import Image, ImageDraw, ImageFont

from make_font import languages
from make_tutorial_fr import ROOT, dxt5

SS = 8
# (archive, texture, its height, white or black): (x, y, w, h, top and foot of the capitals, word); translated by the "button.<word>" lines of lang/<code>.txt
SHEETS = {
    ("spr_gam_win", 4, 512, 255): [
        (826, 110, 46, 24, 1, 22, "Yes"),
        (438, 310, 34, 24, 1, 23, "No"),
        (626, 110, 194, 24, 1, 22, "Return to Game"),
        (266, 390, 64, 28, 0, 22, "Retry"),
        (2, 390, 258, 28, 1, 23, "Return to Song Select"),
    ],
    ("spr_shop_cmn", 1, 512, 255): [
        (794, 2, 48, 28, 1, 23, "Buy"),
        (862, 2, 84, 24, 1, 23, "Cancel"),
        (550, 114, 100, 20, 0, 18, "Purchased"),
    ],
    ("spr_rslt_menu", 5, 2048, 255): [
        (394, 1678, 56, 24, 2, 21, "BACK"),
        (822, 1618, 70, 24, 2, 21, "RETRY"),
        (898, 1614, 70, 24, 2, 21, "GRAPH"),
    ],
    ("spr_sel_pv", 4, 2048, 255): [
        (1362, 1914, 124, 22, 2, 20, "WATCH VIDEO"),
        (1938, 1306, 104, 22, 2, 20, "CUSTOMIZE"),
        (966, 1922, 128, 22, 2, 20, "UNLOCKABLES"),
        (1938, 1334, 84, 24, 1, 23, "PLAY"),
    ],
    ("spr_cmn_info", 2, 512, 0): [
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
    ("spr_cmn_info", 3, 128, 0): [
        (2, 2, 80, 34, 1, 28, "Play"),
    ],
}


def alpha(text, w, h, top, foot, font, left):
    """The word's coverage, capitals from top to foot, centred or on the left, in whole 4x4 blocks with the 2 px margin."""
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
    out.paste(im, (2 * SS + (SS if left else (w * SS - im.width) // 2), 2 * SS + y))
    return np.asarray(out.resize((W, H), Image.BOX), np.float32)


def main():
    round_, kr, sc = (ImageFont.truetype(p, 200) for p in sys.argv[1:4])
    for f in (kr, sc):
        f.set_variation_by_axes([500])
    langs = {c: (dict(re.findall(r"^button\.(.*?)\t(.*?)\r?$", raw, re.M)), {"ko": kr, "zh": sc, "zhs": sc}.get(c, round_))
             for c, raw in languages().items()}
    for words, font in langs.values():                   # a letter the font lacks would vanish silently
        absent = bytes(font.getmask("\U0010fffe"))
        for c in set("".join(words.values())) - {" "}:
            assert bytes(font.getmask(c)) != absent, f"not in the font: {c}"
    data, n, show = b"", 0, []
    for (name, tex, height, ink), places in SHEETS.items():
        for x, y, w, h, top, foot, word in places:
            assert x % 4 == 2 and y % 4 == 2, (name, x, y)
            for lang, (words, font) in langs.items():
                text = words.get(word)
                if not text:
                    continue
                a = alpha(text, w, h, top, foot, font, not ink)
                H, W = a.shape
                px = np.full((H, W, 4), 255, np.float32)
                px[..., 3] = a
                b = np.frombuffer(dxt5(px[::-1]), np.uint8).reshape(-1, 16).copy()
                b[:, 8:12] = 255 if ink else 0       # one colour
                b[:, 12:16] = 0
                by = height // 4 - (y - 2) // 4 - H // 4
                data += struct.pack(">32s5I", f"{lang}:{name}.spr".encode(), tex, (x - 2) // 4, by, W // 4, H // 4) + b.tobytes()
                n += 1
                show.append((ink, a, lang))
    if len(sys.argv) > 3 and sys.argv[2] == "--preview":
        sheet = Image.new("RGB", (len(langs) * 330, 40 * (len(show) // len(langs) + 4)), (70, 90, 110))
        row, last = 0, -1
        for ink, a, lang in show:
            c = list(langs).index(lang)
            row, last = row + (c <= last), c
            m = Image.fromarray(a.astype(np.uint8))
            sheet.paste((ink,) * 3, (c * 330 + 4, row * 40 + 2), m)
        sheet.save(sys.argv[3])
    out = ROOT / "lang" / "buttons.bin"
    out.write_bytes(b"TBFR" + struct.pack(">I", len(data)) + zlib.compress(data, 9))
    print(f"{out}: {n} words, {out.stat().st_size} bytes ({len(data)} unpacked)")


if __name__ == "__main__":
    main()
