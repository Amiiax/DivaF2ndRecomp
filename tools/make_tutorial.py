"""The tutorials' blackboard in the other languages (Language option, F1 menu).

The board's sentences are pictures in the game (spr_gam_pv700.farc and
spr_gam_pv741.farc). This draws ours (the "board." lines of lang/<code>.txt), in
the same style and at the same places, into lang/tutorial.bin, which is embedded
in the exe; port/mods.cpp writes them over the English ones in the player's own
copy of the texture. The file holds our drawings and positions only, nothing of
the game's pictures.

lang/tutorial.bin: "TBFR", BE u32 size, then zlib data, a list of
  name[32] ("<language>:" + the .spr inside the archive), BE u32 texture, bx, by,
  bw, bh (4x4 blocks, in the texture's own row order: bottom first), then the
  letters alone: bw * bh DXT5 colour words. The outline and the shadow are made
  from them by expand(), here and in port/mods.cpp (the same whole numbers).
  "<language>:square", x, y, w, h, 0: where the EXTREME tutorial's square button
  is written, for tools/make_button_icons.py.

Usage: python tools/make_tutorial.py FONT.ttf KR.ttf SC.ttf AR.ttf HE.ttf TH.ttf HI.ttf
  (the fonts of tools/make_buttons.py)
"""
import io
import re
import struct
import sys
import zlib
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont

from shape import SCRIPT, words as shaped

ROOT = Path(__file__).resolve().parent.parent
SS = 4                      # supersampling
PITCH, BASE = 64, 41        # line height, first baseline (px)
GREEN = (0, 48, 0)          # the outline
BLUR = (2, 7, 17, 31, 45, 52, 45, 31, 17, 7, 2)      # the shadow, sums to 256
HEADER = 60                 # rows kept above the text: the "LINKED STAR TARGETS" label
SIZES = {("spr_gam_pv700.spr", 0): 2048, ("spr_gam_pv700.spr", 1): 1024, ("spr_gam_pv700.spr", 2): 1024,
         ("spr_gam_pv700.spr", 3): 256, ("spr_gam_pv741.spr", 1): 2048, ("spr_gam_pv741.spr", 2): 256}   # heights

# (texture, x, y, w, h, words[, rows kept]). words: the "board.<words>" line of lang/<code>.txt,
# or the arrow that stands for a button's name.
PV700 = [
    (1, 2, 442, 806, 185, "0"),
    (1, 814, 442, 732, 183, "1"),
    (2, 2, 190, 722, 183, "2"),
    (2, 2, 2, 722, 183, "2"),
    (0, 1922, 238, 119, 55, "→"),
    (0, 1798, 1186, 111, 50, "↓"),
    (0, 1914, 1186, 92, 49, "←"),
    (0, 1982, 898, 58, 44, "↑"),
    (1, 2, 190, 808, 248, "8"),
    (2, 2, 566, 708, 183, "9"),
    (1, 2, 2, 821, 183, "10"),
    (1, 2, 818, 749, 177, "11"),
    (0, 938, 1378, 807, 187, "12"),
    (1, 758, 818, 726, 177, "13"),
    (0, 2, 734, 951, 253, "14", HEADER),
    (0, 1514, 994, 484, 187, "15"),
    (0, 946, 994, 563, 253, "16", HEADER),
    (1, 814, 190, 635, 248, "17", HEADER),
    (3, 2, 2, 647, 252, "18", HEADER),
    (0, 938, 1570, 382, 52, "19"),
    (0, 2, 1378, 932, 243, "20"),
    (0, 2, 1810, 846, 116, "21"),
    (0, 946, 1254, 624, 119, "22"),
    (0, 854, 1810, 617, 113, "23"),
    (2, 2, 754, 700, 122, "24"),
    (2, 2, 378, 712, 184, "25"),
    (1, 2, 634, 804, 178, "26"),
    (1, 830, 2, 813, 184, "27"),
    (1, 810, 634, 787, 178, "28"),
    (0, 2, 1626, 852, 179, "29"),
    (0, 858, 1626, 852, 179, "29"),
]
PV741 = [
    (1, 882, 1718, 820, 183, "x0"),
    (1, 1286, 298, 722, 183, "x1"),
    (1, 2, 1718, 873, 183, "x2"),
    (1, 778, 1906, 696, 116, "x3"),
    (1, 2, 1466, 969, 119, "x4"),
    (1, 1286, 1294, 754, 113, "x5"),
    (2, 2, 2, 809, 185, "x6"),
    (1, 978, 1466, 879, 119, "x7"),
    (1, 1286, 1170, 721, 119, "x8"),
    (1, 1286, 918, 645, 121, "x9"),
    (1, 1286, 734, 662, 178, "x10"),
    (1, 898, 1590, 799, 121, "x11"),
    (1, 1286, 486, 723, 178, "x12"),
    (1, 2, 1590, 892, 121, "x13"),
    (1, 1286, 670, 718, 57, "x14"),
    (1, 1478, 1906, 472, 55, "x15"),
    (1, 1286, 1046, 741, 119, "x16"),
    (1, 2, 1906, 769, 121, "x17"),
    (1, 1862, 1490, 175, 49, "x18"),
]
# Rows with a button's symbol, drawn by the game in the gaps: (sprite, row) -> [(x0, x1)] of the texts.
GAPS = {(2, 0): [(0, 284), (384, 722)], (2, 1): [(80, 380)], (3, 0): [(0, 284), (384, 722)], (3, 1): [(108, 406)],
        (9, 0): [(0, 212), (304, 628)], (11, 0): [(0, 212), (316, 749)]}


