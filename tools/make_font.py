"""Letters the game's 24 px font lacks, for the languages that need some.

Reads lang/<code>.txt, finds the characters that are not in the game's own font
table, draws them into lang/font.bin (embedded in the exe) and lists them in the
file's "letters" line; port/mods.cpp lays them over the font's last rows, in the
player's own copy. Our drawings and positions only, nothing of the game's font.
Same format as lang/buttons.bin (see make_buttons.py).

Arabic, Hebrew, Thai and Hindi: the game's texts go into lang/shaped/<code>.txt, in
cells drawn here (tools/shape.py).

Usage: python tools/make_font.py CODE.ttf KR.ttf SC.ttf MONO.ttf CASCADIA.ttf THAI.ttf DEVANAGARI.ttf [--preview FILE.png]
  (Pillow, numpy, pycryptodome; the game extracted in game/. Fonts used, SIL OFL:
  M PLUS 1 Code, Noto Sans KR, Noto Sans SC, JetBrains Mono)
"""
import re
import struct
import sys
import zlib

import numpy as np
from Crypto.Cipher import AES
from PIL import Image, ImageDraw, ImageFont

from hd_textures import FARC_KEY, farc_entries, psarc_files
from make_tutorial import ROOT, dxt5
from shape import SCRIPT, cells

COLS, ROWS, CELL, HEIGHT = 157, 78, 26, 2048      # as in port/mods.cpp
SS = 8


# The game has these, about one and a half times as heavy as its other letters: drawn
# too, all of them wherever a text uses one (the player types Edit titles).
HEAVY = set("ÀÁÂÃÄÅÆÇÈÉÊËÌÍÎÏÑÒÓÔÕÖØÙÚÛÜÝß")


def game_letters():
    files, read = psarc_files(ROOT / "game/PS3_GAME/USRDIR/rom/data.psarc")
    entry = next(e for n, e in files if n.endswith("fontmap_fnm.farc"))
    d = dict(farc_entries(read(entry), AES.new(FARC_KEY, AES.MODE_ECB)))["fontmap.fnm"]
    count, at = struct.unpack(">2I", d[0x94:0x9C])
    return {chr(struct.unpack(">H", d[at + 8 * i:at + 8 * i + 2])[0]) for i in range(count)}


def languages():
    """code -> text of lang/<code>.txt, in the order of CMakeLists.txt."""
    cmake = (ROOT / "port/CMakeLists.txt").read_text(encoding="utf-8")
    codes = re.search(r"foreach\(_code ([a-z_ ]+)\)", cmake).group(1).split()
    return {c: (ROOT / "lang" / f"{c}.txt").read_bytes().decode("utf-8") for c in codes}


def greek(c):
    return 0x370 <= ord(c) < 0x400


def narrow(c):
    return ord(c) < 0x1100 or 0x1E00 <= ord(c) < 0x2000


