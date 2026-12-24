"""Xbox button icons for the "Button icons" option (F1 menu).

Two outputs, both committed:
  assets/button_icons_xbox.png  the icons, upright, made from Kenney's "Input
                                Prompts" (CC0), downloaded here once.
  port/button_icons_table.h     where the game's PlayStation symbols sit: the
                                key of each texture holding some (as the
                                renderer computes it, see hd_key in
                                rsx_d3d12_backend.c) and, for each symbol, its
                                rectangle and the icon that replaces it.
The port paints the icons over those rectangles when the texture is uploaded
(port/button_icons.cpp). The table holds positions and checksums only, nothing
of the game's pictures.

Usage: python tools/make_button_icons.py            (icons only: Pillow, numpy)
       python tools/make_button_icons.py --table    (also the table: needs the
                                                     game in game\\ and pycryptodome)
"""
import argparse
import os
import re
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

ROOT = Path(__file__).resolve().parent.parent
CELL = 128          # one round icon; a pill is two cells wide
SS = 4              # supersampling (the glows)

NAVY = (38, 41, 82)
WHITE = (255, 255, 255)

# Icons, in atlas order: (name, cells wide). Notes: note_* the flying note,
# nlong_* the second press of a hold, tgt_* the target, tlong_* a hold's
# target; sdw_*/wht_* the shadow and the flash under a note. Text icons (the
# "x: OK" prompts): face_*, the shoulders, sticks, Menu and View.
# Each icon is one CELL square.
ICONS = ([(f"note_{b}", 1) for b in "ABXY"] + [(f"nlong_{b}", 1) for b in "ABXY"] +
         [(f"tgt_{b}", 1) for b in "ABXY"] + [(f"tlong_{b}", 1) for b in "ABXY"] +
         [(f"sdw_{b}", 1) for b in "ABXY"] + [(f"wht_{b}", 1) for b in "ABXY"] +
         [(f"face_{b}", 1) for b in "ABXY"] +
         [("LB", 1), ("RB", 1), ("LT", 1), ("RT", 1), ("LS", 1), ("RS", 1), ("menu", 1), ("view", 1)] +
         [(f"brd_{b}", 1) for b in "ABXY"] + [("chalk_B", 1), ("disc_B", 1), ("blank", 1)] +
         [(f"hold_{b}_{half}", 1) for b in "YBAX" for half in "tb"])
COLS = 8


# --------------------------------------------------------------------------
# The icons: Kenney's "Input Prompts" (CC0, kenney.nl), Xbox Series, 128 px.
# --------------------------------------------------------------------------
KENNEY = {
    "name": "Kenney Input Prompts 1.5 (CC0)",
    "url": "https://opengameart.org/sites/default/files/kenney_input-prompts_1.zip",
    "sha256": "9e192e9cd572b1bb87c18960074cae7f4ea40b68341423aacdd78506080ade0e",
}
KENNEY_DIR = "Xbox Series/Double/"


def kenney_icons():
    """{file name: RGBA image} of the pack's Xbox Series icons (downloaded once
    into toolchain/kenney, checked by SHA-256)."""
    import hashlib
    import urllib.request
    import zipfile
    z = ROOT / "toolchain" / "kenney" / "kenney_input-prompts.zip"
    if not z.is_file() or hashlib.sha256(z.read_bytes()).hexdigest() != KENNEY["sha256"]:
        z.parent.mkdir(parents=True, exist_ok=True)
        print(f"Downloading {KENNEY['name']}...", flush=True)
        with urllib.request.urlopen(KENNEY["url"], timeout=60) as r:
            z.write_bytes(r.read())
        if hashlib.sha256(z.read_bytes()).hexdigest() != KENNEY["sha256"]:
            z.unlink()
            raise SystemExit("The icon pack did not download correctly. Try again.")
    out = {}
    with zipfile.ZipFile(z) as zf:
        for n in zf.namelist():
            if n.startswith(KENNEY_DIR) and n.endswith(".png"):
                import io
                out[n[len(KENNEY_DIR):-4]] = Image.open(io.BytesIO(zf.read(n))).convert("RGBA")
    return out


def tint(im, color):
    t = Image.new("RGBA", im.size, color + (0,))
    t.putalpha(im.getchannel("A"))
    return t


def solid(im):
    """The icon's silhouette with its holes (the letters) filled: a mask."""
    m = im.getchannel("A").point(lambda v: 255 if v >= 128 else 0)
    w, h = m.size
    big = Image.new("L", (w + 2, h + 2), 0)
    big.paste(m, (1, 1))
    ImageDraw.floodfill(big, (0, 0), 128)
    inside = big.crop((1, 1, w + 1, h + 1)).point(lambda v: 0 if v == 128 else 255)
    return Image.fromarray(np.maximum(np.asarray(inside), np.asarray(im.getchannel("A"))))


def under(mask, color):
    return tint(Image.merge("RGBA", (mask,) * 4), color)


