"""Arabic, Hebrew, Thai and Hindi for a game that puts one letter after the other, from left to right.

The game's text (lang/<code>.txt, written as usual) is cut into groups of letters, shaped by
HarfBuzz, put in the order they are seen, and drawn in cells of 12 px: each different cell takes
a character of its own (from FIRST), drawn by make_font.py over the game's font.
For the pictures, words() gives a font where a whole piece of text is one character.

(uharfbuzz, fonttools, python-bidi. Fonts, SIL OFL: Cascadia Mono for Arabic and Hebrew in the
game's text, Noto Sans Thai, Noto Sans Devanagari; Noto Sans Arabic / Hebrew for the pictures)
"""
import io
import re

import numpy as np
import uharfbuzz as hb
from bidi import get_display
from fontTools.pens.transformPen import TransformPen
from fontTools.pens.ttGlyphPen import TTGlyphPen
from fontTools.ttLib import TTFont
from fontTools.varLib import instancer
from PIL import Image, ImageDraw, ImageFont

CELL, WIDE, SS, FIRST = 26, 12, 8, 0x3400           # the game's cell, a narrow letter; codes its font does not have
SCRIPT = {"ar": "\u0600-\u06ff", "he": "\u0590-\u05ff", "th": "\u0e00-\u0e7f", "hi": "\u0900-\u097f\u200c\u200d"}
RTL = ("ar", "he")
PAIR = dict(zip("()[]", ")(]["))
SPEC = re.compile(r"%[-+0#]*\d*(?:\.\d+)?l*[a-zA-Z%]")
SIZE = {"ar": (18, 420), "he": (20, 400), "th": (19, 420), "hi": (18, 440)}     # height of the em, weight
# kept together. Thai: a consonant and the vowels before and after it (a gap would look like a space);
# Hindi: the half consonants and the one they lean on
SYLLABLE = {"th": "[เ-ไ]?[ก-ฮ][\u0e31\u0e34-\u0e3a\u0e47-\u0e4e]*[ะาำ]?|.",
            "hi": "(?:[क-ह]\u093c?\u094d\u200d?)*[^\u094d][\u0900-\u0903\u093a-\u094d\u0951-\u0957\u0962\u0963]*|."}
FOOT = {"ar": 18.5, "he": 20, "th": 19, "hi": 18.5}      # the line the letters stand on: the game shows 24 rows


class Shaper:
    def __init__(self, path, weight):
        f = TTFont(path)
        axes = {a.axisTag: a.defaultValue for a in f["fvar"].axes}
        axes["wght"] = weight
        self.tt = instancer.instantiateVariableFont(f, axes)
        out = io.BytesIO()
        self.tt.save(out)
        self.hb = hb.Font(hb.Face(out.getvalue()))
        self.upem, self.order = self.tt["head"].unitsPerEm, self.tt.getGlyphOrder()

    def shape(self, text):
        """[(start in the text, [(glyph, x, y)], width)] from left to right, one for each group of letters."""
        b = hb.Buffer()
        b.add_str(text)
        b.guess_segment_properties()
        hb.shape(self.hb, b)
        out = []
        for i, p in zip(b.glyph_infos, b.glyph_positions):
            if not out or out[-1][0] != i.cluster and out[-1][2]:      # no width: a piece of the next one (lam-alef)
                out.append([i.cluster, [], 0])
            out[-1][1].append((self.order[i.codepoint], out[-1][2] + p.x_offset, p.y_offset))
            out[-1][2] += p.x_advance
        return out


