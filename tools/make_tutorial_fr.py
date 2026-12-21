"""French sentences for the tutorials' blackboard (Language option, F1 menu).

The board's sentences are pictures in the game (spr_gam_pv700.farc and
spr_gam_pv741.farc). This draws ours, in the same style and at the same places,
into lang/tutorial_fr.bin, which is embedded in the exe; port/mods.cpp writes
them over the English ones in the player's own copy of the texture. The file
holds our drawings and positions only, nothing of the game's pictures.

lang/tutorial_fr.bin: "TBFR", BE u32 size, then zlib data, a list of
  name[32] (the .spr inside the archive), BE u32 texture, bx, by, bw, bh (4x4
  blocks, in the texture's own row order: bottom first), bw * bh DXT5 blocks.

Usage: python tools/make_tutorial_fr.py FONT.ttf [--preview DIR]
  (Pillow, numpy; font used: M PLUS Rounded 1c Medium, SIL OFL)
"""
import struct
import sys
import zlib
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

ROOT = Path(__file__).resolve().parent.parent
SS = 4                      # supersampling
PITCH, BASE = 64, 41        # line height, first baseline (px)
GREEN = (0, 48, 0)          # the outline
HEADER = 60                 # rows kept above the text: the "LINKED STAR TARGETS" label
SIZES = {("spr_gam_pv700.spr", 0): 2048, ("spr_gam_pv700.spr", 1): 1024, ("spr_gam_pv700.spr", 2): 1024,
         ("spr_gam_pv700.spr", 3): 256, ("spr_gam_pv741.spr", 1): 2048, ("spr_gam_pv741.spr", 2): 256}   # heights