def draw(w, h, rows, top, font, big):
    """The letters of the sentences: 0 .. 3 for each pixel of the sprite plus its 2 px margin; the square button's box."""
    W, H = (w + 4 + 3) // 4 * 4, (h + 4 + 3) // 4 * 4
    fill, square = Image.new("L", (W * SS, H * SS)), None
    for i, row in enumerate(rows):
        for x0, x1, text in row:
            arrow = text in "→↓←↑"                 # stands for a word: bigger, against the text before it
            f = big if arrow else font
            box = f.getbbox(text, anchor="ls", stroke_width=3 * SS)
            tw, room = box[2] - box[0], (x1 - x0) * SS
            k = min(0.86, room / tw)               # the game's letters are narrow
            if k < 0.68:
                print(f"  narrow ({k:.2f}): {text}")
            t = Image.new("L", (tw, 90 * SS))
            ImageDraw.Draw(t).text((-box[0], 60 * SS), text, 255, f, "ls")
            t = t.resize((max(1, int(tw * k)), t.height), Image.LANCZOS)
            # next to a symbol's gap: against it; else centred
            side = 0 if arrow else 0.5 if len(row) == 1 or (x0 > 0 and x1 < w) else 1 if x0 == 0 else 0
            at = (int((2 + x0) * SS + (room - t.width) * side), (2 + top + BASE + PITCH * i - 60) * SS)
            fill.paste(255, at, t)
            if "□" in text:
                c = f.getbbox("□", anchor="ls")
                left = (f.getlength(text[:text.index("□")]) + c[0] - box[0]) * k + at[0]
                square = [round(v / SS) for v in (left, at[1] + 60 * SS + c[1], (c[2] - c[0]) * k, c[3] - c[1])]
    return np.rint(np.asarray(fill.resize((W, H), Image.BOX), np.float32) / 85).astype(np.int64), square