def compose(shaper, groups, plain={}):
    """A font whose characters U+F0000... are the given [(glyphs, width)], plus the plain ones."""
    out = io.BytesIO()
    shaper.tt.save(out)
    f = TTFont(io.BytesIO(out.getvalue()))
    for t in ("GSUB", "GPOS", "GDEF", "HVAR", "kern", "DSIG", "vmtx", "vhea", "VORG"):
        if t in f:
            del f[t]
    glyf, order, cmap = f["glyf"], f.getGlyphOrder()[:], dict(plain)
    for i, (glyphs, width) in enumerate(groups):
        pen = TTGlyphPen(glyf)
        for g, x, y in glyphs:
            pen.addComponent(g, (1, 0, 0, 1, x, y))
        name = f"group{i}"
        order.append(name)
        glyf.glyphs[name] = pen.glyph()
        f["hmtx"][name] = (width, 0)
        cmap[0xF0000 + i] = name
    f.setGlyphOrder(order)
    glyf.glyphOrder = order
    for i in range(len(groups)):
        f["hmtx"][f"group{i}"] = (groups[i][1], getattr(glyf[f"group{i}"], "xMin", 0) or 0)
    from fontTools.ttLib import newTable
    from fontTools.ttLib.tables._c_m_a_p import CmapSubtable
    t = f["cmap"] = newTable("cmap")
    t.tableVersion, s = 0, CmapSubtable.newSubtable(12)
    s.platformID, s.platEncID, s.language, s.cmap, t.tables = 3, 10, 0, cmap, [s]
    for g in order[-len(groups):] if groups else []:
        glyf[g].recalcBounds(glyf)
        f["hmtx"][g] = (f["hmtx"][g][0], getattr(glyf[g], "xMin", 0) or 0)
    out = io.BytesIO()
    f.save(out)
    return out.getvalue()


def mirror(line):
    """The brackets around a right-to-left text face the other way (get_display leaves them)."""
    out, open_, turned = list(line), [], []
    for i, c in enumerate(line):
        if c in "([":
            if turned and turned[-1] == PAIR[c]:
                turned.pop()
                out[i] = PAIR[c]
            else:
                open_.append(i)
        elif c in ")]":
            if open_:
                open_.pop()
            else:
                turned.append(c)
                out[i] = PAIR[c]
    for i in open_:
        out[i] = PAIR[out[i]]
    return "".join(out)


def syllables(pattern, text, run):
    """The groups of a run put together where the pattern says."""
    starts, out = [m.start() for m in re.finditer(pattern, text)], []
    for at, glyphs, width in run:
        if not out or at in starts:
            out.append((at, [], 0))
        at, all_, x = out[-1]
        out[-1] = at, all_ + [(g, x + dx, dy) for g, dx, dy in glyphs], x + width
    return out


def groups_of(code, text, shaper):
    """A line as it is seen, from left to right: letters the game has, or (glyphs, width) of ours."""
    keep, marks = [], {}

    def hide(m):                                    # "%d" is one thing, whatever the direction
        keep.append(m[0])
        return chr(0x100000 + len(keep) - 1)

    text = SPEC.sub(hide, text)
    out, at = "", 0
    for m in re.finditer(f"[{SCRIPT[code]}]+", text):
        out += text[at:m.start()]
        run = shaper.shape(m[0])
        if code in SYLLABLE:
            run = syllables(SYLLABLE[code], m[0], run)
        for _, glyphs, width in (run[::-1] if code in RTL else run):      # in the order they are read
            c = chr(0x10800 + len(marks))           # one right-to-left character for each
            marks[c] = (tuple(glyphs), width)
            out += c
        at = m.end()
    out += text[at:]
    if code in RTL:
        out = mirror(get_display(out, base_dir="R"))
    order = [ord(c) for c in out if 0x100000 <= ord(c) < 0x10FFFE]
    if order != sorted(order):
        raise SystemExit(f"{code}: the values would change places: {text!r} {keep}")
    return [marks.get(c) or (keep[ord(c) - 0x100000] if ord(c) >= 0x100000 else c) for c in out]


def fit(code, w):
    """The number of cells for a group w cells wide: the least stretched, or squeezed down to 0.8 (Thai)."""
    return max(1, int(w * 0.8 + 0.99) if code == "th" else round(w + (0.08 if code == "hi" else -0.2)))