# (texture, x, y, w, h, lines[, rows kept]); a line is a text, centred, or a list
# of (x0, x1, text): the game draws a button symbol in the gaps between them.
BIG_STAR = ["Jauge pleine et grande étoile", "décrochée ? Une scène bonus vous", "attend à la fin du clip !"]
PV700 = [
    (1, 2, 442, 806, 185, ["Allez, la classe, on commence !", "Appuyez sur la touche indiquée", "quand l'icône arrive sur la cible !"]),
    (1, 814, 442, 732, 183, ["Les touches directionnelles", "marchent aussi : prenez celle", "qui est du même côté !"]),
    (2, 2, 190, 722, 183, [[(0, 284, "Voici l'icône"), (384, 722, "! Appuyez sur")], [(80, 380, "ou sur la touche")], "dès qu'elle atteint la cible !"]),
    (2, 2, 2, 722, 183, [[(0, 284, "Voici l'icône"), (384, 722, "! Appuyez sur")], [(108, 406, "ou sur la touche")], "dès qu'elle atteint la cible !"]),
    (0, 1922, 238, 119, 55, ["→"]), (0, 1798, 1186, 111, 50, ["↓"]), (0, 1914, 1186, 92, 49, ["←"]), (0, 1982, 898, 58, 44, ["↑"]),
    (1, 2, 190, 808, 248, ["Une icône en forme de flèche ?", "Appuyez à la fois sur la flèche", "et sur la touche correspondante.",
                           "« W », ça veut dire double !"]),
    (2, 2, 566, 708, 183, [[(0, 212, "Appuyez sur"), (304, 628, "et sur la touche")], "dès que l'icône arrive", "sur la cible !"]),
    (1, 2, 2, 821, 183, ["Une icône avec une longue traîne ?", "Gardez la touche enfoncée et", "relâchez tout au bout !"]),
    (1, 2, 818, 749, 177, [[(0, 212, "Appuyez sur"), (316, 749, "au bon moment")], "et ne relâchez pas avant", "la fin de la traîne !"]),
    (0, 938, 1378, 807, 187, ["Les étoiles ☆, c'est du gâteau !", "Un petit coup de stick, et hop !", "C'est tout bête !"]),
    (1, 758, 818, 726, 177, ["Stick gauche ou stick droit,", "dans le sens que vous voulez :", "tout est permis !"]),
    (0, 2, 734, 951, 253, ["Enchaînez les étoiles ☆ reliées par", "une ligne pour gagner un bonus !", "Visez les COOL pour un gros score !"], HEADER),
    (0, 1514, 994, 484, 187, ["Une étoile ☆ arrive !", "Préparez le stick...", "Attendez le bon moment !"]),
    (0, 946, 994, 563, 253, ["Voilà plein d'étoiles ☆ !", "Préparez le stick...", "Et gardez le rythme !"], HEADER),
    (1, 814, 190, 635, 248, ["Une étoile ☆ marquée « W » ?", "Donnez un coup avec les deux", "sticks en même temps !"], HEADER),
    (3, 2, 2, 647, 252, ["Voilà une étoile ☆ double !", "Les deux sticks à la fois !", "Attendez le bon moment !"], HEADER),
    (0, 938, 1570, 382, 52, ["Oh ! C'est quoi, ça ?!"]),
    (0, 2, 1378, 932, 243, ["Ce symbole en haut à gauche annonce", "une Technical Zone !", "Réussirez-vous toutes les cibles", "sans casser le combo ?"]),
    (0, 2, 1810, 846, 116, ["Pour réussir une Technical Zone,", "ne ratez aucune note !"]),
    (0, 946, 1254, 624, 119, ["Revoilà les icônes !", "Tenez le combo ! Bim, bam !"]),
    (0, 854, 1810, 617, 113, ["Le verdict tombe à la fin", "de la Technical Zone."]),
    (2, 2, 754, 700, 122, ["« COMPLETED! » en vert ?", "C'est gagné !"]),
    (2, 2, 378, 712, 184, ["Un succès fait grimper la", "Grade Gauge : de quoi finir", "la chanson plus facilement !"]),
    (1, 2, 634, 804, 178, ["Des bandes noires apparaissent", "en haut et en bas de l'écran ?", "C'est le Chance Time !"]),
    (1, 830, 2, 813, 184, ["Jouez en rythme pour remplir", "la jauge en bas à gauche", "avant la fin du Chance Time !"]),
    (1, 810, 634, 787, 178, ["Et à la fin du Chance Time,", "un bon coup de stick pour", "décrocher la grande étoile ☆ !"]),
    (0, 2, 1626, 852, 179, BIG_STAR), (0, 858, 1626, 852, 179, BIG_STAR),
]
PV741 = [
    (1, 882, 1718, 820, 183, ["On fait les malins, hein ?", "Alors, passons aux choses sérieuses.", "Rassurez-vous, la jauge ne baisse pas."]),
    (1, 1286, 298, 722, 183, ["Plus dur ou pas, le principe", "reste le même :", "jouez en rythme !"]),
    (1, 2, 1718, 873, 183, ["Une icône à longue traîne ? Gardez", "la touche enfoncée et relâchez-la", "au bon moment !"]),
    (1, 778, 1906, 696, 116, ["Une pluie d'étoiles ?", "Il va falloir les deux sticks !"]),
    (1, 2, 1466, 969, 119, ["Pour une étoile double, donnez un coup", "des deux sticks en même temps !"]),
    (1, 1286, 1294, 754, 113, ["Les étoiles reliées sont coriaces.", "Laissez-vous guider par la musique !"]),
    (2, 2, 2, 809, 185, ["Oh là là, que d'étoiles !", "Suivez le tempo et dégommez-les", "à coups de stick !"]),
    (1, 978, 1466, 879, 119, ["Les flèches vous embêtent ? Gardez une", "touche enfoncée, puis pressez l'autre."]),
    (1, 1286, 1170, 721, 119, ["En EXTREME, les enchaînements", "peuvent être vraiment sadiques..."]),
    (1, 1286, 918, 645, 121, ["Chaque chanson a son rythme :", "prenez le temps de l'apprendre."]),
    (1, 1286, 734, 662, 178, ["Les touches directionnelles et", "les autres, c'est pareil :", "servez-vous des deux !"]),
    (1, 898, 1590, 799, 121, ["Ça tombe de partout ?", "Tambourinez avec les deux pouces !"]),
    (1, 1286, 486, 723, 178, ["Essayez donc sur ces cibles,", "avec la touche de gauche", "et la touche □ !"]),
    (1, 2, 1590, 892, 121, ["Maintenant, ça devient vraiment", "EXTREME. Vous êtes prêts ?!"]),
    (1, 1286, 670, 718, 57, ["Mettez mes leçons en pratique !"]),
    (1, 1478, 1906, 472, 55, ["Gnnn... J'ai le tournis..."]),
    (1, 1286, 1046, 741, 119, ["Vous avez tenu jusqu'ici ?!", "J'enseigne peut-être trop bien..."]),
    (1, 2, 1906, 769, 121, ["Continuez comme ça et l'EXTREME", "n'aura bientôt plus de secrets !"]),
    (1, 1862, 1490, 175, 49, ["FIN"]),
]