# The notes, drawn like Mega Mix+ on PC draws its Xbox notes: the letter
# itself is the note, as the PlayStation symbol is (A, B, X, Y in the Xbox
# colours). Note: the letter in its colour with a gloss, a dark edge and a
# white rim. Target: the letter dark blue with a white rim and a dark edge;
# a hold's target has a band of the note's colour inside. Second press of a
# hold: the letter grey. Shadow and flash: the letter's silhouette, blurred.
# The arrow notes, their targets and the targets' hands are recoloured to the
# same colours (RECOLOR). The letters are drawn here (LETTER_SHAPES), with
# square corners, the rims too.
NOTE_COLORS = {"A": (96, 214, 0), "B": (255, 36, 36), "X": (0, 159, 235), "Y": (254, 181, 4)}
EDGE = (22, 24, 40)
BIG = 4


# The letters: drawn here as polygons, square-cut like Mega Mix+'s (units of
# a 100-high letter; holes are drawn in black after the shape).
def _arc(cx, cy, r, a0, a1, n=16):
    import math
    return [(cx + r * math.cos(math.radians(a0 + (a1 - a0) * k / n)),
             cy + r * math.sin(math.radians(a0 + (a1 - a0) * k / n))) for k in range(n + 1)]


LETTER_SHAPES = {
    "A": ([(0, 100), (33, 0), (67, 0), (100, 100), (71, 100), (66, 84), (34, 84), (29, 100)],
          [[(40, 59), (60, 59), (50, 28)]]),
    # B, as Mega Mix+ draws it: blocky and wide, the right corners round with a
    # small notch between them, two wide holes with round right ends, a thick
    # middle bar
    "B": ([(0, 0), (70, 0)] + _arc(70, 22, 22, -90, 0) + [(92, 34), (87, 47), (87, 51), (94, 62)] +
          _arc(72, 78, 22, 0, 90) + [(0, 100)],
          [[(27, 20), (61, 20)] + _arc(61, 25, 5, -90, 0) + _arc(61, 33, 5, 0, 90) + [(27, 38)],
           [(27, 58), (63, 58)] + _arc(63, 64, 6, -90, 0) + _arc(63, 74, 6, 0, 90) + [(27, 80)]]),
    "X": ([(0, 0), (31, 0), (50, 29), (69, 0), (100, 0), (66, 50), (100, 100), (69, 100), (50, 71),
           (31, 100), (0, 100), (34, 50)], []),
    "Y": ([(0, 0), (31, 0), (50, 33), (69, 0), (100, 0), (64, 57), (64, 100), (36, 100), (36, 57)], []),
}
UNIT = 2                # pixels per letter unit: letters 200 px high


def _morph(mask, r, grow_it):
    """Grow (or shrink) by r pixels with corners half round, half square: a
    square max filter for part of r, a round one (blur + threshold) for the rest."""
    m = mask.point(lambda v: 255 if v >= 128 else 0)
    if not grow_it:
        m = Image.fromarray((255 - np.asarray(m)).astype(np.uint8))
    sq = int(round(r * 0.4))
    for _ in range(sq):
        m = m.filter(ImageFilter.MaxFilter(3))
    rr = r - sq
    if rr > 0:
        a = np.asarray(m.filter(ImageFilter.GaussianBlur(rr / 2.05)), np.float32)
        m = Image.fromarray(np.where(a > 5, 255, 0).astype(np.uint8))
    if not grow_it:
        m = Image.fromarray((255 - np.asarray(m)).astype(np.uint8))
    return m.filter(ImageFilter.GaussianBlur(0.7))


def grow(mask, r):
    return mask if r <= 0 else _morph(mask, r, True)


def shrink(mask, r):
    return mask if r <= 0 else _morph(mask, r, False)


def letter_mask(b):
    """The letter b, UNIT pixels a unit, on a canvas with room around it."""
    outer, holes = LETTER_SHAPES[b]
    ss, pad = 4, 40 * BIG
    size = (100 * UNIT + 2 * pad, 100 * UNIT + 2 * pad)
    big = Image.new("L", (size[0] * ss, size[1] * ss), 0)
    d = ImageDraw.Draw(big)
    pt = lambda p: ((pad + p[0] * UNIT) * ss, (pad + p[1] * UNIT) * ss)
    d.polygon([pt(p) for p in outer], fill=255)
    for h in holes:
        d.polygon([pt(p) for p in h], fill=0)
    m = big.resize(size, Image.LANCZOS)
    # a little thinner (B and Y less so: bolder strokes), the outer corners a little round
    return grow(shrink(m, (2.5 if b in "BY" else 4) * UNIT), 1.5 * UNIT)


def layer_of(mask, color):
    return tint(Image.merge("RGBA", (mask,) * 4), color)


def ring(outer, inner):
    return Image.fromarray(np.clip(np.asarray(outer, np.int16) - np.asarray(inner, np.int16), 0, 255).astype(np.uint8))


def fade(mask, r, alpha):
    """A soft halo r pixels wide around the mask, fading outwards."""
    g = grow(mask, r * 0.4).filter(ImageFilter.GaussianBlur(r * 0.45))
    return Image.fromarray((np.asarray(g, np.float32) * alpha).astype(np.uint8))


def offset(mask, dx, dy):
    out = Image.new("L", mask.size, 0)
    out.paste(mask, (int(dx), int(dy)))
    return out


# The targets' white halo: (width in letter units, strength). The letters are
# placed by their size with the halo they had first (HALO_PLACE), so a wider
# halo leaves them the same size in the game.
HALO = (14, 0.95)
HALO_PLACE = (9, 0.85)