def cells(code, texts, path):
    """The texts in the game's characters, and the pictures (26 x 26) of ours, from FIRST."""
    size, weight = SIZE[code]
    shaper = Shaper(path, weight)
    lines = {l: groups_of(code, l, shaper) for t in texts for l in t.split("\\n")}
    groups = sorted({g for l in lines.values() for g in l if isinstance(g, tuple)})
    font = ImageFont.truetype(io.BytesIO(compose(shaper, groups)), size * SS)
    unit = shaper.hb.get_glyph_h_advance(shaper.hb.get_nominal_glyph(ord("n"))) if code in RTL else WIDE * shaper.upem / size
    tiles, made = {}, {}
    for i, (_, width) in enumerate(groups):
        n = fit(code, width / unit)
        big = Image.new("L", ((n * WIDE + 40) * SS, CELL * SS))
        g = Image.new("L", (round(width * size * SS / shaper.upem) + 40 * SS, CELL * SS))
        ImageDraw.Draw(g).text((20 * SS, FOOT[code] * SS), chr(0xF0000 + i), 255, font, "ls")
        real, room = width * size * SS / shaper.upem, n * WIDE * SS
        k = room / real if code != "th" else min(1.2 if n == 1 else 1.4, room / real)
        if code == "hi" and groups[i][0][0][0] == "uni0964":      # a full stop: not stretched
            k = 1
        g = g.resize((round(g.width * k), g.height), Image.LANCZOS)
        big.paste(g, (round(20 * SS - 20 * SS * k + (room - real * k) / 2), 0))
        px = np.asarray(big.resize((big.width // SS, CELL), Image.BOX))
        s = ""
        for j in range(n):
            t = np.zeros((CELL, CELL), np.uint8)
            t[:, :WIDE] = px[:, 20 + j * WIDE:32 + j * WIDE]
            if code == "th" or code == "he":        # nothing beside: what sticks out goes along
                t[:, WIDE:WIDE + 2] = px[:, 20 + j * WIDE + WIDE:22 + j * WIDE + WIDE]
            s += tiles.setdefault(t.tobytes(), chr(FIRST + len(tiles)))
        made[groups[i]] = s
    seen = {l: "".join(made[g] if isinstance(g, tuple) else g for g in v) for l, v in lines.items()}
    return ({t: "\\n".join(seen[l] for l in t.split("\\n")) for t in texts},
            [np.frombuffer(t, np.uint8).reshape(CELL, CELL) for t in tiles])


def words(code, table, path, latin):
    """The pictures' words ({key: text}): a font (bytes) in which a piece of text is one character, and the table written
    with it. "/", "|" and "_" (a symbol drawn there) stay; the letters that are not of the script are those of the font latin."""
    shaper, other = Shaper(path, 500), TTFont(latin)
    f, k = shaper.tt, shaper.upem / other["head"].unitsPerEm
    glyphs, cmap, plain = other.getGlyphSet(), other.getBestCmap(), {}
    order = f.getGlyphOrder()[:]
    for c in sorted({*"H/\u25a1", *"".join(table.values())} - set("|_")):
        if not re.match(f"[{SCRIPT[code]}]", c):
            pen = TTGlyphPen(None)
            glyphs[cmap[ord(c)]].draw(DecomposingPen(pen, glyphs, k))
            plain[ord(c)] = name = f"plain{ord(c)}"
            order.append(name)
            f["glyf"].glyphs[name], f["hmtx"][name] = pen.glyph(), (round(glyphs[cmap[ord(c)]].width * k), 0)
    f.setGlyphOrder(order)
    f["glyf"].glyphOrder = order
    groups = []

    def one(text):
        out, x, first = [], 0, len(groups)
        for g in groups_of(code, text, shaper):
            if x > 6 * shaper.upem:                 # FreeType does not draw a wider character
                groups.append((tuple(out), x))
                out, x = [], 0
            for gl, w in [g] if isinstance(g, tuple) else [([(plain[ord(c)], 0, 0)], f["hmtx"][plain[ord(c)]][0]) for c in g]:
                out += [(n, x + dx, dy) for n, dx, dy in gl]
                x += w
        groups.append((tuple(out), x))
        return "".join(chr(0xF0000 + i) for i in range(first, len(groups)))

    def line(text):                                 # the symbols are at their places: around them, the first part is on the right
        parts = re.split("([_\u25a1])", text)
        parts = [p if p in ("_", "\u25a1") else one(p.strip() if "_" in parts else p) for p in parts if p]
        return "".join(parts[::-1] if code in RTL else parts)

    done = {key: "".join(p if p in ("/", "|") else line(p) for p in re.split("([/|])", t) if p) for key, t in table.items()}
    return compose(shaper, groups, plain), done


class DecomposingPen(TransformPen):
    """Draws the pieces of an accented letter, larger or smaller."""
    def __init__(self, out, glyphs, k):
        super().__init__(out, (k, 0, 0, k, 0, 0))
        self.glyphs = glyphs

    def addComponent(self, name, transformation):
        self.glyphs[name].draw(TransformPen(self, transformation))
