"""Buttons and screen titles that are pictures in the game, in the nine languages.

Draws our words at the places of the English ones into lang/buttons.bin, which
is embedded in the exe; port/mods.cpp writes them into the player's own copy of
the textures. Our drawings and positions only, nothing of the game's pictures.
Same format as lang/tutorial_fr.bin (see make_tutorial_fr.py), each name with
its language in front: "fr:spr_gam_win.spr".

Usage: python tools/make_buttons.py FONT.ttf [--preview FILE.png]
  (Pillow, numpy; font used: M PLUS Rounded 1c Medium, SIL OFL)
"""
import struct
import sys
import zlib

import numpy as np
from PIL import Image, ImageDraw, ImageFont

from make_tutorial_fr import ROOT, dxt5

LANGS = ("fr", "es", "de", "it", "pt", "nl", "ru", "ja", "zh")
SS = 8
# (archive, texture, its height, white or black): (x, y, w, h, top and foot of the capitals, words); None = English kept
SHEETS = {
    ("spr_gam_win", 4, 512, 255): [
        (826, 110, 46, 24, 1, 22, ("Oui", "Sí", "Ja", "Sì", "Sim", "Ja", "Да", None, "是")),
        (438, 310, 34, 24, 1, 23, ("Non", "No", "Nein", "No", "Não", "Nee", "Нет", None, "否")),
        (626, 110, 194, 24, 1, 22, ("Revenir au jeu", "Volver al juego", "Zurück zum Spiel", "Torna al gioco", "Voltar ao jogo", "Terug naar spel", "Вернуться в игру", "ゲームに戻る", "繼續")),
        (266, 390, 64, 28, 0, 22, ("Rejouer", "Repetir", "Nochmal", "Riprova", "Repetir", "Opnieuw", "Заново", "リトライ", "重試")),
        (2, 390, 258, 28, 1, 23, ("Choix des chansons", "Volver a las canciones", "Zurück zur Songauswahl", "Torna alle canzoni", "Voltar às músicas", "Nummerkeuze", "К выбору песни", "選曲に戻る", "返回選曲")),
    ],
    ("spr_shop_cmn", 1, 512, 255): [
        (794, 2, 48, 28, 1, 23, ("Payer", "Pagar", "Kauf", "Paga", "Pagar", "Koop", "Да", "購入", "購買")),
        (862, 2, 84, 24, 1, 23, ("Annuler", "Cancelar", "Abbruch", "Annulla", "Cancelar", "Annuleer", "Отмена", "やめる", "取消")),
        (550, 114, 100, 20, 0, 18, ("Acheté", "Comprado", "Gekauft", "Acquistato", "Comprado", "Gekocht", "Куплено", "購入済み", "已購買")),
    ],
    ("spr_rslt_menu", 5, 2048, 255): [
        (394, 1678, 56, 24, 2, 21, ("RETOUR", "VOLVER", "ZURÜCK", "INDIETRO", "VOLTAR", "TERUG", "НАЗАД", "戻る", "返回")),
        (822, 1618, 70, 24, 2, 21, ("REJOUER", "REPETIR", "NOCHMAL", "RIPROVA", "REPETIR", "OPNIEUW", "ЗАНОВО", "リトライ", "重試")),
        (898, 1614, 70, 24, 2, 21, ("COURBE", "GRÁFICA", "GRAFIK", "GRAFICO", "GRÁFICO", "GRAFIEK", "ГРАФИК", "グラフ", "曲線")),
    ],
    ("spr_sel_pv", 4, 2048, 255): [
        (1362, 1914, 124, 22, 2, 20, ("VOIR LE CLIP", "VER VÍDEO", "VIDEO ANSEHEN", "GUARDA VIDEO", "VER VÍDEO", "BEKIJK VIDEO", "СМОТРЕТЬ КЛИП", "PV鑑賞", "播放影片")),
        (1938, 1306, 104, 22, 2, 20, ("PERSONNALISER", "PERSONALIZAR", "ANPASSEN", "PERSONALIZZA", "PERSONALIZAR", "AANPASSEN", "НАРЯД", "カスタマイズ", "造型")),
        (966, 1922, 128, 22, 2, 20, ("À DÉBLOQUER", "DESBLOQUEABLES", "FREISCHALTBAR", "SBLOCCABILI", "DESBLOQUEÁVEIS", "TE ONTGRENDELEN", "ОТКРЫТИЯ", "解放条件", "解鎖清單")),
        (1938, 1334, 84, 24, 1, 23, ("JOUER", "JUGAR", None, "GIOCA", "JOGAR", "SPELEN", "ИГРАТЬ", "プレイ", "開始")),
    ],
    ("spr_cmn_info", 2, 512, 0): [
        (2, 114, 228, 30, 1, 28, ("À débloquer", "Desbloqueables", "Freischaltbar", "Sbloccabili", "Desbloqueáveis", "Te ontgrendelen", "Открытия", "解放条件", "解鎖清單")),
        (322, 2, 160, 30, 1, 28, ("Réseau", "Red", "Netzwerk", "Rete", "Rede", "Netwerk", "Сеть", "ネットワーク", "網路")),
        (2, 150, 192, 30, 1, 28, ("Mode Edit", "Modo Edit", "Edit-Modus", "Modalità Edit", "Modo Edit", "Edit-modus", "Режим Edit", "エディットモード", "Edit模式")),
        (2, 74, 258, 34, 1, 28, ("Jeu de rythme", "Juego de ritmo", "Rhythmusspiel", "Gioco musicale", "Jogo de ritmo", "Ritmespel", "Ритм-игра", "リズムゲーム", "節奏")),
        (2, 466, 104, 30, 1, 28, ("Accueil", "Inicio", "Start", "Home", "Início", "Start", "Главная", "ホーム", "主選單")),
        (298, 38, 194, 30, 1, 28, ("Personnaliser", "Personalizar", "Anpassen", "Personalizza", "Personalizar", "Aanpassen", "Наряд", "カスタマイズ", "造型")),
        (322, 226, 108, 32, 1, 28, ("Autres", "Otros", "Andere", "Altro", "Outros", "Overige", "Прочее", "その他", "其他")),
        (178, 186, 150, 36, 1, 28, (None, "Opciones", "Optionen", "Opzioni", "Opções", "Opties", "Параметры", "オプション", "選項")),
        (198, 150, 154, 30, 1, 28, (None, "Récords", "Rekorde", "Record", "Recordes", "Records", "Рекорды", "記録", "成績")),
        (334, 186, 96, 34, 1, 28, ("Boutique", "Tienda", None, "Negozio", "Loja", "Winkel", "Магазин", "ショップ", "商店")),
        (2, 38, 292, 32, 2, 29, ("Réveil", "Despertador", "Wecker", "Sveglia", "Despertador", "Wekker", "Будильник", "目覚まし時計", "時鐘")),
        (266, 74, 214, 34, 1, 28, ("Galerie d'art", "Galería de arte", "Kunstgalerie", "Galleria d'arte", "Galeria de arte", "Galerie", "Галерея", "ギャラリー", "畫廊")),
        (2, 2, 314, 30, 1, 28, ("Minuteur", "Temporizador", "Küchenuhr", "Timer da cucina", "Timer de cozinha", "Kookwekker", "Таймер", "キッチンタイマー", "計時器")),
    ],
    ("spr_cmn_info", 3, 128, 0): [
        (2, 2, 80, 34, 1, 28, ("Jouer", "Jugar", "Spielen", "Gioca", "Jogar", "Spelen", "Играть", "プレイ", "遊玩")),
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
    font = ImageFont.truetype(sys.argv[1], 200)
    data, n, show = b"", 0, []
    absent = bytes(font.getmask("\U0010fffe"))
    for words in SHEETS.values():             # a letter the font lacks would vanish silently
        for c in set("".join(t for w in words for t in w[6] if t)) - {" "}:
            assert bytes(font.getmask(c)) != absent, f"not in the font: {c}"
    for (name, tex, height, ink), words in SHEETS.items():
        for x, y, w, h, top, foot, texts in words:
            assert x % 4 == 2 and y % 4 == 2, (name, x, y)
            for lang, text in zip(LANGS, texts):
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
        sheet = Image.new("RGB", (len(LANGS) * 330, 40 * (len(show) // len(LANGS) + 4)), (70, 90, 110))
        row, last = 0, -1
        for ink, a, lang in show:
            c = LANGS.index(lang)
            row, last = row + (c <= last), c
            m = Image.fromarray(a.astype(np.uint8))
            sheet.paste((ink,) * 3, (c * 330 + 4, row * 40 + 2), m)
        sheet.save(sys.argv[3])
    out = ROOT / "lang" / "buttons.bin"
    out.write_bytes(b"TBFR" + struct.pack(">I", len(data)) + zlib.compress(data, 9))
    print(f"{out}: {n} words, {out.stat().st_size} bytes ({len(data)} unpacked)")


if __name__ == "__main__":
    main()
