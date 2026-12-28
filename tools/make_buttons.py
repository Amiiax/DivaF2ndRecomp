"""Buttons and screen titles that are pictures in the game, in the other languages.

Draws our words at the places of the English ones into lang/buttons.bin, which
is embedded in the exe; port/mods.cpp writes them into the player's own copy of
the textures. Our drawings and positions only, nothing of the game's pictures.
Same format as lang/tutorial.bin (see make_tutorial.py), each name with
its language in front: "fr:spr_gam_win.spr".

Usage: python tools/make_buttons.py FONT.ttf KR.ttf SC.ttf AR.ttf HE.ttf TH.ttf HI.ttf [--preview FILE.png]
  (Pillow, numpy, those of shape.py; fonts used, SIL OFL: M PLUS Rounded 1c Medium,
  Noto Sans KR for "ko", Noto Sans SC for "zh" and "zhs", Noto Sans Arabic, Hebrew, Thai, Devanagari)
"""
import io
import re
import struct
import sys
import zlib

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

from make_font import languages
from make_tutorial import ROOT, dxt5
from shape import RTL, SCRIPT, words as shaped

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
    ("spr_gam_win", 4, 512, (255, 255, 168, 128), "left"): [      # half transparent; the line under it is not touched
        (450, 338, 124, 24, 4, 23, "UNLOCKED"),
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
    ("spr_rslt_menu", 5, 2048, ORANGE, "left"): [
        (774, 1494, 176, 24, 2, 21, "HIGH SCORE"),
    ],
    ("spr_rslt_menu", 5, 2048, 254, ""): [
        (466, 1654, 148, 20, 1, 19, "Edit Play"),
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
        (826, 1922, 134, 22, 1, 20, "Favorites"),         # "Favorited", in fact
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
    ("spr_sel_start", 3, 1024, 255, "right"): [       # the kinds of notes and their sounds
        (1554, 914, 70, 18, 1, 17, "BUTTON:"),
        (1630, 906, 70, 18, 1, 17, "HOLD:"),
        (1930, 366, 68, 16, 0, 16, "DOUBLE:"),
        (1706, 906, 70, 18, 1, 17, "FLICK:"),
        (1782, 894, 70, 18, 1, 17, "LINK:"),
        (1858, 894, 70, 18, 1, 17, "D-STAR:"),
    ],
    ("spr_sel_start", 3, 1024, 239, "left"): [
        (718, 822, 176, 26, 2, 24, "BONUS EVENT "),
        (1402, 914, 146, 20, 1, 19, "BUTTON SOUNDS "),
        (1934, 886, 58, 20, 1, 19, "SKIN"),
        (914, 930, 144, 14, 3, 13, "EQUIP"),          # above its line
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
    ("spr_gam_gadget02vr", 1, 512, 255, ""): [        # Live Studio
        (594, 382, 104, 22, 2, 20, "CUSTOMIZE"),
        (594, 478, 62, 20, 2, 17, "REPEAT"),
        (514, 478, 74, 20, 2, 17, "SHUFFLE"),
        (186, 478, 78, 26, 2, 23, "START"),
        (2, 478, 178, 26, 3, 22, "Live Tracks"),
        (838, 478, 122, 30, 3, 22, "Playlist"),
        (698, 478, 136, 32, 3, 21, "Customize"),
    ],
    ("spr_gam_gadget02vr", 1, 512, 62, ""): [         # its tabs when they are not chosen
        (294, 382, 174, 24, 1, 20, "Live Tracks"),
        (474, 382, 116, 24, 1, 20, "Playlist"),
    ],
    ("spr_gam_gadget02vr", 2, 512, 255, ""): [        # what to do with a playlist
        (174, 470, 112, 32, 3, 21, "Reorder"),
        (410, 402, 92, 36, 3, 21, "Delete"),
        (290, 466, 60, 32, 3, 21, "Edit"),
        (2, 470, 168, 36, 3, 21, "Change Name"),
    ],
    ("spr_pv_info", 3, 256, 63, ""): [                # Unlockables: its two tabs, chosen and not (dark on both: the tabs are pale)
        (2, 118, 222, 32, 4, 24, "Song-specific"),
        (230, 118, 216, 28, 2, 22, "Song-specific"),
        (318, 150, 122, 28, 4, 24, "Shared"),
        (318, 182, 116, 24, 1, 21, "Shared"),
    ],
    ("spr_gam_gadget02edit", 3, 512, 255, ""): [      # the songs an Edit can use
        (210, 374, 184, 26, 3, 23, "Video Track"),
    ],
    ("spr_gam_gadget02edit", 4, 256, 63, ""): [
        (2, 74, 180, 24, 0, 19, "Video Track"),
    ],
    ("spr_gam_gadget01", 2, 256, 255, ""): [          # Alarm Clock and Kitchen Timer
        (534, 190, 182, 26, 3, 23, "Alarm Sounds"),
        (674, 34, 186, 26, 3, 23, "Video Track"),
        (406, 34, 264, 28, 1, 25, "Alarm Clock"),
        (658, 2, 280, 28, 1, 25, "Kitchen Timer"),
        (2, 34, 400, 28, 2, 22, "Alarm rings at the time set."),
        (2, 2, 652, 28, 2, 22, "Alarm rings after set amount of time passes."),
    ],
    ("spr_gam_gadget01", 2, 256, 63, ""): [
        (370, 230, 176, 24, 1, 20, "Alarm Sounds"),
        (722, 182, 180, 24, 0, 19, "Video Track"),
    ],
    ("spr_gam_gadget02", 1, 1024, 255, ""): [         # Jukebox
        (674, 866, 104, 22, 2, 20, "CUSTOMIZE"),
        (754, 894, 64, 20, 2, 18, "REPEAT"),
        (670, 894, 78, 20, 2, 18, "SHUFFLE"),
        (278, 866, 78, 28, 1, 25, "START"),
        (822, 894, 50, 20, 2, 18, "ROOM"),                # to hear it there
        (198, 834, 188, 28, 4, 24, "Alarm Sounds"),
        (390, 834, 178, 26, 3, 23, "Live Tracks"),
        (574, 830, 122, 30, 3, 23, "Playlist"),
        (2, 834, 190, 26, 3, 23, "Video Track"),
        (702, 830, 112, 32, 3, 22, "Reorder"),
        (818, 826, 92, 32, 2, 21, "Delete"),
        (962, 478, 60, 32, 3, 22, "Edit"),
        (854, 790, 136, 32, 2, 22, "Customize"),
        (742, 482, 168, 36, 2, 22, "Change Name"),
    ],
    ("spr_gam_gadget02", 1, 1024, 63, ""): [
        (486, 378, 184, 24, 2, 21, "Alarm Sounds"),
        (674, 378, 174, 24, 1, 20, "Live Tracks"),
        (554, 866, 116, 24, 0, 20, "Playlist"),
        (294, 378, 186, 24, 1, 20, "Video Track"),
    ],
    ("spr_vr_win", 3, 256, 255, ""): [            # Photo Studio
        (190, 174, 172, 28, 2, 20, "Image Setup"),
        (158, 214, 72, 20, 1, 18, "Menu"),
    ],
    ("spr_vr_win", 2, 512, 255, ""): [
        (234, 474, 158, 24, 2, 20, "Pose Setup"),
        (2, 474, 228, 24, 2, 20, "Load Arrangement"),
        (238, 442, 222, 26, 2, 20, "Edit Arrangement"),
        (2, 442, 232, 26, 2, 20, "Save Arrangement"),
    ],
    ("spr_vr_win", 2, 512, (16, 195, 206), ""): [
        (398, 474, 82, 20, 1, 17, "SHUTTER"),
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
        (2, 186, 170, 34, 1, 28, "Edit Play"),
        (2, 226, 156, 30, 1, 28, "Jukebox"),
    ],
    ("spr_cmn_info", 3, 128, 0, "left"): [
        (2, 2, 80, 34, 1, 28, "Play"),
    ],
}

# The "s" of the Jukebox's tab "MP3s", chosen and not (spr_gam_gadget02, texture 1), wiped where the plural has none: x, y, w, h
MP3S = [(252, 864, 20, 32), (848, 864, 20, 28)]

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

# The title screen (spr_adv_cmn, texture 1, 2048 high): (x, y, w, h, x and y of the word, its w and h, top and foot of
# the capitals, style, word)
TITLE = [
    (1334, 982, 676, 60, 6, 2, 664, 54, 7, 45, "start", "PRESS START BUTTON"),
    (1030, 762, 728, 108, 32, 29, 664, 54, 7, 45, "halo", "PRESS START BUTTON"),
    (1502, 874, 324, 96, 32, 31, 260, 32, 3, 30, "on", "LOAD GAME"), (1642, 642, 268, 36, 4, 2, 260, 32, 3, 30, "off", "LOAD GAME"),
    (1030, 982, 300, 96, 32, 32, 236, 32, 3, 30, "on", "NEW GAME"), (1762, 758, 242, 36, 3, 2, 236, 32, 3, 30, "off", "NEW GAME"),
    (1642, 538, 230, 98, 32, 32, 166, 32, 3, 30, "on", "IMPORT"), (1746, 206, 172, 38, 3, 2, 166, 32, 3, 30, "off", "IMPORT"),
]
# ... a style: colour and alpha of the letters, of the edge, its width; alpha and width of the soft light around
TITLE_STYLE = {
    "start": ((230, 244, 245, 220), (71, 184, 192, 250), 2, 230, 3), "halo": ((55, 188, 193, 35), (167, 233, 236, 46), 3, 60, 12),
    "on": ((255, 255, 255, 255), (68, 207, 211, 255), 2.6, 50, 12), "off": ((74, 94, 99, 255), (255, 255, 255, 102), 3, 0, 1),
    "demo": ((255, 255, 255, 255), (28, 32, 46, 110), 1.5, 90, 2),
}
# ... during the demo (spr_adv_demo, texture 0, 512 x 128): the word stands on a stroke with two dashes
DEMO = (2, 2, 312, 34, 6, 0, 260, 34, 4, 18, "demo", "PRESS START BUTTON")
STROKE = [[(0, 20.5), (200, 20), (272, 23.5), (271, 28), (0, 28)], [(278, 24), (281, 24), (279, 28), (276, 28)],
          [(284, 24), (287, 24), (285, 28), (282, 28)], [(291, 24.5), (301, 25), (300, 28), (289, 28)], [(304, 26), (306, 26), (305, 28), (303, 28)]]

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
# ... the labels of the items, before and after a song: (archive, its height, x, y, colour, word)
MAGENTA, TEAL = (90, 176, 204, 255), (170, 143, 19, 255)
LABELS = [
    ("spr_sel_start", 256, 2, 118, MAGENTA, "CHALLENGE ITEM"), ("spr_sel_start", 256, 154, 118, TEAL, "HELP ITEM"),
    ("spr_rslt_menu", 32, 2, 2, MAGENTA, "CHALLENGE ITEM"), ("spr_rslt_menu", 32, 154, 2, TEAL, "HELP ITEM"),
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
# The pages of the two mini-games of the DIVA Room, textures of format 11 where only the alpha draws the letters:
# (archive, texture, its height, x, y, w, h, height of the capitals, feet of the rows, side, word)
MINI = [
    ("spr_gam_mini01rule", 0, 512, 854, 142, 104, 24, 15, (18,), "right", "next"),
    ("spr_gam_mini01rule", 0, 512, 2, 194, 496, 28, 17, (22,), "left", "rps"),
    ("spr_gam_mini01rule", 0, 512, 2, 98, 640, 92, 17, (22, 54, 86), "left", "win"),
    ("spr_gam_mini01rule", 0, 512, 2, 2, 644, 92, 17, (22, 54, 86), "left", "lose"),
    ("spr_gam_mini01rule", 0, 512, 566, 378, 248, 24, 15, (18,), "left", "goal"),
    ("spr_gam_mini01rule", 0, 512, 502, 194, 272, 28, 18, (22,), "", "choose"),
    ("spr_gam_mini01", 0, 1024, 2, 2, 426, 34, 20, (25,), "", "press"),
    ("spr_gam_mini02rule", 1, 256, 886, 230, 104, 24, 15, (18,), "right", "next"),
    ("spr_gam_mini02rule", 1, 256, 2, 34, 800, 88, 17, (22, 73), "left", "song"),
    ("spr_gam_mini02rule", 1, 256, 2, 126, 800, 44, 17, (28,), "left", "stick"),
    ("spr_gam_mini02rule", 1, 256, 2, 174, 788, 80, 17, (22, 73), "left", "gauge"),
    ("spr_gam_mini02rule", 1, 256, 2, 2, 812, 28, 17, (22,), "left", "tempo"),
    ("spr_gam_mini02rule", 2, 256, 2, 226, 92, 24, 15, (18,), "", "push"),
    ("spr_gam_mini02rule", 1, 256, 818, 2, 92, 28, 17, (22,), "", "flick"),
]
# ... where "_" is: the colours of the whole rows are drawn again, (x, y, w, h) in whole cells of 8
SYMBOL = {"song": (0, 32, 800, 96), "stick": (0, 120, 800, 48)}
# What the character calls out, in spr_gam_mini01's texture 0: (x, y, w, h, word)
CHANT = [(666, 270, 156, 84, "chant1"), (406, 530, 180, 80, "chant2"), (826, 234, 156, 84, "again1"),
         (2, 538, 204, 80, "again2"), (490, 274, 172, 84, "look1"), (210, 538, 192, 80, "look2")]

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
        for level in levels:
            out += two_channels(name, tex, height, x, y, c, level)
    return out


def two_channels(name, tex, height, x, y, px, level):
    """Record for one level of a piece of a texture of format 11, given as Y, Cb, Cr, alpha."""
    h, w = px.shape[:2]
    if level:
        px = px.reshape(h // 2, 2, w // 2, 2, 4).mean((1, 3))
    s = 4 << level
    b = np.concatenate([bc4(px[::-1, :, i]) for i in ((1, 2) if level else (0, 3))], 1)
    return struct.pack(">32s5I", name, level << 16 | tex, x // s, (height - y - h) // s, w // s, h // s) + b.tobytes()


def ycc(rgba):
    r, g, b, a = np.moveaxis(np.asarray(rgba, np.float32), -1, 0)
    y = 0.299 * r + 0.587 * g + 0.114 * b
    return np.stack((y, 128 + (b - y) * 0.564, 128 + (r - y) * 0.713, a), -1)


def symbol(kind):
    """The mini-game's marks, 32 px high: the round one to press (32 wide), the arrow to follow (16 wide)."""
    im = Image.new("RGBA", ((32 if kind == "song" else 16) * SS, 32 * SS), (40, 70, 70, 0))
    d, k = ImageDraw.Draw(im), lambda *v: [i * SS for i in v]
    if kind == "song":
        d.ellipse(k(2, 2, 30, 30), (40, 90, 90, 255))
        d.ellipse(k(4, 3.5, 28, 27.5), (110, 235, 225, 255))
        d.ellipse(k(8, 7.5, 24, 23.5), None, (60, 180, 175, 255), SS)
    else:
        d.polygon(k(8, 0, 15, 12, 11, 12, 11, 31, 5, 31, 5, 12, 1, 12), (40, 90, 90, 255))
        d.polygon(k(8, 2.5, 12.7, 10.8, 9.7, 10.8, 9.7, 29.7, 6.3, 29.7, 6.3, 10.8, 3.3, 10.8), (110, 235, 225, 255))
    return ycc(im.resize((im.width // SS, 32), Image.BOX))


def rows(texts, w, h, cap, feet, side, font, mark=None):
    """The coverage (h, w) of rows of words in one size, and where the mark stands for "_" (x, middle)."""
    room = mark.shape[1] + 14 if mark is not None else 0     # it stands on a multiple of 8
    wide = max(font.getlength(t.replace("_", "")) + (room * 200 / cap if "_" in t else 0) for t in texts)
    ky = cap / -font.getbbox("H", anchor="ls")[1]
    kx = min(ky * 1.12, (w - 2) / wide)      # as wide as the game's
    if kx < ky * 0.7:                                # rather smaller than too narrow
        print(f"  smaller ({kx / ky / 0.7:.2f}): {texts}")
        ky = kx / 0.7
    out, at = np.zeros((h, w), np.float32), None
    for text, foot in zip(texts, feet):
        total = font.getlength(text) * kx
        x = {"left": 1, "right": w - 1 - total}.get(side, (w - total) / 2)
        for i, part in enumerate(text.split("_")):
            if i:                                    # the sprites start at 2 px of a cell
                mx = int(-(-(x + 5) // 8) * 8 - 2) if x > 1 else 6
                at, x = (mx, foot - round(cap / 2)), mx + mark.shape[1] + 4
                part = part.lstrip() if part.lstrip()[:1].isalnum() else part
            elif mark is not None:
                part = part.rstrip()
            if not part:
                continue
            x0, y0, x1, y1 = font.getbbox(part, anchor="ls")
            im = Image.new("L", (x1 - x0, y1 - y0))
            ImageDraw.Draw(im).text((-x0, -y0), part, 255, font, "ls")
            big = Image.new("L", (w * SS, h * SS))
            big.paste(im.resize((round((x1 - x0) * kx * SS), round((y1 - y0) * ky * SS)), Image.LANCZOS),
                      (round((x + x0 * kx) * SS), max(0, round((foot + y0 * ky) * SS))))
            out = np.maximum(out, np.asarray(big.resize((w, h), Image.BOX), np.float32))
            x += font.getlength(part) * kx
    return out, at


def chant(text, w, h, font):
    """Teal letters in a white glow."""
    a = rows([text], w - 26, h, 38, (59,), "", font)[0] / 255
    a = np.pad(a, ((2, (h + 5) // 4 * 4 - h - 2), (15, (w + 5) // 4 * 4 - w + 11)))
    edge = np.max([np.roll(a, (round(4 * np.sin(k * np.pi / 8)), round(4 * np.cos(k * np.pi / 8))), (0, 1)) for k in range(16)], 0)
    glow = np.asarray(Image.fromarray((np.maximum(a, edge) * 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(3)), np.float32)
    teal, white = (ycc([[c]])[0, 0] for c in ((10, 132, 126, 255), (255, 255, 255, 255)))
    px = teal * a[..., None] + white * (1 - a[..., None])
    px[..., 3] = np.maximum(a * 255, (glow * 1.25).clip(0, 255))
    return px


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


# The blackboard on the Tutorial's card (spr_sel_pvsw, texture 0, 512 high; the card is at 602, 2), seen askew: where the
# three lines start (x, foot, room), their slope, the trail of the note that comes down.
CARD = [(27, 99.5, 108), (5, 132.5, 130), (5, 159.5, 118)]
SLOPE = 0.2557
TRAIL = [(138.5, 44), (142, 60), (146, 78), (148.5, 92), (147.5, 108), (145, 127)]


def card(lines, font):
    """Records' places and blocks (block column, row from the bottom, DXT5): the lines on the board's green."""
    a = Image.new("L", (168 * SS, 176 * SS))
    cap = -font.getbbox("H", anchor="ls")[1]
    c = 1 / (1 + SLOPE ** 2) ** 0.5
    k = min(14 / cap, *(room / c / font.getlength(t) for t, (_, _, room) in zip(lines, CARD)))      # one size for all
    ky = max(k, 11 / cap)
    for text, (x, foot, _) in zip(lines, CARD):
        x0, y0, x1, y1 = font.getbbox(text, anchor="ls")
        w = Image.new("L", (x1 - x0 + 40, y1 - y0 + 40))
        ImageDraw.Draw(w).text((20 - x0, 20 - y0), text, 255, font, "ls")
        # each point of the picture, in the word's own axes
        s = 1 / SS
        w = w.transform(a.size, Image.AFFINE, (
            c * s / k, -SLOPE * c * s / k, 20 - x0 - (c * x - SLOPE * c * foot) / k,
            SLOPE * c * s / ky, c * s / ky, 20 - y0 - (SLOPE * c * x + c * foot) / ky), Image.BICUBIC)
        a.paste(255, mask=w)
    line = Image.new("L", a.size)
    ImageDraw.Draw(line).line([(x * SS, y * SS) for x, y in TRAIL], 255, round(1.8 * SS), "curve")
    a, line = (np.asarray(i.resize((168, 176), Image.BOX), np.float32) / 255 for i in (a, line))
    for by in range(10, 43):
        for bx in range(0, 42):
            x, y = bx * 4 - 2, by * 4 - 2        # the card is at 2 px of a block
            low = [f - SLOPE * (x + 2 - x0) for x0, f, _ in CARD]
            if not low[0] - 20 < y + 2 < low[2] + 9 or x > 164 or (x < 21 and 84 < y < 108) or (y > 125 and x > 129):
                continue                         # the board's edge, the round symbol, the falling note stay
            cells = (slice(max(y, 0), y + 4), slice(max(x, 0), x + 4))
            t, ink = a[cells], (238, 244, 238)
            if x > 134:
                t, ink = line[cells] * min(1, (y - 30) / 50), (112, 66, 40)
            t = np.pad(t, ((4 - t.shape[0], 0), (4 - t.shape[1], 0)))[::-1].reshape(-1)
            g = (2, 93.2 - 0.0146 * x - 0.0519 * y, 24.7 - 0.0141 * x - 0.0739 * y)
            ends = [int(e[0]) >> 3 << 11 | int(e[1] + 1) >> 2 << 5 | int(e[2]) >> 3 for e in (ink, g)]
            code = np.array([1, 3, 2, 0])[np.rint(t * 3).astype(int)]            # 1 = the board ... 0 = the ink
            if ends[0] < ends[1]:
                ends, code = ends[::-1], code ^ 1
            bits = int((code.astype(np.uint64) << (2 * np.arange(16, dtype=np.uint64))).sum())
            yield 150 + bx, 127 - by, struct.pack("<BB6xHHI", 255, 255, *ends, bits)


def title(text, w, h, x, y, tw, th, top, foot, style, font):
    """A word of the title screen in its edge and its light, with the 2 px margin: DXT5 blocks, bottom row first."""
    ink, line, width, light, blur = TITLE_STYLE[style]
    W, H = (w + 5) // 4 * 4, (h + 5) // 4 * 4
    a = np.zeros((H, W), np.float32)
    t = alpha(text, tw, th, top, foot, font, "")[2:, 2:] / 255
    t = t[:H - y - 2, :W - x - 2]
    a[y + 2:y + 2 + t.shape[0], x + 2:x + 2 + t.shape[1]] = t
    if style == "demo":
        s = Image.new("L", (W * SS, H * SS))
        for p in STROKE:
            ImageDraw.Draw(s).polygon([((i + 2) * SS, (j + 2) * SS) for i, j in p], 255)
        a = np.maximum(a, np.asarray(s.resize((W, H), Image.BOX), np.float32) / 255)
    ring = [(width * r * np.sin(k * np.pi / 12), width * r * np.cos(k * np.pi / 12)) for k in range(24) for r in (0.5, 1)]
    edge = np.maximum(a, np.max([np.roll(a, (round(i), round(j)), (0, 1)) for i, j in ring], 0))
    soft = np.asarray(Image.fromarray((edge * 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(blur)), np.float32) / 255
    A = np.maximum(np.maximum(line[3] * edge, light * soft) * (1 - a) + ink[3] * a, 0)
    if style == "halo":
        A = np.minimum(light * soft, line[3]) * (1 - a) + ink[3] * a
    A[:2] = A[-2:] = 0
    blocks = lambda p: p[::-1].reshape(H // 4, 4, W // 4, 4).transpose(0, 2, 1, 3).reshape(-1, 16)
    code = np.array([0, 2, 3, 1])[np.rint(blocks(a) * 3).astype(int)]           # 0 = the edge ... 1 = the letters
    if style != "off":
        code = np.where((blocks(edge) < 0.3) & (style == "on"), 2, code)         # the light: paler than the edge
    out = np.zeros((len(code), 16), np.uint8)
    out[:, :8] = bc4(A[::-1])
    ends = [c[0] >> 3 << 11 | c[1] >> 2 << 5 | c[2] >> 3 for c in (line, ink)]
    if ends[0] < ends[1]:                    # the first end must be the greater one
        ends, code = ends[::-1], np.array([1, 0, 3, 2])[code]
    out[:, 8:12] = np.frombuffer(struct.pack("<HH", *ends), np.uint8)
    out[:, 12:] = (code.astype(np.uint32) << (2 * np.arange(16, dtype=np.uint32))).sum(1, dtype=np.uint32).astype("<u4").view(np.uint8).reshape(-1, 4)
    return W, H, out.tobytes()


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


def mp3s(lang):
    return b"".join(struct.pack(">32s5I", f"{lang}:spr_gam_gadget02.spr".encode(), 1, x // 4, 1024 - y - h, w // 4, h) + bytes(4 * w * h)
                    for x, y, w, h in MP3S)


def main():
    round_, kr, sc = (ImageFont.truetype(p, 200) for p in sys.argv[1:4])
    for f in (kr, sc):
        f.set_variation_by_axes([500])
    langs = {c: (dict(re.findall(r"^button\.(.*?)\t(.*?)\r?$", raw, re.M)), {"ko": kr, "zh": sc, "zhs": sc}.get(c, round_))
             for c, raw in languages().items()}
    for c, path in zip(SCRIPT, sys.argv[4:8]):
        font, words = shaped(c, langs[c][0], path, sys.argv[1])
        langs[c] = words, ImageFont.truetype(io.BytesIO(font), 200)
        if c in RTL and "(of" in words:              # around a number: the first word is on the right
            words["(of"], words["Tracks)"] = words["Tracks)"], words["(of"]
    for words, font in langs.values():                   # a letter the font lacks would vanish silently
        absent = bytes(font.getmask("\U0010fffe"))
        for c in set("".join(words.values())) - set(" /_"):
            assert bytes(font.getmask(c)) != absent, f"not in the font: {c}"
    data, n, show = b"", 0, []
    for (name, tex, height, ink, side), places in SHEETS.items():
        ink, full = (ink[:3], ink[3] / 255) if isinstance(ink, tuple) and len(ink) == 4 else (ink, 1)
        for x, y, w, h, top, foot, word in places:
            assert x % 4 == 2 and y % 4 == 2, (name, x, y)
            for lang, (words, font) in langs.items():
                text = words.get(word.rstrip())
                if not text:
                    continue
                if lang in RTL and h <= 40:          # on one line, the first word is on the right
                    text = "/".join(text.split("/")[::-1])
                if word[-1] == " ":
                    text = text.replace("-/", "-").replace("/", "" if font is sc or lang == "th" else " ")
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
                px[..., :3] = ink
                px[..., 3] = a * full
                n += 1
                show.append((ink, a, lang))
                if name in ("spr_edit_menu", "spr_gam_gadget02"):      # plain RGBA textures
                    data += struct.pack(">32s5I", f"{lang}:{name}.spr".encode(), tex, (x - 2) // 4, height - y + 2 - H, W // 4, H)
                    data += px[::-1].round().astype(np.uint8).tobytes()
                    continue
                b = np.frombuffer(dxt5(px[::-1]), np.uint8).reshape(-1, 16).copy()
                r, g, l = ink if isinstance(ink, tuple) else (ink,) * 3      # one colour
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
                t = alpha(words[word], w - 4, h, -1, 10, font, "") / 255      # tails too: one size for all
                a[y:y + h, x:x + w] = t[:h, :w]
                data += flat(f"{lang}:spr_edit_cmn.spr".encode(), tex, H, [(x, y + i, w) for i in range(0, h, 8)], a, DARK, ink)
                n += 1
        for name, H, x, y, ground, word in LABELS:
            if words.get(word):
                a = np.zeros((H, 512), np.float32)
                x0, y0 = x + 18, y + 2               # after the mark, above the label's edge
                t = alpha(words[word], 114, 12, 2, 11, font, "") / 255
                a[y0:y0 + 12, x0 + 4:x0 + 118] = t[2:14, 2:]
                edge = np.max([np.roll(a, (i, j), (0, 1)) for i in (-1, 0, 1) for j in (-1, 0, 1)], 0)[..., None] * 0.6
                px = np.array(ground) * (1 - edge) + np.array((40, *ground[1:])) * edge      # a dark outline
                px = px * (1 - a[..., None]) + np.array((255, 128, 128, 255)) * a[..., None]
                key, y8 = f"{lang}:{name}.spr".encode(), y0 // 8 * 8
                data += two_channels(key, 0, H, x0, y0, px[y0:y0 + 12, x0:x0 + 124], 0)
                data += two_channels(key, 0, H, x0 + 4, y8, px[y8:y8 + 16, x0 + 4:x0 + 124], 1)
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
        for name, tex, height, x, y, w, h, cap, feet, side, word in MINI:
            text = words.get("mini " + word)
            if not text:
                continue
            mark = symbol(word) if word in SYMBOL else None
            side = "right" if lang in RTL and len(feet) > 1 else side
            a, at = rows(text.split("/"), w, h, cap, feet, side, font, mark)
            white = name == "spr_gam_mini01" or word in ("next", "choose", "push", "flick")
            px = np.empty((height, x + w + 16, 4), np.float32)
            px[:] = (255, 128, 128, 0) if white else (40, 106, 134, 0)
            px[y:y + h, x:x + w, 3] = a
            if at:
                mx, my = x + at[0], max(y - 2, y + at[1] - 16)
                px[my:my + 32, mx:mx + mark.shape[1]] = np.where(mark[..., 3:] > 0, mark, px[my:my + 32, mx:mx + mark.shape[1]])
            W, H, key = (w + 5) // 4 * 4, (h + 5) // 4 * 4, f"{lang}:{name}.spr".encode()
            if white and word == "next":
                W = 104                              # its arrow stays
            data += two_channels(key, tex, height, x - 2, y - 2, px[y - 2:y - 2 + H, x - 2:x - 2 + W], 0)
            if at:
                x, y, w, h = SYMBOL[word]
                data += two_channels(key, tex, height, x, y, px[y:y + h, x:x + w], 1)
            n += 1
        if words.get("mini sync"):                   # the name of the gauge, on its dark plate
            data += struct.pack(">32s5I", f"{lang}:spr_gam_mini02.spr".encode(), 2, 780 // 4, (1024 - 72 - 24) // 4, 168 // 4, 24 // 4)
            data += bar([(0, 168, "", words["mini sync"])], 0, 168, 24, 0, [(38, 39, 38, 204)] * 10, font, 4, 18, (228, 246, 246))
            n += 1
        for x, y, w, h, word in CHANT:
            if words.get("mini " + word):
                px, key = chant(words["mini " + word], w, h, font), f"{lang}:spr_gam_mini01.spr".encode()
                data += two_channels(key, 0, 1024, x - 2, y - 2, px, 0)
                x0, y0 = -(-(x - 2) // 8) * 8, -(-(y - 2) // 8) * 8      # the colours: whole cells of 8 of this picture
                px = px[y0 - y + 2:, x0 - x + 2:]
                data += two_channels(key, 0, 1024, x0, y0, px[:px.shape[0] // 8 * 8, :px.shape[1] // 8 * 8], 1)
                n += 1
        for x, y, w, h, tx, ty, tw, th, top, low, style, word in TITLE + [DEMO]:
            if words.get(word):
                W, H, b = title(words[word], w, h, tx, ty, tw, th, top, low, style, font)
                data += struct.pack(">32s5I", f"{lang}:spr_adv_{'demo' if style == 'demo' else 'cmn'}.spr".encode(), int(style != "demo"),
                                    (x - 2) // 4, ((128 if style == "demo" else 2048) - y + 2 - H) // 4, W // 4, H // 4) + b
                n += 1
        if words.get("card"):
            runs = {}
            for bx, by, b in card(words["card"].split("/"), font):
                runs.setdefault(by, []).append((bx, b))
            for by, row in runs.items():
                while row:
                    m = next((i for i in range(1, len(row)) if row[i][0] != row[0][0] + i), len(row))      # side by side
                    data += struct.pack(">32s5I", f"{lang}:spr_sel_pvsw.spr".encode(), 0, row[0][0], by, m, 1) + b"".join(b for _, b in row[:m])
                    row = row[m:]
            n += 1
    homes = []
    for tex, w, h, top, foot, ink, shade, word in HOME:
        for lang, (words, font) in langs.items():
            if words.get(word):
                px = home(words[word], w, h, top, foot, ink, shade, font)
                data += struct.pack(">32s5I", f"{lang}:spr_sel_home.spr".encode(), tex, 0, 64 - h, w // 4, h) + px[::-1].tobytes()
                n += 1
                homes.append((px, list(langs).index(lang), tex - 45))
    data += b"".join(mp3s(lang) for lang in langs if lang != "de")
    if "--preview" in sys.argv:
        sheet = Image.new("RGB", (1400, 50 * len(langs)), (170, 200, 230))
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
            sheet.paste(ink if isinstance(ink, tuple) else (ink,) * 3, (c * 330 + 4, row * 40 + 2), m)
        sheet.save(sys.argv[-1])
    out = ROOT / "lang" / "buttons.bin"
    out.write_bytes(b"TBFR" + struct.pack(">I", len(data)) + zlib.compress(data, 9))
    print(f"{out}: {n} words, {out.stat().st_size} bytes ({len(data)} unpacked)")


if __name__ == "__main__":
    main()