def cell(c, fonts):
    """One 26x26 cell. The game's own: baseline under row 19, narrow letters 12 px wide."""
    n = CELL * SS
    im = Image.new("L", (n, n))
    d = ImageDraw.Draw(im)
    code, mono, wide = fonts[0], fonts[3], fonts[2 if 0x4E00 <= ord(c) < 0xA000 or ord(c) < 0xAC00 else 1]
    if not narrow(c):
        d.text((n // 2 - SS // 2, 21 * SS), c, 255, wide, "ms")
    else:
        kx, font = 1, code
        if bytes(code.getmask(c)) == bytes(code.getmask("\U0010fffe")):    # Cyrillic, Greek
            kx, font = 12 * SS / mono.getlength("n"), mono
            if bytes(mono.getmask(c)) == bytes(mono.getmask("\U0010fffe")):
                raise SystemExit(f"no font has {c} (U+{ord(c):04X})")
        x0, y0, x1, y1 = font.getbbox(c, anchor="ls")
        g = Image.new("L", (x1 - x0, y1 - y0))
        ImageDraw.Draw(g).text((-x0, -y0), c, 255, font, "ls")
        top = max(0, 20 * SS + y0)                       # two accents on a capital, or a long tail: a little flatter
        foot = min(n, 20 * SS + y1)
        im.paste(g.resize((round(g.width * kx), foot - top), Image.LANCZOS), (max(0, round(x0 * kx)), top))
    return np.asarray(im.resize((CELL, CELL), Image.BOX), np.float32)


def main():
    fonts = [ImageFont.truetype(p, 24 * SS) for p in sys.argv[1:5]]
    fonts[0].set_variation_by_axes([340])           # as heavy as the letters of the game
    for f, size, weight in ((1, 22, 350), (2, 23, 400), (3, 23, 260)):
        fonts[f] = ImageFont.truetype(sys.argv[1 + f], size * SS)
        fonts[f].set_variation_by_axes([weight])
    have, data, show = game_letters(), b"", []
    for code, raw in languages().items():
        text = [l.split("\t", 1)[1] for l in raw.splitlines() if re.match(r"(\d+|room\.\d+|\S+\.\d+\.name|edit\.[^\t]+)\t", l)]
        new = {c for c in "".join(text) if c not in have and not 0xE000 <= ord(c) < 0xF900}
        if any(map(greek, new)):                         # the game's Greek is slanted maths signs: drawn too
            new |= set(filter(greek, "".join(text)))
        if HEAVY & set("".join(text)) and code not in SCRIPT:
            new |= HEAVY
        new, drawn = sorted(new), None
        if code in SCRIPT:
            shaped, drawn = cells(code, text, sys.argv[{"th": 6, "hi": 7}.get(code, 5)])
            new = [chr(0x3400 + i) for i in range(len(drawn))]
            absent = {c for s in shaped.values() for c in s} - have - set(new)
            assert all(0xE000 <= ord(c) < 0xF900 for c in absent), f"{code}: not in the game's font: {absent}"
        raw = re.sub(r"letters\t.*\r?\n", "", raw)
        if new:
            raw = re.sub(r"(name\t.*?(\r?\n))", lambda m: f"{m[1]}letters\t{''.join(new)}{m[2]}", raw, count=1)
            rows = -(-len(new) // (2 * COLS)) * 2
            cols = min(len(new) + 1 & ~1, COLS + 1)      # an even number of cells: whole 4x4 blocks
            px = np.zeros((rows * CELL, cols * CELL), np.float32)
            for k, c in enumerate(new):
                y, x = divmod(k, COLS)
                px[y * CELL:y * CELL + CELL, x * CELL:x * CELL + CELL] = drawn[k] if drawn else cell(c, fonts)
            px = px[:, :4096]
            show.append(px[:, :1560])
            H, W = px.shape
            rgba = np.full((H, W, 4), 255, np.float32)
            rgba[..., 3] = px
            b = np.frombuffer(dxt5(rgba[::-1]), np.uint8).reshape(-1, 16).copy()
            b[:, 8:12], b[:, 12:16] = 255, 0             # white
            by = (HEIGHT - ROWS * CELL) // 4
            data += struct.pack(">32s5I", f"{code}:spr_fnt_24.spr".encode(), 0, 0, by, W // 4, H // 4) + b.tobytes()
            print(f"{code}: {len(new)} letters, {rows} rows")
        if drawn:                                        # the text stays readable, the game gets the cells
            lines = [l.split("\t", 1) for l in raw.splitlines() if re.match(r"(name|letters|\d+|room\.\d+|\S+\.\d+\.name|edit\.[^\t]+)\t", l)]
            (ROOT / "lang/shaped").mkdir(exist_ok=True)
            (ROOT / "lang/shaped" / f"{code}.txt").write_bytes(
                (f"# Made by tools/make_font.py from lang/{code}.txt: do not edit.\n" + "".join(f"{k}\t{shaped.get(v, v)}\n" for k, v in lines)).encode("utf-8"))
            raw = re.sub(r"letters\t.*\r?\n", "", raw)
        (ROOT / "lang" / f"{code}.txt").write_bytes(raw.encode("utf-8"))
    if "--preview" in sys.argv and show:
        im = Image.new("L", (1560, sum(len(p) for p in show)))
        y = 0
        for p in show:
            im.paste(Image.fromarray(p.astype(np.uint8)), (0, y))
            y += len(p)
        im.save(sys.argv[-1])
    out = ROOT / "lang" / "font.bin"
    out.write_bytes(b"TBFR" + struct.pack(">I", len(data)) + zlib.compress(data, 9))
    print(f"{out}: {out.stat().st_size} bytes ({len(data)} unpacked)")


if __name__ == "__main__":
    main()