def pack(fill):
    """The DXT5 colour words of the letters (3 = white ... 0 = the outline's green)."""
    H, W = fill.shape
    c = np.array([1, 3, 2, 0])[fill].reshape(H // 4, 4, W // 4, 4).transpose(0, 2, 1, 3).reshape(-1, 16)
    return (c << (2 * np.arange(16))).sum(1).astype("<u4").tobytes()


def expand(words, bw, bh):
    """bw x bh DXT5 blocks from the letters: 3 px of outline and a soft shadow (expand_board in port/mods.cpp)."""
    c = (np.frombuffer(words, "<u4").astype(np.int64)[:, None] >> (2 * np.arange(16))) & 3
    fill = np.array([255, 0, 170, 85])[c].reshape(bh, bw, 4, 4).transpose(0, 2, 1, 3).reshape(bh * 4, bw * 4)
    H, W = fill.shape
    pad = np.pad(fill, 5)
    edge = np.zeros_like(fill)
    for dy in range(-3, 4):
        for dx in range(-3, 4):
            if dx * dx + dy * dy <= 10:
                part = pad[5 + dy:5 + dy + H, 5 + dx:5 + dx + W]
                edge = np.maximum(edge, part if dx * dx + dy * dy < 10 else part * 86 >> 8)
    soft = np.pad(edge, ((5 + 2, 5), (5 + 2, 5)))         # the shadow: 2 px right and down
    soft = sum(k * soft[:, i:i + W] for i, k in enumerate(BLUR)) >> 8
    soft = np.vstack([soft[4:], np.zeros((4, W), np.int64)])      # rows are bottom first: down is up
    soft = sum(k * soft[i:i + H] for i, k in enumerate(BLUR)) >> 8
    alpha = np.maximum(edge, soft * 115 >> 8)
    a = ((255 - alpha) * 7 + 127) // 255                  # 0 = opaque ... 7 = clear
    a = np.array([0, 2, 3, 4, 5, 6, 7, 1], np.uint64)[a].reshape(bh, 4, bw, 4).transpose(0, 2, 1, 3).reshape(-1, 16)
    out = np.zeros((bw * bh, 16), np.uint8)
    out[:, 0] = 255
    out[:, 2:8] = (a << (3 * np.arange(16, dtype=np.uint64))).sum(1, dtype=np.uint64).astype("<u8").view(np.uint8).reshape(-1, 8)[:, :6]
    out[:, 8:12] = np.frombuffer(struct.pack("<HH", 0xFFFF, (GREEN[1] >> 2) << 5), np.uint8)
    out[:, 12:16] = np.frombuffer(words, np.uint8).reshape(-1, 4)
    return out.tobytes()


def dxt5(px):
    """DXT5 with fixed ends (white - outline green, alpha 255 - 0): all this text needs."""
    H, W, _ = px.shape
    b = px.reshape(H // 4, 4, W // 4, 4, 4).transpose(0, 2, 1, 3, 4).reshape(-1, 16, 4)
    a = np.rint((255 - b[..., 3]) / 255 * 7).astype(np.uint64)      # 0 = opaque ... 7 = clear
    a = np.where(a == 0, 0, np.where(a == 7, 1, a + 1)).astype(np.uint64)
    c = np.rint((255 - b[..., 0]) / 255 * 3).astype(np.uint64)      # 0 = white ... 3 = green
    c = np.array([0, 2, 3, 1], np.uint64)[c]
    n = np.arange(16, dtype=np.uint64)
    abits, cbits = (a << (3 * n)).sum(1, dtype=np.uint64), (c << (2 * n)).sum(1, dtype=np.uint64)
    out = np.zeros((len(b), 16), np.uint8)
    out[:, 0] = 255
    out[:, 2:8] = abits.astype("<u8").view(np.uint8).reshape(-1, 8)[:, :6]
    out[:, 8:12] = np.frombuffer(struct.pack("<HH", 0xFFFF, (GREEN[1] >> 2) << 5), np.uint8)
    out[:, 12:16] = cbits.astype("<u8").view(np.uint8).reshape(-1, 8)[:, :4]
    return out.tobytes()


def records():
    """lang/tutorial.bin's list: (language, name, five numbers, words)."""
    b, p = zlib.decompress((ROOT / "lang" / "tutorial.bin").read_bytes()[8:]), 0
    while p < len(b):
        n = struct.unpack(">5I", b[p + 32:p + 52])
        end = p + 52 + n[3] * n[4] * 4
        yield (*b[p:p + 32].rstrip(b"\0").decode().split(":"), n, b[p + 52:end])
        p = end


def main():
    round_, kr, sc = ([ImageFont.truetype(p, size * SS) for size in (46, 58)] for p in sys.argv[1:4])
    for f in (kr[0], sc[0]):
        f.set_variation_by_axes([500])
    data = b""
    for path in sorted((ROOT / "lang").glob("*.txt")):
        code, words = path.stem, dict(re.findall(r"^board\.(\w+)\t(.*?)\r?$", path.read_text(encoding="utf-8"), re.M))
        if not words:
            continue
        print(code)
        font = {"ko": kr, "zh": sc, "zhs": sc}.get(code, round_)[0]
        if code in SCRIPT:
            font, words = shaped(code, words, sys.argv[4 + list(SCRIPT).index(code)], sys.argv[1])
            font = ImageFont.truetype(io.BytesIO(font), 46 * SS)
        absent = bytes(font.getmask("\U0010fffe"))
        for c in set("".join(words.values())) - set(" |_"):
            assert bytes(font.getmask(c)) != absent, f"not in the font: {code} {c}"
        for name, sprites in (("spr_gam_pv700.spr", PV700), ("spr_gam_pv741.spr", PV741)):
            used = []
            for n, (tex, x, y, w, h, key, *keep) in enumerate(sprites):
                assert x % 4 == 2 and y % 4 == 2, (name, x, y)
                rows = []
                for i, line in enumerate(words.get(key, key).split("|")):
                    at = GAPS.get((n, i), [(0, w)]) if sprites is PV700 else [(0, w)]
                    parts = line.split("_")
                    assert len(parts) == len(at), (code, key, line)
                    rows.append([(*a, t.strip()) for a, t in zip(at, parts)])
                top = keep[0] if keep else 0
                fill, square = draw(w, h, rows, top, font, round_[1])
                fill = fill[top:]
                bw, bh, bx, row = fill.shape[1] // 4, fill.shape[0] // 4, (x - 2) // 4, (y - 2 + top) // 4
                for t, a, b, c, d in used:              # two sentences never share a block
                    assert t != tex or bx >= a + c or a >= bx + bw or row >= b + d or b >= row + bh, (name, x, y)
                used.append((tex, bx, row, bw, bh))
                data += struct.pack(">32s5I", f"{code}:{name}".encode(), tex, bx, SIZES[name, tex] // 4 - row - bh, bw, bh) + pack(fill[::-1])
                if square:
                    data += struct.pack(">32s5I", f"{code}:square".encode(), x - 2 + square[0], y - 2 + square[1], square[2], square[3], 0)
    out = ROOT / "lang" / "tutorial.bin"
    out.write_bytes(b"TBFR" + struct.pack(">I", len(data)) + zlib.compress(data, 9))
    print(f"{out}: {out.stat().st_size} bytes ({len(data)} unpacked)")


if __name__ == "__main__":
    main()