def draw(w, h, lines, top, normal, big):
    """The sentences as an RGBA picture of the sprite's size plus its 2 px margin."""
    W, H = (w + 4 + 3) // 4 * 4, (h + 4 + 3) // 4 * 4
    fill = Image.new("L", (W * SS, H * SS))
    edge = fill.copy()
    for i, line in enumerate(lines):
        for x0, x1, text in (line if isinstance(line, list) else [(0, w, line)]):
            arrow = text in "→↓←↑"                 # stands for a word: bigger, against the text before it
            font = big if arrow else normal
            box = font.getbbox(text, anchor="ls", stroke_width=3 * SS)
            tw, room = box[2] - box[0], (x1 - x0) * SS
            k = min(0.86, room / tw)               # the game's letters are narrow
            if k < 0.68:
                print(f"  narrow ({k:.2f}): {text}")
            for stroke, layer in ((0, fill), (3 * SS, edge)):
                t = Image.new("L", (tw, 90 * SS))
                ImageDraw.Draw(t).text((-box[0], 60 * SS), text, 255, font, "ls", stroke_width=stroke)
                t = t.resize((max(1, int(tw * k)), t.height), Image.LANCZOS)
                # next to a symbol's gap: against it; else centred
                side = 0 if arrow else 0.5 if len(line) == 1 or isinstance(line, str) or (x0 > 0 and x1 < w) else 1 if x0 == 0 else 0
                at = (int((2 + x0) * SS + (room - t.width) * side), (2 + top + BASE + PITCH * i - 60) * SS)
                layer.paste(255, at, t)
    fill, edge = (np.asarray(m.resize((W, H), Image.BOX), np.float32) / 255 for m in (fill, edge))
    soft = Image.fromarray((edge * 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(2))
    shadow = np.roll(np.asarray(soft, np.float32) / 255, (2, 2), (0, 1)) * 0.45
    shadow[:2] = shadow[:, :2] = 0      # what np.roll wrapped around
    out = np.zeros((H, W, 4), np.float32)
    for c in range(3):
        out[..., c] = GREEN[c] + (255 - GREEN[c]) * fill
    out[..., 3] = 255 * np.maximum(np.maximum(edge, fill), shadow)
    return out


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


def main():
    fonts = [ImageFont.truetype(sys.argv[1], size * SS) for size in (46, 58)]
    preview = Path(sys.argv[3]) if len(sys.argv) > 3 and sys.argv[2] == "--preview" else None
    data = b""
    for name, sprites in (("spr_gam_pv700.spr", PV700), ("spr_gam_pv741.spr", PV741)):
        used = []
        sheet = Image.new("RGBA", (2048, 2048 * 2), (30, 90, 50, 255))
        for tex, x, y, w, h, lines, *keep in sprites:
            assert x % 4 == 2 and y % 4 == 2, (name, x, y)
            top = keep[0] if keep else 0
            px = draw(w, h, lines, top, *fonts)[top:]
            H, W, _ = px.shape
            bx, row = (x - 2) // 4, (y - 2 + top) // 4
            for t, a, b, c, d in used:              # two sentences never share a block
                assert t != tex or bx >= a + c or a >= bx + W // 4 or row >= b + d or b >= row + H // 4, (name, x, y)
            used.append((tex, bx, row, W // 4, H // 4))
            by = SIZES[name, tex] // 4 - row - H // 4
            data += struct.pack(">32s5I", name.encode(), tex, bx, by, W // 4, H // 4) + dxt5(px[::-1])
            if preview:
                im = Image.fromarray(px.astype(np.uint8), "RGBA")
                sheet.alpha_composite(im, (x - 2, y - 2 + top + (2048 if tex else 0) if tex < 2 or name != "spr_gam_pv700.spr"
                                           else y - 2 + top + 2048 + 1024 + (0 if tex == 2 else 700)))
        if preview:
            sheet.convert("RGB").save(preview / (name[:-4] + "_fr.png"))
    out = ROOT / "lang" / "tutorial_fr.bin"
    out.write_bytes(b"TBFR" + struct.pack(">I", len(data)) + zlib.compress(data, 9))
    print(f"{out}: {len(PV700) + len(PV741)} sentences, {out.stat().st_size} bytes ({len(data)} unpacked)")


if __name__ == "__main__":
    main()