def letter_note(kind, b, halo=HALO):
    """Drawn like the game's own cross (spr_gam_cmn, *_BATSU*), at the letter's
    shape. Sizes in letter units (the letter is 100 high, UNIT px each)."""
    L = letter_mask(b)
    u = UNIT
    col = NOTE_COLORS[b]
    im = Image.new("RGBA", L.size, (0, 0, 0, 0))
    if kind in ("sdw", "wht"):
        m = grow(L, 5 * u).filter(ImageFilter.GaussianBlur(4 * u))
        return layer_of(m, WHITE if kind == "wht" else (0, 0, 0))
    if kind == "brd":       # in the sentences of the tutorials' blackboard: white, a dark green edge
        im.alpha_composite(layer_of(grow(L, 7 * u), (0, 48, 0)))
        im.alpha_composite(layer_of(L, WHITE))
        return im
    if kind == "chalk":     # the same, over the board of the Play menu's picture
        im.alpha_composite(layer_of(solid(layer_of(grow(L, 26 * u), WHITE)), (17, 66, 17)))
        im.alpha_composite(layer_of(L, WHITE))
        return im
    if kind == "note":
        # the cross: a dark drop shadow down-right, a thin black edge, the
        # colour lighter at the top, a gloss over the upper part
        edge = grow(L, 3 * u)
        im.alpha_composite(layer_of(Image.fromarray((np.asarray(offset(edge, 5 * u, 6 * u), np.float32) * 0.45).astype(np.uint8)), (10, 10, 30)))
        im.alpha_composite(layer_of(edge, (8, 10, 20)))
        light = tuple(int(c + (255 - c) * 0.55) for c in col)
        a = np.asarray(L)
        ys = np.nonzero(a.max(1) > 0)[0]
        y0, y1 = ys[0], ys[-1]
        t = np.clip((np.arange(a.shape[0]) - y0) / max(1, y1 - y0), 0, 1)[:, None]
        g = np.zeros(a.shape + (4,), np.uint8)
        for c in range(3):
            g[:, :, c] = (light[c] * (1 - t) + col[c] * t).astype(np.uint8)
        g[:, :, 3] = a
        im.alpha_composite(Image.fromarray(g, "RGBA"))
        inner = np.asarray(shrink(L, 4 * u), np.float32)
        hl = np.zeros_like(inner)
        yy, xx = np.mgrid[0:a.shape[0], 0:a.shape[1]]
        hl[(yy - y0) + (xx - xx.mean()) * 0.25 < (y1 - y0) * 0.38] = 1
        gl = Image.fromarray((inner * hl * 0.40).astype(np.uint8)).filter(ImageFilter.GaussianBlur(u))
        im.alpha_composite(layer_of(gl, WHITE))
    elif kind == "nlong":
        # second press of a hold: a grey core, a thin white outline, nothing between
        im.alpha_composite(layer_of(ring(grow(L, 4.5 * u), grow(L, 1.2 * u)), WHITE))
        im.alpha_composite(layer_of(shrink(L, 4.5 * u), (170, 172, 180)))
    else:
        # target: dark blue, a thin white line, a white halo fading outwards;
        # a hold's target: a band of the note's colour inside a dark line
        im.alpha_composite(layer_of(fade(grow(L, 2.5 * u), halo[0] * u, halo[1]), WHITE))
        im.alpha_composite(layer_of(grow(L, 2.5 * u), WHITE))
        if kind == "tlong":
            if b == "B":    # smaller holes in the middle
                full = solid(layer_of(L, NAVY))
                holes = shrink(ring(full, L), 3 * u)
                L = ring(full, holes)
            # the letter's holes (A, B) filled: no see-through in the middle
            im.alpha_composite(layer_of(solid(layer_of(L, NAVY)), NAVY))
            im.alpha_composite(layer_of(grow(L, 1 * u), EDGE))
            im.alpha_composite(layer_of(L, col))
            im.alpha_composite(layer_of(shrink(L, 6 * u), NAVY))
        else:
            im.alpha_composite(layer_of(L, NAVY))
    return im


# The hold notes on the tutorials' board (SPR_GAM_PV700_C12_IMG, 488 x 180): four
# columns, each kept as a top and a bottom half to fit the atlas' cells, size for size.
HOLD = (122, 90)


def hold_note(name):
    """Half of a hold note: its trail, bent like the game's, and a target at each end."""
    _, b, half = name.split("_")
    w, h = HOLD[0], 2 * HOLD[1]
    im = Image.new("RGBA", (w * SS, h * SS), (0, 0, 0, 0))
    (x0, y0), (x1, y1), (x2, y2) = (32, 146), (38, 68), (90, 34)
    path = [((1 - t) ** 2 * x0 + 2 * t * (1 - t) * x1 + t * t * x2, (1 - t) ** 2 * y0 + 2 * t * (1 - t) * y1 + t * t * y2)
            for t in (i / 200 for i in range(24, 177))]        # its ends hidden by the letters
    col = NOTE_COLORS[b]
    for r, c in ((17, (205, 205, 215)), (14.5, NAVY), (8.5, col), (3.5, tuple(v + (255 - v) // 2 for v in col))):
        d = ImageDraw.Draw(im)
        for x, y in path:
            d.ellipse([(x - r) * SS, (y - r) * SS, (x + r) * SS, (y + r) * SS], fill=c + (255,))
    letter = letter_note("tgt", b, (4, 0.8))
    letter = Image.alpha_composite(under(solid(letter), NAVY), letter)
    letter = letter.crop(drawn_box(letter)).resize((58 * SS, 54 * SS), Image.LANCZOS)
    for x, y in ((x0, y0), (x2, y2)):
        im.alpha_composite(letter, (int((x - 29) * SS), int((y - 27) * SS)))
    top = 0 if half == "t" else HOLD[1]
    return im.resize((w, h), Image.LANCZOS).crop((0, top, w, top + HOLD[1]))


def compose(name, k, halo=HALO):
    """One icon, from the pack's pictures."""
    if name == "blank":        # clears a place, for icons laid OVER it
        return Image.new("RGBA", (CELL, CELL), (0, 0, 0, 0))
    if name == "disc_B":       # the head of the small hold note in the sound options
        im = Image.new("RGBA", (400, 400), (0, 0, 0, 0))
        ImageDraw.Draw(im).ellipse([20, 20, 380, 380], fill=NAVY + (255,))
        letter = layer_of(letter_mask("B"), WHITE)
        letter = letter.crop(drawn_box(letter)).resize((210, 210), Image.LANCZOS)
        im.alpha_composite(letter, (98, 95))
        return im
    kind, _, b = name.partition("_")
    if kind in ("note", "nlong", "tgt", "tlong", "sdw", "wht", "brd", "chalk"):
        return letter_note(kind, b, halo)
    src = {"face": f"xbox_button_color_{b.lower()}", "LB": "xbox_lb", "RB": "xbox_rb", "LT": "xbox_lt",
           "RT": "xbox_rt", "LS": "xbox_ls", "RS": "xbox_rs", "menu": "xbox_button_menu",
           "view": "xbox_button_view"}[kind]
    top = k[src]                  # prompt icons: the letters show a dark fill
    im = under(solid(top), (34, 36, 52))
    im.alpha_composite(top)
    return im


def drawn_box(im):
    return im.getchannel("A").point(lambda v: 255 if v > 8 else 0).getbbox() or (0, 0, im.width, im.height)


def fit(im, w, h, ref=None):
    """Crop to what is drawn, then scale into w x h, centred. Also returns
    where the box `ref` (in im's pixels; default: what is drawn) lands."""
    box = drawn_box(im)
    ref = ref or box
    im = im.crop(box)
    s = min(w / im.width, h / im.height)
    im = im.resize((max(1, round(im.width * s)), max(1, round(im.height * s))), Image.LANCZOS)
    out = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    ox, oy = (w - im.width) // 2, (h - im.height) // 2
    out.alpha_composite(im, (ox, oy))
    r = (ox + (ref[0] - box[0]) * s, oy + (ref[1] - box[1]) * s, (ref[2] - ref[0]) * s, (ref[3] - ref[1]) * s)
    return out, tuple(int(round(v)) for v in r)


def make_icons():
    k = kenney_icons()
    x = y = 0
    placed = {}
    for name, wide in ICONS:
        if x + wide > COLS:
            x, y = 0, y + 1
        placed[name] = (x * CELL, y * CELL, wide * CELL, CELL)
        x += wide
    atlas = Image.new("RGBA", (COLS * CELL, (y + 1) * CELL), (0, 0, 0, 0))
    refs = {}
    for name, wide in ICONS:
        if name.startswith("hold_"):
            atlas.alpha_composite(hold_note(name), placed[name][:2])
            refs[name] = placed[name][:2] + HOLD
            continue
        icon = compose(name, k)
        ref = drawn_box(compose(name, k, HALO_PLACE)) if name.startswith(("tgt_", "tlong_")) else None
        im, r = fit(icon, CELL, CELL, ref)
        px, py, _, _ = placed[name]
        atlas.alpha_composite(im, (px, py))
        refs[name] = (px + r[0], py + r[1], r[2], r[3])
    out = ROOT / "assets" / "button_icons_xbox.png"
    atlas.save(out, optimize=True)
    print(f"{out}: {atlas.width}x{atlas.height}, {len(ICONS)} icons")
    return placed, refs


# --------------------------------------------------------------------------
# The table: where the PlayStation symbols are in the game's textures.
# --------------------------------------------------------------------------
SHAPE = {"BATSU": "A", "MARU": "B", "SHIKAKU": "X", "SANKAKU": "Y"}
# The text icons strip (SPR_FNT_CMN_BTN): 17 cells 50 px apart, in this order.
STRIP = ["face_B", "face_A", "face_Y", "face_X", None, None, None, "LB", "RB", None, None,
         "menu", "view", "LT", "RT", "LS", "RS"]


# Arrow notes (and the targets, and their hands) take the colour of the button
# at their position, like Mega Mix+'s matching arrows, in the game's own hues:
# up turns yellow (Y), down takes the game's green (the up arrows'), left the
# game's blue (the down arrows'), right stays red.
ARROW_FROM = {"UP": "yellow", "DOWN": "UP", "LEFT": "DOWN"}
MMP_BLUE = (0, 110, 220)
RECOLOR = 0x8000          # spot icon = RECOLOR | index in kRecolor
# X: the game's own cross (its blue is the Xbox X's): each square symbol gets
# the matching cross drawing (note, target, hold, shadow, flash), copied over.
# The crosses are read from the texture as it is uploaded (CAPTURE, before the
# A is painted over them) and drawn into the squares' place (COPY).
CAPTURE = 0x2000          # spot icon = CAPTURE | source index: keep these texels
COPY = 0x4000             # spot icon = COPY | source index: draw that source here
# The hold notes' trails (KISEKI*, one texture a colour, and its B variant):
# each takes the game's own trail of its new colour, copied the same way.
# Y (was the green triangle): the yellow one; A (was the blue cross): the
# green one; X (was the pink square): the blue one; B stays red.
TRAIL_FROM = {"KISEKI02": "KISEKI06", "KISEKI04": "KISEKI02", "KISEKI05": "KISEKI04"}
# The letters' size in their place, % of the width and height that fits: a
# little smaller than the symbols they replace, and a little flatter.
LETTER_SCALE = (87, 77)
BOARD_SCALE = (74, 74)
OVER = 0x1000             # spot icon = OVER | icon: laid over the picture, nothing cleared
# The symbols in the sentences of the tutorials' board; the W arrows drawn on it.
BOARD = {"C03_TXT01": "brd_B", "C04_TXT01": "brd_A", "C05_TXT01": "brd_X", "C06_TXT01": "brd_Y"}
BOARD_NOTES = ((0, 74, "note_Y"), (104, 72, "note_B"), (197, 68, "note_A"), (292, 68, None))   # C01_IMG; None: its cross
BOARD_ARROWS = (("UP", 0), ("DOWN", 184), ("LEFT", 276))     # x in SPR_GAM_PV700_C07_IMG
# "the square button" in a sentence of the other tutorial, in English (lang/tutorial.bin has the others')
SQUARE = {"": (1618, 610, 52, 52)}


def translated(blob, name, lang, records):
    """The .spr with lang/tutorial.bin's pictures in it, as port/mods.cpp makes it."""
    import struct
    from make_tutorial import expand
    d = bytearray(blob)
    u32 = lambda at: struct.unpack(">I", d[at:at + 4])[0]
    s = d.index(b"\x03PXT")
    for code, what, (tex, bx, by, bw, bh), words in records:
        if (code, what) == (lang, name):
            t = s + u32(s + 12 + 4 * tex)
            m = t + u32(t + 12)
            blocks = expand(words, bw, bh)
            for y in range(bh):
                at = m + 24 + ((by + y) * (u32(m + 4) // 4) + bx) * 16
                d[at:at + bw * 16] = blocks[y * bw * 16:(y + 1) * bw * 16]
    return bytes(d)


def pictures():
    """Symbols inside bigger pictures: (archive, texture) -> [(centre x, y, size, icon)]."""
    return {
        # the tutorial's board: the pad's buttons, dark then lit
        ("spr_gam_pv700.farc", 0): [(1805, 1612, 48, "face_Y"), (1854, 1661, 48, "face_B"), (1805, 1710, 48, "face_A"),
                                    (1756, 1661, 48, "face_X"),
                                    (2008, 1572, 48, "face_B"), (1936, 1580, 48, "face_A"), (1936, 1652, 48, "face_X"), (2008, 1644, 48, "face_Y")],
        # the Play menu: Edit Play's timeline, the Tutorial's board
        ("spr_sel_pvsw.farc", 0): [(217, 241, 19, "face_B"), (238, 235, 19, "face_A"), (259, 228, 19, "face_X"), (280, 224, 19, "face_Y"),
                                   (25, 94, 28, "face_B"), (74, 79, 28, "face_A"), (123, 68, 28, "face_X"), (174, 56, 27, "face_Y"),   # its targets
                                   (648, 190, 20, "face_Y"), (672, 205, 20, "face_B"), (633, 214, 20, "face_X"), (657, 228, 20, "face_A"),
                                   (746, 139, 24, "face_B"), (612, 98, 26, "chalk_B")],
        # the DIVA Room's "MENU" tag
        ("spr_room_menu.farc", 0): [(23, 109, 18, "face_Y")],
    }


# The editor's targets (spr_edit_cmn, texture 0) and the rock-paper-scissors of the
# DIVA Room (spr_gam_mini01, texture 0) are stored as luma + chroma and made RGBA8
# by the game itself. They hold words too: known by the texels under their first
# symbol (find_spot in port/button_icons.cpp), read once from the renderer
# (PS3_HD_DUMP=<dir>, that screen open).
CONVERTED = {"spr_edit_cmn.farc": "4362ae33_1024x256_28", "spr_gam_mini01.farc": "37f069a4_1024x1024_28"}
# ... its three buttons, then the balloons above them, which take their colour
MINI = {"BTN01": "note_X", "BTN02": "note_Y", "BTN03": "note_B", "BG01": "X", "BG02": "Y"}


def icon_for(sprite):
    """(icon) for a sprite name of spr_gam_cmn / spr_sel_option / spr_edit_cmn, or None."""
    e = re.search(r"_EDIT_CMN_TARGET_(BATSU|MARU|SHIKAKU|SANKAKU|UP|LEFT|DOWN)(_LONG|_W)?(_A)?$", sprite)
    if e:
        what = e.group(1)      # a hold has its bar beside it: the same letter
        if what in ARROW_FROM:
            return ("arrow", "TARGET", what)
        if what == "SHIKAKU":
            return ("copy", "EDIT_" + sprite.split("_EDIT_CMN_")[1].replace("SHIKAKU", "BATSU"))
        return f"note_{SHAPE[what]}"
    a = re.search(r"_GAM_CMN_(BUTTON|TARGET|TARGET_HAND)_(UP|RIGHT|DOWN|LEFT)$", sprite)
    if a:
        return ("arrow", a.group(1), a.group(2)) if a.group(2) in ARROW_FROM else None
    m = re.search(r"_(BUTTON|TGT)_(SDW_|WHT_)?(BATSU|MARU|SHIKAKU|SANKAKU)(_LONG)?$", sprite)
    if not m:
        return None
    kind, glow_, shape, long_ = m.groups()
    if shape == "SHIKAKU" and "_GAM_CMN_" in sprite:
        return ("copy", sprite.split("_GAM_CMN_")[1].replace("SHIKAKU", "BATSU"))
    b = SHAPE[shape]
    if glow_:
        return f"sdw_{b}" if glow_ == "SDW_" else f"wht_{b}"
    if kind == "BUTTON":
        return f"nlong_{b}" if long_ else f"note_{b}"
    return f"tlong_{b}" if long_ else f"tgt_{b}"


def dxt5_key(data, w, h, spot):
    """A DXT5 picture's key: the blocks under its first symbol (find_spot in port/button_icons.cpp)."""
    x, y, sw, sh = spot[:4]
    f = 2166136261
    for r in range((h - y - sh) // 4, (h - 1 - y) // 4 + 1):
        at = r * (w // 4) * 16
        for b in data[at + x // 4 * 16:at + ((x + sw - 1) // 4 + 1) * 16]:
            f = (f ^ b) * 16777619 & 0xFFFFFFFF
    return f"{f:08x}_{w}x{h}_77"


def make_table(placed, refs):
    sys.path.insert(0, str(ROOT / "tools"))
    from Crypto.Cipher import AES
    from hd_textures import FARC_KEY, farc_entries, hd_key, psarc_files, textures, upload_bytes
    import struct
    aes = AES.new(FARC_KEY, AES.MODE_ECB)
    files, read = psarc_files(ROOT / "game" / "PS3_GAME" / "USRDIR" / "rom" / "data.psarc")
    want = {"spr_gam_cmn.farc", "spr_fnt_cmn.farc", "spr_sel_option.farc", "spr_edit_cmn.farc",
            "spr_gam_pv700.farc", "spr_gam_pv741.farc", "spr_sel_pvsw.farc", "spr_sel_start.farc", "spr_room_menu.farc", "spr_gam_mini01.farc"}
    order = [n for n, _ in ICONS]
    dxt5 = {}      # key by hd_key -> (data, w, h)
    entries = {}   # key -> list of (x, y, w, h, icon index)
    sources = {}   # cross sprite (e.g. "TGT_BATSU_LONG") -> (index, key, rect)
    copies = []    # (key, rect, source sprite)
    arrows = []    # (key, rect, kind, direction)
    tints = []     # (key, rect, button whose colour it takes)
    hue = {}       # (kind, direction) -> the arrow's main colour in the game
    from make_tutorial import records
    board = list(records())
    SQUARE.update((code, (x - 2, y - 2, w + 4, h + 4)) for code, what, (x, y, w, h, _), _ in board if what == "square")
    # the first tutorial's symbols are known by their own blocks, the same in every language
    todo = [(os.path.basename(n), e, lang) for n, e in files if os.path.basename(n) in want
            for lang in (SQUARE if "_gam_pv741" in n else ("",))]
    for base, ent, lang in todo:
        spi = spr = None
        for inner, raw in farc_entries(read(ent), aes):
            if inner.endswith(".spi"):
                spi = raw
            elif inner.endswith(".spr"):
                spr = translated(raw, inner, lang, board) if lang else raw
        # sprite names (.spi): entries of (hash, name offset, index | flags)
        nspr, poff = struct.unpack(">2I", spi[0x28:0x30])
        names = {}
        for i in range(nspr):
            _h, no, idx = struct.unpack(">3I", spi[poff + 12 * i:poff + 12 * i + 12])
            if not (idx >> 28) & 1:
                names[idx & 0xFFFF] = spi[no:spi.index(b"\0", no)].decode("ascii", "replace")
        _f, _t, _nt, ns, so = struct.unpack(">5I", spr[0x20:0x34])
        texs = list(textures(spr))
        for (b, ti), spots in pictures().items():
            if b == base:
                tw, th, fmt, data, big = texs[ti]
                key = hd_key(upload_bytes(tw, th, fmt, data, big)[1], tw, th, 77)
                dxt5[key] = data, tw, th
                entries.setdefault(key, []).extend((cx - s // 2, cy - s // 2, s, s, OVER | order.index(i)) for cx, cy, s, i in spots)
        for i in range(ns):
            o = so + 0x28 * i
            ti = struct.unpack(">I", spr[o:o + 4])[0]
            x, y, w, h = struct.unpack(">4f", spr[o + 24:o + 40])
            sprite = names.get(i, "")
            tw, th, fmt, data, big = texs[ti]
            if base in CONVERTED:
                if ti != 0:
                    continue
                key = CONVERTED[base]
            else:
                up = upload_bytes(tw, th, fmt, data, big)
                if not up or up[0] not in (28, 77):      # only RGBA8 and DXT5 textures are painted
                    continue
                key = hd_key(up[1], tw, th, up[0])
                if up[0] == 77:
                    dxt5[key] = data, tw, th
            x, y, w, h = (int(round(v)) for v in (x, y, w, h))
            what = MINI.get(sprite.partition("_MINI01_ICON_A_")[2])
            if what:
                (tints if len(what) == 1 else entries.setdefault(key, [])).append(
                    (key, (x, y, w, h), what) if len(what) == 1 else (x, y, w, h, order.index(what)))
                continue
            if sprite.endswith("_FNT_CMN_BTN"):
                for c, icon in enumerate(STRIP):
                    if icon:   # each symbol: 24 x 24 at the left of its cell (START, SELECT: 48 x 24)
                        entries.setdefault(key, []).append((x + 50 * c, y, 48 if icon in ("menu", "view") else 24,
                                                            24, order.index(icon)))
                continue
            tm = re.search(r"_GAM_CMN_(KISEKI0\d)(B?)$", sprite)
            if tm and (tm.group(1) in TRAIL_FROM.values()):
                src = tm.group(1) + tm.group(2)
                sources[src] = (len(sources), key, (x, y, w, h))
                entries.setdefault(key, []).append((x, y, w, h, CAPTURE | sources[src][0]))
            if tm and tm.group(1) in TRAIL_FROM:
                copies.append((key, (x, y, w, h), TRAIL_FROM[tm.group(1)] + tm.group(2)))
            if "_GAM_CMN_" in sprite and re.search(r"_(BUTTON|TGT)_(SDW_|WHT_)?BATSU(_LONG)?$", sprite):
                src = sprite.split("_GAM_CMN_")[1]
                sources[src] = (len(sources), key, (x, y, w, h))
                entries.setdefault(key, []).append((x, y, w, h, CAPTURE | sources[src][0]))
            if re.search(r"_EDIT_CMN_TARGET_BATSU(_LONG)?(_A)?$", sprite):
                src = "EDIT_" + sprite.split("_EDIT_CMN_")[1]
                sources[src] = (len(sources), key, (x, y, w, h))
                entries.setdefault(key, []).append((x, y, w, h, CAPTURE | sources[src][0]))
            am = re.search(r"_GAM_CMN_(BUTTON|TARGET|TARGET_HAND)_(UP|RIGHT|DOWN|LEFT)$", sprite)
            if am:
                px = np.frombuffer(data[:tw * th * 4], np.uint8).reshape(th, tw, 4)[::-1][y:y + h, x:x + w]
                px = px.reshape(-1, 4).astype(int)
                hi, lo = px[:, :3].max(1), px[:, :3].min(1)
                sel = px[(px[:, 3] > 128) & ((hi - lo) * 10 > hi * 6)]
                hue[am.groups()] = tuple(int(v) for v in np.median(sel[:, :3], 0))
            if sprite.endswith("_PV700_C07_IMG"):
                arrows += [(key, (x + dx, y, 90, h), "BUTTON", d) for d, dx in BOARD_ARROWS]
            if sprite.endswith("_PV700_C01_IMG"):
                src = "BOARD_" + lang            # its cross (blue, as X is), kept before the A is drawn
                sources[src] = (len(sources), key, (x, y, w, h))
                entries.setdefault(key, []).append((x + 198, y, 66, 68, CAPTURE | sources[src][0]))
                entries[key].append((x, y, w, h, order.index("blank")))
                entries[key] += [(x + dx, y, dw, 70, OVER | order.index(i)) for dx, dw, i in BOARD_NOTES if i]
                copies.append((key, (x + 294, y, 66, 68), src))
            if sprite.endswith("_PV700_C12_IMG"):
                entries.setdefault(key, []).append((x, y, w, h, order.index("blank")))
                entries[key] += [(x + HOLD[0] * c, y + HOLD[1] * r) + HOLD + (OVER | order.index(f"hold_{b}_{'tb'[r]}"),)
                                 for c, b in enumerate("YBAX") for r in (0, 1)]
            if sprite.endswith("_SEL_START_MM_SEICN_01"):
                entries.setdefault(key, []).append((x + 4, y + 4, w - 8, h - 8, order.index("note_B")))
            if sprite.endswith("_SEL_START_MM_SEICN_02"):
                entries.setdefault(key, []).append((x + 7, y + 16, 32, 32, OVER | order.index("disc_B")))
            if sprite.endswith("_PV741_C14"):
                entries.setdefault(key, []).append(SQUARE[lang] + (order.index("brd_X"),))
            icon = BOARD.get(sprite.partition("_PV700_")[2]) or icon_for(sprite)
            if isinstance(icon, tuple) and icon[0] == "arrow":
                arrows.append((key, (x, y, w, h), icon[1], icon[2]))
            elif isinstance(icon, tuple):
                copies.append((key, (x, y, w, h), icon[1]))
            elif isinstance(icon, int):
                entries.setdefault(key, []).append((x, y, w, h, icon))
            elif icon:
                entries.setdefault(key, []).append((x, y, w, h, order.index(icon)))
    for key, (x, y, w, h), src in copies:
        entries.setdefault(key, []).append((x, y, w, h, COPY | sources[src][0]))
    recolors = [NOTE_COLORS[b] + (0, 10, 0, 0, 0) for b in "XY"]
    for key, rect, b in tints:
        entries[key].append(rect + (RECOLOR | "XY".index(b),))
    for key, (x, y, w, h), kind, d in arrows:
        f = ARROW_FROM[d]
        # (r, g, b, mode, whiteness power x10, light r, g, b)
        if f == "yellow":
            col = NOTE_COLORS["Y"] + (1, 10, 0, 0, 0)
        elif d == "LEFT":   # Mega Mix+'s blues (measured on its screen); its W notes in
            # two tones like the game's own: deep blue below, cyan above
            col = (0, 115, 250, 2, 10, 85, 210, 242) if kind == "BUTTON" else MMP_BLUE + (0, 10, 0, 0, 0)
        else:
            col = hue[(kind, f)] + (0, 10, 0, 0, 0)
        if col not in recolors:
            recolors.append(col)
        entries.setdefault(key, []).append((x, y, w, h, RECOLOR | recolors.index(col)))
    # the same symbols at the same place in two languages' pictures: one entry
    # (at two places the key can be the same too: two entries)
    entries = sorted({(dxt5_key(*dxt5[k], v[0]) if k in dxt5 else k, tuple(v)) for k, v in entries.items()})
    lines = ["/* Generated by tools/make_button_icons.py --table: where the game's",
             " * PlayStation button symbols are. key = the texture as uploaded (hd_key in",
             " * rsx_d3d12_backend.c; pictures with words: find_spot in button_icons.cpp); x, y, w, h = the symbol's rectangle, upright (row 0",
             " * = top of the picture; the texture stores its rows bottom first); icon =",
             " * index in kIconCells. */",
             "#pragma once", "",
             "/* x, y, w, h: the cell; sx, sy: % of the size that fits the place; rx, ry,",
             " * rw, rh: the box placed and sized in the place (the icon without the part",
             " * that may spill out of it, a target's wider halo) */",
             "struct ButtonIconCell { unsigned short x, y, w, h, sx, sy, rx, ry, rw, rh; };",
             f"static const ButtonIconCell kIconCells[{len(ICONS)}] = {{"]
    for n, _ in ICONS:
        px, py, pw, ph = placed[n]
        sx, sy = BOARD_SCALE if n.startswith("brd_") else LETTER_SCALE if n.split("_")[0] in ("note", "nlong", "tgt", "tlong", "sdw", "wht") else (100, 100)
        rx, ry, rw, rh = refs[n]
        lines.append(f"    {{ {px}, {py}, {pw}, {ph}, {sx}, {sy}, {rx}, {ry}, {rw}, {rh} }},   /* {n} */")
    lines += ["};", "", f"static const int kCrossCount = {len(sources)};   /* sources (crosses, trails) for icon & 0x2000 / 0x4000 */",
              "", "/* icon & 0x8000: recolour the symbol to kRecolor[icon & 0xFF] */",
              "/* (r, g, b, mode, whiteness power x10, light r, g, b). mode 0: the colour",
              " * as it is; 1: vivid (the shading lifted, highlights kept bright); 2: two",
              " * tones, the symbol's light part taking the light colour */",
              f"static const unsigned char kRecolor[{len(recolors)}][8] = {{" +
              ", ".join("{ %d, %d, %d, %d, %d, %d, %d, %d }" % c for c in recolors) + " };",
              "", "struct ButtonIconSpot { unsigned short x, y, w, h, icon; };",
              "struct ButtonIconTexture { const char* key; int count; const ButtonIconSpot* spots; };", ""]
    for k, (key, spots) in enumerate(entries):
        lines.append(f"static const ButtonIconSpot kSpots{k}[] = {{")
        for s in spots:
            name = (f"recolour to {recolors[s[4] & 0xFF][:3]}" if s[4] & RECOLOR else
                    f"keep source {s[4] & 0xFF}" if s[4] & CAPTURE else
                    f"draw source {s[4] & 0xFF}" if s[4] & COPY else order[s[4] & 0xFFF])
            lines.append(f"    {{ {s[0]}, {s[1]}, {s[2]}, {s[3]}, {s[4]} }},   /* {name} */")
        lines.append("};")
    lines.append(f"static const ButtonIconTexture kIconTextures[{len(entries)}] = {{")
    for k, (key, spots) in enumerate(entries):
        lines.append(f"    {{ \"{key}\", {len(spots)}, kSpots{k} }},")
    lines.append("};")
    out = ROOT / "port" / "button_icons_table.h"
    out.write_text("\n".join(lines) + "\n")
    print(f"{out}: {len(entries)} textures, {sum(len(v) for _, v in entries)} symbols")


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--table", action="store_true", help="also write port/button_icons_table.h from the game")
    o = ap.parse_args()
    placed, refs = make_icons()
    if o.table:
        make_table(placed, refs)


if __name__ == "__main__":
    main()
