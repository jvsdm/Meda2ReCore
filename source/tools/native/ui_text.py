"""ui_text.py - PC build only: the screens' tile-drawn hints ("SELECT MEDAL WITH CURSOR") drawn again from strings
with a TTF font. The GBA ROM does not change.

In the game these lines are art: compressed tiles with the text already drawn, in the shades of a gradient palette
(index 1 = dark ... 15 = bright, no outline). Here each line is rasterized with the chosen font and written over the
tiles that belonged only to that line; an empty cell (tile 0, shared) that gets ink takes a new tile after the
screen's tileset (up to the screen's VRAM limit). The output is build_native/ui_text.c: port_ui_text(screen) writes
those tiles and tilemap cells to VRAM right after the game loads the screen. It holds only pixels drawn from the font
and tile numbers, no game graphics.

  py -3.12 tools/native/ui_text.py --font TTF[@weight[,width]] --preview out.png   (original x new, no build)
  build.py --ui-font TTF[@weight[,width]] [--ui-text FILE] [--ui-style S]          (default: original)

--font: weight / width are the wght / wdth axes of a variable font, e.g. Roboto-VariableFont_wdth,wght.ttf@700,85.
--text: one line per hint, "name = text" (# comments); without it, the game's English text.
--style: sharp (default: drawn at real size with the font's hinting, more contrast, 1 px shadow in index 1),
         sharp-flat (no shadow), smooth (8x supersampled; soft edges, blurry over the green background).

The default (--style hd, platform/pc/port_text.c) draws the lines at the window's resolution instead; SCREENS lists
every screen's lines (their names are the keys of --text / translation/<lang>/ui_text.txt) and button icons.
"""
import argparse
import os
import re
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[2]
SS = 8
# The game's title art ("MEDALS", "MEDABOTS", the medal pages' names): 9 rows of fill in palette indices 3 2 1 1 1 1 1
# 2 3 (bright in the middle), a 1 px rim in index 15 and a drop shadow in index 13, 1 px right and down; the
# capitals' rows are 2-10 of the screen (baseline y 11). Drawn at the window's resolution unless --ui-titles art.
TITLE_STYLE = {"face": "title", "base": 11, "grad": (3, 2, 1, 1, 1, 1, 1, 2, 3), "rim": 15, "drop": 13, "drop_at": (1, 1)}


def title(text, bg, pal, x, x_end, erase, **kw):
    return dict(TITLE_STYLE, bg=bg, pal=pal, x=x, x_end=x_end, text=text, erase=erase + (pal,), **kw)


def page(text, pal, x0, x1):   # x0, x1: the room between the L and R icons (131-205; a translation may be longer)
    """A medal page's name between the L and R icons (centred there), BG0."""
    return title(text, 0, pal, x0, x1, (x0 - 1, 0, x1 + 1, 13), center=(x0 + x1) / 2)


LABEL_TRACK, LABEL_SPACE = -1.0, 3.0   # the labels' pixel font: letters 1 px closer, 3 px between words (as the art)


def skill_style(ink, drop):
    """The skill labels: 5 rows of fill, the top 3 in ink - 1 and the bottom 2 in ink, rim ink + 1, shadow 1 px down."""
    return {"face": "label", "grad": (ink - 1,) * 3 + (ink,) * 2, "rim": ink + 1, "drop": drop, "drop_at": (0, 1),
            "track": LABEL_TRACK, "space": LABEL_SPACE}


def label(text, bg, pal, x, base, grad, rim, box, size=None, only=None, **kw):
    """A label of the art (Lv., CONSUMPTION, MEDAPART NAME...) in the labels' pixel font: fill rows grad, rim (palette
    pal's indices), no shadow; box = the art's word (x0, y0, x1, y1), erased (only those indices of its tiles, if
    given: the tile also holds other art, or the screen shows it again in other places)."""
    ln = {"face": "label", "bg": bg, "pal": pal, "x": x, "base": base, "x_end": 240, "text": text, "grad": tuple(grad),
          "rim": rim, "drop_at": (0, 0), "track": LABEL_TRACK, "space": LABEL_SPACE, "erase": tuple(box) + (pal,)}
    if size:
        ln["size"] = size
    if only:
        ln["erase_only"] = tuple(only)
    return dict(ln, **kw)


# The game's digit sets (rows of fill, rim, where the capitals sit): numbers drawn in the labels' pixel font.
def numbers(tile, count, rows, top, grad, rim, right=1.0):
    """tile: the first digit tile the game passes (draw_number_* / fill_tilemap_pair_or_divide); count: the set's tiles
    (blanked); rows: 1 or 2 cell rows; top: the capitals' top row in the cells; grad, rim: palette indices."""
    return {"tile": tile, "count": count, "rows": rows, "dy": top + len(grad), "grad": tuple(grad), "rim": rim,
            "size": float(len(grad)), "right": right}


GAUGE_DIGITS = dict(count=10, rows=1, top=2, grad=(5,) * 5, rim=7)     # gMedaforceGaugeTiles: 1 tile, rows 2-6
TALL_DIGITS = dict(count=20, rows=2, top=5, grad=(5,) * 5, rim=7)      # gTallDigitTiles: 2 tiles, rows 5-9
LEVEL_DIGITS = dict(count=26, rows=2, top=5, grad=(1, 1, 1, 3, 2, 2), rim=4)   # gSmallDigitTiles: medal level, rows 5-10
LV = dict(grad=(1, 1, 1, 3, 2, 2), rim=4, size=4.0, only=(1, 2, 3, 4))   # "Lv." of NEXT Lv. (beside a level the art stays: Silkscreen has no small v, "Lv." would take 16 px of 10)


def type_word(tile, text):
    """A Medapart type's name in the list's header (gMedapartTypeLabelTiles: 20 tiles a word at cells 16-25 of rows
    0-1 of BG0), drawn as the titles and centred between the L and R icons (x 168)."""
    return dict(TITLE_STYLE, bg=0, tile=tile, cells=20, text=text, dx=0.0, dy=TITLE_STYLE["base"], center=40.0,
                track=0.0, space=-1.0)


SMALL_ICONS = {"Plus_Button": 10, "Minus_Button": 10, "A_Button": 10, "B_Button": 10, "PlusControlPad_Default": 12}   # px (GBA), the user's choice (07/12); the +
# of the medal / Medapart pages sit 3 px left of their "···", centred on the dots' row (same on every page)


MENU_ONLY = (1, 2, 3, 4, 13, 15)   # the titles' colours (fill, highlight, shadow, rim), not the swoosh beside them


def menu_word(tile, text):
    """A field menu entry (gFieldMenu*LabelTiles: 12x2 tiles, the green swoosh at x 0-15, the word from x 16 with
    the titles' colours, the bar on rows 13-15), drawn as the titles; only the word's colours cleared."""
    return dict(TITLE_STYLE, bg=0, tile=tile, cells=24, cols=12, text=text, dx=18.0, dy=TITLE_STYLE["base"],
                track=0.0, space=-1.0, clear=((16, 0, 96, 13), (1, 2, 3, 4, 13, 15)))


def title_word(tile, cells, text):
    """A title menu entry (gTitleMenuBgTiles: 2 rows of tiles from tile, the first row's at x 88): the titles' style
    (fill rows 3 2 1 1 1 1 1 2 3 from 2 px under the tile's top, rim 15, shadow 13), centred on the screen (x 120)."""
    return dict(TITLE_STYLE, bg=0, tile=tile, cells=cells, cb=0x4000, text=text, dx=0.0, dy=TITLE_STYLE["base"],
                center=32.0, track=0.0, space=-1.0)


# title screen: the labels' font at 85% of the art's 7 rows (the user's choice, 07/12; Roboto looked off there)
COPYRIGHT = {"face": "label", "bg": 0, "pal": 4, "center": 120.0, "x": 0, "x_end": 240, "grad": (1, 1, 1, 1, 4, 3, 3),
             "rim": 5, "drop_at": (0, 0), "track": LABEL_TRACK, "space": LABEL_SPACE, "size": 6.0,
             "wide": 0.8}   # narrowed to about the art's 138 px


def vehicle_word(tile, text):
    """A vehicle's name in the vehicle menu (gVehicleMenuNameTiles at BG tile 0x7C, palette 14: dark ink 15 on index
    1, the game's capitals on rows 4-10 from the name's first tile), in the message font as the dialogue."""
    return {"face": "msg", "bg": 0, "tile": tile, "cells": 0, "text": text, "dx": 1.5, "dy": 10.2, "grad": (15,),
            "rim": 0, "track": 0.0, "space": -1.0}


def stat_word(tile, text):
    """A Medapart stat label (gMedapartStatLabelTiles: 12 tiles a word, the game puts it on BG1): rows 2-6, rim 3."""
    return dict(bg=1, tile=tile, cells=12, text=text, dx=1, dy=7, grad=(1, 1, 1, 2, 2), rim=3, size=5.0)

def panel_entry(text, base, box):
    """A shop panel entry (BUY MEDAPARTS...): the dialogue's font at SemiBold (face "menu": a selection menu, the
    dialogue's weight was too thin), black (index 1 of palette 2), on the yellow band (the user's choice, 07/12); the
    art's letters (indices 3-15 of their cells, palette 4) cleared to the band."""
    return {"face": "menu", "bg": 1, "x": box[0] + 1, "base": base, "x_end": 96, "text": text, "pal": 2, "grad": (1,),
            "rim": 0, "drop_at": (0, 0), "track": 0.0, "space": -1.0, "erase": tuple(box) + (4,),
            "erase_only": tuple(range(3, 16))}


def button_word(tile, text, center, dy, box):
    """A part type on its shop button, in the labels' pixel font (fill 1 1 1 2 2, rim 3 of the cell's palette: yellow
    on palette 5, cyan when the game highlights it with 6); tied to a tile of its own, the art's letters erased."""
    return {"face": "label", "bg": 2, "tile": tile, "text": text, "center": center, "dx": 0.0, "dy": float(dy),
            "grad": (1, 1, 1, 2, 2), "rim": 3, "size": 5.0, "track": LABEL_TRACK, "space": LABEL_SPACE,
            "erase": box, "erase_only": (1, 2, 3)}


def link_screen(name, folder, palette, tiles, maps, lines):
    """A menu screen of the usual form: its tiles at BG char base 1, BG1 (the words) / BG2 / BG3 at blocks 0x1E-0x1C."""
    return {"name": name, "folder": folder, "palette": palette, "bg": 1, "bgcnt": 0x1E05,
            "bgcnts": (0x500, 0x1E05, 0x1D06, 0x3C07), "loads": [(tiles, 0x06004000)], "blend": True,
            "layers": [(bg, off, 0, 0x4000) for bg, off in maps], "lines": lines, "icons": []}


def link_entry(text, base):
    """An entry of the link menu, on its green bar: as the shop's (panel_entry), in the art's navy (palette 1, 15)."""
    return {"face": "menu", "bg": 1, "x": 24, "base": base, "x_end": 133, "text": text, "pal": 1, "grad": (15,),
            "rim": 0, "drop_at": (0, 0), "track": 0.0, "space": -1.0, "erase": (22, base - 9, 134, base + 2, 1),
            "erase_only": tuple(range(1, 16))}


def test_entry(text, base):
    """An entry of the test mode: the labels' face, yellow to orange with a dark red rim (palette 1)."""
    return label(text, 1, 1, 33, base, (1, 1, 1, 2, 2), 3, (32, base - 7, 156, base + 1), only=(1, 2, 3), x_end=156)


SCREENS = [   # index = the screen number passed to port_ui_text(): 0 Medals list, 1 Yes / No, 2 Medal's Ability page
    {
        "numbers": [numbers(0x314, **LEVEL_DIGITS)],
        "name": "medals",
        "tiles": 0x4E7264,   # gMedalsListBgTiles (baserom offset), loaded at BG_VRAM + 0x4000
        "maps": [0x4EF348, 0x4EFB5C, 0x4F04F0, 0x4F1554],   # gMedalsListBg0..3Tilemap
        "text_map": 2, "under": [3],                       # BG2 has the text; BG3 (green) under it in the preview
        "tile_vram": 0x06004000, "map_vram": 0x0600C800, "map_base": 0x200, "bgcnt": 0x1902,
        "pal": (0x4F2BA0, 10),                             # gMedalsListBgPalette, palette 10
        "max_tiles": (0x6000 - 0x4000) // 32,              # gMedalsTabNumberTiles at BG_VRAM + 0x6000
        "lines": {
            "next_lv": label("NEXT", 1, 12, 153, 132, (5, 5, 5, 6, 6), 7, (152, 126, 176, 133), only=(5, 6, 7)),
            # "Lv." smaller than the word (the art's small v), 2 px after it whatever the word's length
            "next_lv_lv": dict(label("Lv.", 1, 13, 178, 132, box=(177, 125, 186, 133), **LV), follow=("next_lv", 2.0)),
            "medals_equip": label("EQUIP", 2, 13, 212, 159, (5,) * 5, 9, (211, 153, 237, 160), only=(5, 6, 7, 9)),
            "title_medals_list": title("MEDALS", 1, 7, 18, 110, (16, 0, 72, 13)),
            "medals_select": {"x": 7, "y": 136, "x_end": 146, "text": "SELECT MEDAL WITH CURSOR"},
            "medals_details": {"after": 0, "dots_box": (10, 145, 76, 157), "x": 35, "y": 148, "x_end": 146,
                               "text": "DETAILS"},
        },
        # GBA button -> Switch icon (START -> +, SELECT -> -, the rest the same); tiles = the GBA icon's, blanked
        "icons": [{"bg": 2, "tile": 0x271, "dx": 0, "dy": 0, "w": 16, "h": 16, "icon": "A_Button",
                   "tiles": [0x71, 0x72, 0x7E, 0x7F]}],
    },
    {
        # Yes / No of the choice menus (src/text/choice_menu.c): gChoiceMenuLabelTiles at VRAM + 0x26E0 (tile 0x137),
        # copied and slid into place on BG0 by the game. The label tiles 1-8 get the window's background (index 1);
        # the words are tied to their first tile. The game's capitals are rows 4-10 from that tile's top.
        "name": "choice", "text_map": 0, "bgcnt": 0, "overlay": True,
        "blank": {0x06002700 + 32 * n: bytes([0x11]) * 32 for n in range(8)},
        "anchors": {
            "choice_yes": {"tile": 0x138, "dx": 0, "band": (4, 11), "text": "Yes"},
            "choice_no": {"tile": 0x13C, "dx": 0, "band": (4, 11), "text": "No"},
        },
        "lines": {},
    },
    {
        # Medal's Ability page (medals_screen.c): L / R page icons on BG0; the labels, START (help) and its dots on BG1
        # over nothing. The labels' and START's pixels are erased (rectangles, by palette), the dots stay.
        "name": "ability", "numbers": [numbers(0x314, **LEVEL_DIGITS)], "busy": [(0x6600, 0x6680)], "bg": 1, "bgcnt": 0, "folder": "MedalAbility", "palette": 0x4F2D60,
        "loads": [(0x4E80B0, 0x06004000), (0x4C3208, 0x06006280), (0x4C33DC, 0x06006800)],
        "layers": [(0, 0x4EF380, 0x200, 0x0), (1, 0x4EFBE0, 0x200, 0x0), (2, 0x4F0688, 0x200, 0x0), (3, 0x4F16E8, 0x200, 0x0)],
        "lines": {
            "title_medals": title("MEDALS", 1, 7, 18, 108, (16, 0, 68, 13)),
            "page_ability": page("ABILITY", 8, 131, 205),
            "ability_attribute": {"bg": 1, "x": 8, "y": 61, "x_end": 52, "text": "Attribute", "pal": 10,
                                  "erase": (8, 58, 47, 68, 10)},
            "ability_compatibility": {"bg": 1, "x": 157, "y": 61, "x_end": 212, "text": "Compatibility", "pal": 10,
                                      "erase": (157, 58, 211, 71, 10)},
            "ability_aim": {"bg": 1, "x": 8, "y": 85, "x_end": 52, "text": "Aim", "pal": 10, "erase": (8, 83, 22, 93, 10)},
            "ability_help": {"after": 2, "bg": 1, "x": 213, "y": 84, "x_end": 240, "text": "HELP", "pal": 9, "outline": True,
                             "erase": (212, 83, 234, 93, 9)},
        },
        "icons": [
            {"bg": 0, "tile": 0x201, "dx": 0, "dy": -1, "w": 16, "h": 16, "icon": "L_Button", "erase": (112, 1, 128, 13, 8)},
            {"bg": 0, "tile": 0x20B, "dx": 0, "dy": -1, "w": 16, "h": 16, "icon": "R_Button", "erase": (208, 1, 224, 13, 8)},
            # START: pixels 1-29 x 2-12 of its 4x2 tiles; the + at its right end, by the dots, as START was
            {"bg": 1, "tile": 0x24B, "dx": 20, "dy": 2.5, "w": 10, "h": 10, "icon": "Plus_Button",
             "erase": (168, 80, 199, 96, 5)},
        ],
    },
    # The menus' other screens, in the general form: loads = (ROM offset of the LZ tiles, VRAM address), layers =
    # (BG, ROM offset of the LZ tilemap, base added to its tile numbers, BGCNT character base), as the screen's load
    # function does them. The lines' and icons' places were measured on those tiles (cap top, palette, ink index; the
    # erase rectangles: x0, y0, x1, y1, palette). Index = the number the hook passes to port_ui_text().
    {   # 3: medals_screen.c medal_medaforce_load_gfx 
        "name": "medaforce", "numbers": [numbers(0x314, **LEVEL_DIGITS), numbers(0x334, **GAUGE_DIGITS)], "sprite_shift": ("medaforce_value_x", 0x5A, 15), "busy": [(0x6600, 0x6680)], "folder": "MedalMedaforce", "palette": 0x4F2F20, "bg": 1, "bgcnt": 0,
        "loads": [(0x4E9020, 0x06004000), (0x4C3208, 0x06006280), (0x4C3524, 0x06006000), (0x4C3648, 0x06006680)],
        "layers": [(0, 0x4EF3F4, 0x200, 0x0), (1, 0x4EFCDC, 0x200, 0x0), (2, 0x4F07B8, 0x200, 0x0), (3, 0x4F187C, 0x200, 0x0)],
        "lines": {
            "consumption": label("CONSUMPTION", 1, 13, 115, 87, (1, 1, 1, 2, 2), 3, (114, 81, 173, 88), only=(1, 2, 3)),
            "mf_max": label("/80", 1, 13, 218, 87, (5,) * 5, 7, (217, 81, 240, 88), only=(5, 6, 7)),
            "title_medals": title("MEDALS", 1, 7, 18, 108, (16, 0, 68, 13)),
            "page_medaforce": page("MEDAFORCE", 8, 131, 205),
            "medaforce_skill": {"bg": 1, "x": 120, "x_min": 110, "y": 61, "x_end": 154, "text": "Skill", "pal": 10, "ink": 15, "outline": False, "erase": (119, 59, 137, 69, 10)},
            "medaforce_help": {"after": 0, "bg": 2, "x": 212, "y": 92, "x_end": 240, "text": "HELP", "pal": 9, "ink": 15, "outline": True, "erase": (211, 91, 233, 101, 9)},
        },
        "icons": [
            {"bg": 2, "tile": 0x27E, "dx": 20, "dy": 2.5, "w": 10, "h": 10, "icon": "Plus_Button", "erase": (169, 90, 198, 101, 5)},
            {"bg": 0, "tile": 0x201, "dx": 0.0, "dy": -1.0, "w": 16, "h": 16, "icon": "L_Button", "erase": (112, 1, 128, 13, 8)},
            {"bg": 0, "tile": 0x20D, "dx": 0.0, "dy": -1.0, "w": 16, "h": 16, "icon": "R_Button", "erase": (208, 1, 224, 13, 8)},
        ],
    },
    {   # 4: medals_screen.c medal_rotation_load_gfx 
        "name": "rotation", "numbers": [numbers(0x314, **LEVEL_DIGITS)], "busy": [(0x6600, 0x6680)], "folder": "MedalRotation", "palette": 0x4F30E0, "bg": 1, "bgcnt": 0,
        "loads": [(0x4E9E68, 0x06004000), (0x4C3208, 0x06006280), (0x4C37A4, 0x06006800), (0x4C3990, 0x06006C00), (0x4C48B4, 0x06007400), (0x4C4A34, 0x06007600)],
        "layers": [(0, 0x4EF46C, 0x200, 0x0), (1, 0x4EFD74, 0x200, 0x0), (2, 0x4F08F0, 0x200, 0x0), (3, 0x4F1A10, 0x200, 0x0)],
        "lines": {
            "rotation_equip": label("EQUIP", 2, 12, 12, 103, (12,) * 5, 15, (11, 97, 37, 104), only=(12, 13, 14, 15)),
            "title_medals": title("MEDALS", 1, 7, 18, 108, (16, 0, 68, 13)),
            "page_rotation": page("ROTATION", 1, 131, 205),
            "rotation_help": {"after": 0, "dots_box": (200, 64, 216, 72), "bg": 1, "x": 212, "y": 58, "x_end": 240, "text": "HELP", "pal": 4, "ink": 15, "outline": True, "erase": (211, 65, 233, 75, 4)},
            "rotation_repetition": {"bg": 1, "x": 184, "y": 84, "x_end": 240, "text": "Repetition", "pal": 13, "ink": 15, "outline": False, "erase": (183, 83, 229, 95, 13)},
        },
        "icons": [
            {"bg": 1, "tile": 0x22C, "dx": 4, "dy": 8.5, "w": 10, "h": 10, "icon": "Plus_Button", "erase": (184, 53, 213, 64, 5)},
            {"bg": 0, "tile": 0x201, "dx": 0.0, "dy": -1.0, "w": 16, "h": 16, "icon": "L_Button", "erase": (112, 1, 128, 13, 1)},
            {"bg": 0, "tile": 0x20B, "dx": 0.0, "dy": -1.0, "w": 16, "h": 16, "icon": "R_Button", "erase": (208, 1, 224, 13, 1)},
        ],
    },
    {   # 5: medals_screen.c medal_skill_load_gfx 
        "name": "skill", "numbers": [numbers(0x3A4, **LEVEL_DIGITS), numbers(0x3C4, **GAUGE_DIGITS)], "busy": [(0x7800, 0x7880), (0x7A00, 0x7AA0)], "folder": "MedalSkill", "palette": 0x4F32A0, "bg": 1, "bgcnt": 0,
        "loads": [(0x4EAC58, 0x06004000), (0x4C3208, 0x06007480), (0x4C3648, 0x06007880)],
        "layers": [(0, 0x4EF4E0, 0x200, 0x0), (1, 0x4EFE28, 0x200, 0x0), (2, 0x4F0A00, 0x200, 0x0), (3, 0x4F1BA0, 0x200, 0x0)],
        "lines": {
            "title_medals": title("MEDALS", 1, 7, 18, 108, (16, 0, 68, 13)),
            "page_skill": page("SKILL", 8, 131, 205),
            "skill_strike": {**skill_style(2, 14), "bg": 1, "x": 14, "y": 60, "x_end": 66, "text": "STRIKE", "pal": 9, "ink": 2, "outline": True, "erase": (13, 59, 46, 69, 9)},
            "skill_berserk": {**skill_style(2, 14), "bg": 1, "x": 14, "y": 84, "x_end": 74, "text": "BERSERK", "pal": 9, "ink": 2, "outline": True, "erase": (13, 83, 51, 93, 9)},
            "skill_defend": {**skill_style(2, 15), "bg": 1, "x": 14, "y": 108, "x_end": 68, "text": "DEFEND", "pal": 10, "ink": 2, "outline": True, "erase": (13, 107, 47, 117, 10)},
            "skill_heal": {**skill_style(5, 14), "bg": 1, "x": 14, "y": 132, "x_end": 49, "text": "HEAL", "pal": 10, "ink": 5, "outline": True, "erase": (13, 131, 35, 141, 10)},
            "skill_shoot": {**skill_style(2, 14), "bg": 1, "x": 126, "y": 60, "x_end": 172, "text": "SHOOT", "pal": 11, "ink": 2, "outline": True, "erase": (125, 59, 154, 69, 11)},
            "skill_aim_shot": {**skill_style(2, 14), "bg": 1, "x": 126, "y": 84, "x_end": 193, "text": "AIM SHOT", "pal": 11, "ink": 2, "outline": True, "erase": (125, 83, 167, 93, 11)},
            "skill_support": {**skill_style(5, 15), "bg": 1, "x": 126, "y": 108, "x_end": 188, "text": "SUPPORT", "pal": 11, "ink": 5, "outline": True, "erase": (125, 107, 164, 117, 11)},
            "skill_interrupt": {**skill_style(2, 13), "bg": 1, "x": 126, "y": 132, "x_end": 206, "text": "INTERRUPT", "pal": 9, "ink": 2, "outline": True, "erase": (125, 131, 175, 141, 9)},
        },
        "icons": [
            {"bg": 0, "tile": 0x201, "dx": 0.0, "dy": -1.0, "w": 16, "h": 16, "icon": "L_Button", "erase": (112, 1, 128, 13, 8)},
            {"bg": 0, "tile": 0x209, "dx": 0.0, "dy": -1.0, "w": 16, "h": 16, "icon": "R_Button", "erase": (208, 1, 224, 13, 8)},
        ],
    },
    {   # 6: medawatch_menu.c medawatch_menu_load_gfx 
        "name": "medawatch", "folder": "Medawatch", "palette": 0x4F24E0, "bg": 1, "bgcnt": 0x1805,   # (its tiles at 0x1800 outlive it on some maps)
        "bgcnts": (0x500, 0x1805, 0x1906, 0x1A07),
        "loads": [(0x4E30D8, 0x06004000), (0x4C1608, 0x06001800)],   # + the field menu's MEDAWATCH, still on BG0
        "busy": [(0x7E00, 0x8000)],   # the watch face's icon, loaded at each cursor move (medawatch_menu_load_icon)
        "free": [(0x8000, 0x8400)],   # past the menu's tiles: the field's, which it loads again on return
        "layers": [(1, 0x4EF6A0, 0x0, 0x4000), (2, 0x4F023C, 0x0, 0x4000), (3, 0x4F0F2C, 0x0, 0x4000)],
        "words": {"menu_medawatch": menu_word(0xC0, "MEDAWATCH")},
        "lines": {   # the entries: the titles' art 8 px apart (tiles 0x1E-0x21, "MEDA", shared by the three)
            "title_medabots": title("MEDABOTS", 1, 7, 162, 240, (160, 32, 229, 45), base=43, erase_only=MENU_ONLY),
            "title_medals_list": title("MEDALS", 1, 8, 154, 240, (152, 56, 206, 69), base=67, erase_only=MENU_ONLY),
            "title_medaparts": title("MEDAPARTS", 1, 9, 146, 240, (144, 80, 222, 93), base=91, erase_only=MENU_ONLY),
            "medawatch_select": {"bg": 1, "x": 122, "y": 108, "x_end": 240, "text": "SELECT WITH CURSOR", "pal": 10, "ink": 15, "outline": True, "erase": (121, 107, 224, 117, 10)},
            "medawatch_decide": {"after": 0, "bg": 1, "x": 139, "y": 124, "x_end": 191, "text": "DECIDE", "pal": 10, "ink": 15, "outline": True, "erase": (138, 123, 171, 133, 10)},
            "medawatch_exit": {"after": 1, "bg": 1, "x": 133, "y": 140, "x_end": 168, "text": "EXIT", "pal": 10, "ink": 15, "outline": True, "erase": (132, 139, 154, 149, 10)},
        },
        "icons": [
            {"bg": 1, "tile": 0xBB, "dx": 0.0, "dy": -0.5, "w": 16, "h": 16, "icon": "A_Button", "erase": (115, 122, 125, 133, 11)},
            {"bg": 1, "tile": 0xD5, "dx": 2.0, "dy": -0.5, "w": 16, "h": 16, "icon": "B_Button", "erase": (109, 138, 119, 149, 11)},
        ],
    },
    {   # 7: medabots_screen.c medabots_screen_load_gfx 
        "name": "medabots", "busy": [(0x6600, 0x6680), (0x7800, 0x7880)], "folder": "Medabots", "palette": 0x4F2680, "bg": 2, "bgcnt": 0,
        "loads": [(0x4E5650, 0x06004000), (0x4C48B4, 0x06006000), (0x4C4A34, 0x06006200)],
        "layers": [(0, 0x4EF2D8, 0x200, 0x0), (1, 0x4EF95C, 0x200, 0x0), (2, 0x4F02B8, 0x200, 0x0), (3, 0x4F122C, 0x200, 0x0)],
        "lines": {
            "title_medabots": title("MEDABOTS", 1, 7, 18, 108, (16, 0, 85, 13)),
            "medabots_build": {"after": 0, "bg": 2, "x": 171, "y": 133, "x_end": 214, "text": "BUILD", "pal": 10, "ink": 15, "outline": True, "erase": (170, 132, 197, 142, 10)},
            "medabots_reorder": {"after": 1, "bg": 2, "x": 171, "y": 148, "x_end": 238, "text": "REORDER", "pal": 10, "ink": 15, "outline": True, "erase": (170, 147, 212, 157, 10)},
        },
        "icons": [
            {"bg": 2, "tile": 0x234, "dx": 0.0, "dy": 0.5, "w": 16, "h": 16, "icon": "A_Button", "erase": (147, 131, 157, 142, 11)},
            {"bg": 2, "tile": 0x245, "dx": 6.5, "dy": -0.5, "w": 16, "h": 16, "icon": "Minus_Button", "erase": (128, 146, 157, 157, 11)},
        ],
    },
    {   # 8: medabots_screen.c medabot_detail_load_gfx 
        "name": "medabot_detail", "numbers": [numbers(0x3A4, **LEVEL_DIGITS)], "busy": [(0x6600, 0x6680), (0x7800, 0x7880)], "folder": "MedabotBuild", "palette": 0x4F2820, "bg": 2, "bgcnt": 0,
        "loads": [(0x4E61CC, 0x06004000), (0x4C48B4, 0x06006000), (0x4C4A34, 0x06006200), (0x4C3208, 0x06007480), (0x4C33DC, 0x06006800), (0x4C4DB0, 0x06006E00)],
        "layers": [(0, 0x4EF310, 0x200, 0x0), (1, 0x4EF9C8, 0x200, 0x0), (2, 0x4F03EC, 0x200, 0x0), (3, 0x4F13C0, 0x200, 0x0)],
        "lines": {
            "title_medabots": title("MEDABOTS", 1, 7, 18, 108, (16, 0, 85, 13)),
            "medabot_rebuild": {"after": 0, "bg": 2, "x": 43, "y": 132, "x_end": 103, "text": "REBUILD", "pal": 10, "ink": 15, "outline": True, "erase": (42, 131, 80, 141, 10)},
            "medabot_details": {"after": 1, "bg": 2, "x": 43, "y": 148, "x_end": 105, "text": "DETAILS", "pal": 10, "ink": 15, "outline": True, "erase": (42, 147, 81, 157, 10)},
        },
        "icons": [
            {"bg": 2, "tile": 0x231, "dx": 0.0, "dy": -0.5, "w": 16, "h": 16, "icon": "PlusControlPad_Default", "erase": (18, 129, 30, 142, 11)},
            {"bg": 2, "tile": 0x23F, "dx": 0.0, "dy": -0.5, "w": 16, "h": 16, "icon": "A_Button", "erase": (19, 146, 29, 157, 11)},
        ],
    },
    {   # 9: medaparts_screen.c medaparts_list_load_gfx 
        "name": "medaparts", "numbers": [numbers(0x360, **TALL_DIGITS)],
        "words": {"type_head": type_word(0x300, "HEAD"), "type_right_arm": type_word(0x314, "RIGHT ARM"),
                  "type_left_arm": type_word(0x328, "LEFT ARM"), "type_legs": type_word(0x33C, "LEGS")}, "folder": "MedapartsList", "palette": 0x4F3460, "bg": 1, "bgcnt": 0,
        "loads": [(0x4EBF50, 0x06004000), (0x4C4014, 0x06006000), (0x4C4330, 0x06006A00), (0x4C36F0, 0x06006C00), (0x48833C, 0x06007000)],
        "layers": [(0, 0x4EF550, 0x200, 0x0), (1, 0x4EFF74, 0x200, 0x0), (2, 0x4F0BF0, 0x200, 0x0), (3, 0x4F1D34, 0x200, 0x0)],
        "lines": {
            "parts_slash": label("/", 1, 7, 106, 26, (5,) * 5, 7, (105, 20, 113, 27), only=(5, 6, 7)),
            "parts_name": label("MEDAPART NAME", 1, 6, 89, 39, (1, 1, 1, 2, 2), 3, (88, 33, 156, 40), only=(1, 2, 3)),
            "parts_pos": label("POS", 1, 6, 177, 39, (1, 1, 1, 2, 2), 3, (176, 33, 192, 40), only=(1, 2, 3)),
            "parts_esex": label("( E ) SEX", 1, 6, 196, 39, (1, 1, 1, 2, 2), 3, (194, 33, 233, 40), only=(1, 2, 3), right=231),
            "title_medaparts": title("MEDAPARTS", 1, 9, 18, 108, (16, 0, 93, 13)),
            "medaparts_details": {"after": 0, "bg": 1, "x": 195, "y": 20, "x_end": 240, "text": "DETAILS", "pal": 8, "ink": 15, "outline": True, "erase": (194, 19, 233, 29, 8)},
        },
        "icons": [
            {"bg": 1, "tile": 0x222, "dx": 0.0, "dy": -0.5, "w": 16, "h": 16, "icon": "A_Button", "erase": (171, 18, 181, 29, 6)},
            {"bg": 0, "tile": 0x201, "dx": 0.0, "dy": -1.0, "w": 16, "h": 16, "icon": "L_Button", "erase": (112, 1, 128, 13, 5)},
            {"bg": 0, "tile": 0x203, "dx": 0.0, "dy": -1.0, "w": 16, "h": 16, "icon": "R_Button", "erase": (208, 1, 224, 13, 5)},
        ],
    },
    {   # 10: medaparts_screen.c medapart_detail_load_gfx 
        "name": "medapart_detail", "numbers": [numbers(0x3C4, **GAUGE_DIGITS)], "words": {"stat_0": stat_word(0x300, "ARMOR"), "stat_1": stat_word(0x30c, "RATE OF SUCCESS"), "stat_2": stat_word(0x318, "POWER"), "stat_3": stat_word(0x324, "AMOUNT OF USES"), "stat_4": stat_word(0x330, "CHARGE"), "stat_5": stat_word(0x33c, "RADIATION"), "stat_6": stat_word(0x348, "PROPULSION"), "stat_7": stat_word(0x354, "EVASION"), "stat_8": stat_word(0x360, "DEFENSE"), "stat_9": stat_word(0x36c, "PROXIMITY"), "stat_10": stat_word(0x378, "REMOTENESS"), }, "folder": "MedapartDetail", "palette": 0x4F3620, "bg": 1, "bgcnt": 0,
        "loads": [(0x4ECB3C, 0x06004000), (0x4C43C0, 0x06006000), (0x4C47A0, 0x06007080), (0x4C4330, 0x06007100), (0x4C47E0, 0x06007200), (0x4C4BAC, 0x06007300), (0x4C3648, 0x06007880)],
        "layers": [(0, 0x4EF5A4, 0x200, 0x0), (1, 0x4F0068, 0x200, 0x0), (2, 0x4F0CA4, 0x200, 0x0), (3, 0x4F1EC8, 0x200, 0x0)],
        "lines": {

            "title_medaparts": title("MEDAPARTS", 1, 9, 18, 108, (16, 0, 93, 13)),
            "medapart_help": {"after": 0, "dots_box": (200, 32, 216, 40), "bg": 1, "x": 215, "y": 26, "x_end": 240, "text": "HELP", "pal": 6, "ink": 15, "outline": True, "erase": (214, 33, 236, 43, 6)},
        },
        "icons": [
            {"bg": 1, "tile": 0x219, "dx": 7, "dy": 8.5, "w": 10, "h": 10, "icon": "Plus_Button", "erase": (189, 21, 218, 32, 7)},
        ],
    },
    {   # 11: robattle.c robattle_status_screen_init 
        # the full armour (cells 27-29) centred between the slash and the screen's edge, which cuts the box
        "name": "status", "numbers": [dict(numbers(0x390, **TALL_DIGITS), centers={27: 227.0})], "bgcnts": (0x500, 0x1901, 0x1A02, 0x1B03), "folder": "StatusScreen", "palette": 0x4F37E0, "bg": 0, "bgcnt": 0,
        "loads": [(0x4ED4C4, 0x06004000), (0x4C50D8, 0x06006000), (0x4C33DC, 0x06006800), (0x4C4DB0, 0x06006E00), (0x4C36F0, 0x06007200), (0x4C50BC, 0x06007480)],
        "layers": [(0, 0x4EF5DC, 0x200, 0x0), (1, 0x4F0128, 0x200, 0x0), (2, 0x4F0D24, 0x200, 0x0), (3, 0x4F205C, 0x200, 0x0)],
        "lines": {
            "status_armor": label("ARMOR", 2, 10, 184, 31, (1, 1, 1, 2, 2), 3, (183, 25, 210, 32), only=(1, 2, 3)),
            "title_medabots": title("MEDABOTS", 1, 7, 18, 108, (16, 0, 85, 13)),
        },
        # SIDE CHANGE (BG0 tiles 0x20B-0x21A: the map is loaded at 0x200) slides with the name box to the other side's corner (the game moves
        # 13x6 cells, status_side_change_scroll_out): the word follows its first tile
        "words": {"status_side_change": {"face": None, "bg": 0, "tile": 0x20B, "cells": 16, "text": "SIDE CHANGE",
                                         "dx": 3.0, "dy": 10.0, "grad": (15,), "rim": 1, "track": 0.0, "space": -1.0, "size": 5.0,
                                         "erase": (146, 139, 206, 149, 9)}},
        "icons": [   # the L / R cloud the game blinks beside SIDE CHANGE (status_draw_lr_button: 2x2 tiles, BG0)
            {"bg": 0, "tile": 0x300, "dx": 0, "dy": 0, "w": 16, "h": 16, "icon": "L_Button", "tiles": range(0x300, 0x304)},
            {"bg": 0, "tile": 0x304, "dx": 0, "dy": 0, "w": 16, "h": 16, "icon": "R_Button", "tiles": range(0x304, 0x308)},
        ],
    },
    {   # 12: field_menu.c field_menu_load_gfx, vehicle_menu.c (the field's Start menu, over the field)
        "name": "field_menu", "overlay": True, "bg": 0, "bgcnt": 0x500, "folder": "FieldMenu",
        "loads": [(0x4C1608, 0x06001800), (0x4C17F0, 0x06001B00), (0x4C1934, 0x06001E00), (0x4C1ACC, 0x06002100)],
        "layers": [], "lines": {}, "icons": [],
        "words": {"menu_medawatch": menu_word(0xC0, "MEDAWATCH"), "menu_item": menu_word(0xD8, "ITEM"),
                  "menu_vehicle": menu_word(0xF0, "VEHICLE"), "menu_save": menu_word(0x108, "SAVE")},
    },
    {   # 13: vehicle_menu.c vehicle_menu_load_gfx / vehicle_menu_reload (the field menu's Vehicle window)
        "name": "vehicle_menu", "overlay": True, "bg": 0, "bgcnt": 0x500, "folder": "VehicleMenu",
        "loads": [], "layers": [], "lines": {}, "icons": [],
        "fill": [(0x7E, 0x85, 1), (0x87, 0xBA, 1)],   # the names' tiles (0x7D blank, 0x86 the window's edge)
        "words": {"vehicle_0": vehicle_word(0x7E, "Mini S.Wheel"), "vehicle_1": vehicle_word(0x8F, "Silver Locket"),
                  "vehicle_2": vehicle_word(0x9F, "Wings of Wind"), "vehicle_3": vehicle_word(0xAF, "Periscope")},
    },
    {   # 14: save_screen.c save_screen_load_graphics (gSaveScreenBgTiles + gMenuDigitTilesLz at BG char base 1)
        "name": "save", "bg": 1, "bgcnt": 0x1E05, "bgcnts": (0x500, 0x1E05, 0x1D06, 0x3C07), "palette": 0x78CA64, "folder": "SaveScreen",
        "loads": [(0x78CC64, 0x06004000), (0x784CB0, 0x06004000 + 0x27A0)],
        "layers": [(1, 0x78DE10, 0, 0x4000), (2, 0x78DFE0, 0, 0x4000), (3, 0x78E104, 0, 0x4000)],
        # draw_number's digits (bg_tile_base + 0x16): rows 2-6 in index 5, rim 7, one palette a row
        "numbers": [dict(numbers(0x152, count=10, rows=1, top=2, grad=(5,) * 5, rim=7), cb=0x4000)],
        "lines": {
            # the save screen's own SAVE (BG1, under the field menu's label that slid there): its letters cleared,
            # the field menu's HD word stays the one title
            "save_title_art": {"bg": 1, "x": 0, "y": 0, "x_end": 240, "text": "", "erase": (16, 0, 96, 13, 15),
                               "erase_only": (1, 2, 3, 4, 13)},
            "save_medals": label("MEDALS", 1, 5, 28, 31, (1, 1, 1, 2, 2), 3, (27, 25, 96, 32), only=(1, 2, 3)),
            "save_medaparts": label("MEDAPARTS", 1, 5, 28, 47, (1, 1, 1, 2, 2), 3, (27, 41, 96, 48), only=(1, 2, 3)),
            "save_game_time": label("GAME TIME", 1, 5, 28, 63, (1, 1, 1, 2, 2), 3, (27, 57, 96, 64), only=(1, 2, 3)),
            "save_wins_total": label("WINS / TOTAL", 1, 5, 28, 87, (1, 1, 1, 2, 2), 3, (27, 81, 93, 88),
                                     only=(1, 2, 3)),
            # empty in English: a translation that splits the label in two rows (Spanish: VICTORIAS above the bar,
            # / TOTAL on it) puts the second part here, with _x / _base
            "save_wins_total_2": label("", 1, 5, 28, 87, (1, 1, 1, 2, 2), 3, (27, 81, 93, 88), only=(1, 2, 3)),
        },
        # the screen's standard art (the translations' telas/SaveScreen/bg1.png, the user's bars cleaned of their
        # words and evenly spaced): MEDAPARTS 3 px and GAME TIME 6 px lower, with their digits (cell rows 6 and 8)
        "art_layout": {"save_medaparts_base": "50", "save_digits_row6_dy": "3",
                       "save_game_time_base": "69", "save_digits_row8_dy": "6"},
        "icons": [],
    },
    {   # 15: item_menu.c item_menu_load_graphics (the field menu's Item list; its BG0 word is off here)
        "name": "item", "bg": 1, "bgcnt": 0x1E05, "bgcnts": (0x500, 0x1E05, 0x1C06, 0x3D07), "palette": 0x78AE78,
        "folder": "ItemMenu",
        "loads": [(0x78B078, 0x06004000), (0x784CB0, 0x06004000 + 0x2860)],
        "layers": [(1, 0x78C484, 0, 0x4000), (2, 0x78C5B4, 0, 0x4000), (3, 0x78C750, 0, 0x4000)],
        # page n / m: each number centred between its arrow and the slash (the game's cells put the 1 against the
        # slash and the 6 far from it)
        "numbers": [dict(numbers(0x158, count=10, rows=1, top=2, grad=(5,) * 5, rim=7), cb=0x4000,
                         centers={2: 31.5, 5: 55.5}),
                    dict(numbers(0x143, count=20, rows=2, top=5, grad=(5,) * 5, rim=7), cb=0x4000)],   # x quantity
        "lines": {
            "title_item": title("ITEM", 1, 15, 18, 110, (16, 0, 52, 13)),   # x as the field menu word that slides here
            "item_use": {"after": 0, "bg": 2, "x": 27, "y": 44, "x_end": 240, "text": "USE ITEM", "pal": 9, "ink": 15,
                         "outline": True, "erase": (26, 43, 70, 52, 9)},
            "item_reorder": {"after": 1, "dots_box": (16, 80, 32, 88), "bg": 2, "x": 29, "y": 72, "x_end": 240, "text": "REORDER", "pal": 9, "ink": 15,
                             "outline": True, "erase": (28, 79, 72, 88, 9)},
        },
        "icons": [
            {"bg": 2, "tile": 0x36, "dx": 0.0, "dy": -1.0, "w": 16, "h": 16, "icon": "A_Button", "erase": (3, 42, 14, 53, 3)},
            {"bg": 2, "tile": 0x47, "dx": 5, "dy": 6.5, "w": 10, "h": 10, "icon": "Minus_Button", "erase": (2, 67, 31, 78, 3)},
        ],
    },
    {   # 16: shop_menu.c shop_menu_load_graphics (the Medaparts shop: Buy / Sell / Exit on BG1, the part types on
        # BG2 under it; choosing Buy or Sell fades BG1 out with BLDALPHA, so the text follows the blend: "blend")
        "name": "shop", "bg": 1, "bgcnt": 0x1E05, "bgcnts": (0x500, 0x1E05, 0x1D06, 0x1C07), "palette": 0x79671C,
        "folder": "ShopMenu", "blend": True, "free": [(0x9540, 0xC000)],   # after the digits, the last tiles loaded
        "loads": [(0x79691C, 0x06004000), (0x4C4DB0, 0x06007B80), (0x798F2C, 0x06007F00), (0x784CB0, 0x06009160)],
        "layers": [(1, 0x798608, 0, 0x4000), (2, 0x798824, 0, 0x4000), (3, 0x798A34, 0, 0x4000)],
        "lines": {
            "title_shop": title("MEDAPARTS SHOP", 2, 0, 18, 150, (17, 1, 130, 13), erase_only=MENU_ONLY),
            # the panel's entries: dark red on the yellow bands (palette 4: bands 1-2, the letters 3-15)
            "shop_buy": panel_entry("BUY MEDAPARTS", 35, (18, 27, 96, 37)),
            "shop_sell": panel_entry("SELL MEDAPARTS", 59, (18, 51, 96, 61)),
            "shop_exit": panel_entry("EXIT", 83, (18, 75, 40, 85)),
            # the hints with their dots (the standard art, telas/ShopMenu/bg2.png, has none of the line), no outline
            # on the pink background; all of the art's line erased when the art is not there
            "shop_select": {"bg": 2, "x": 33, "y": 84, "x_end": 90, "text": "··· SELECT", "pal": 1, "ink": 15,
                            "outline": False, "erase": (32, 83, 78, 92, 1), "erase_only": tuple(range(1, 16))},
            "shop_decide": {"bg": 2, "x": 105, "y": 84, "x_end": 170, "text": "··· DECIDE", "pal": 1, "ink": 15,
                            "outline": False, "erase": (104, 83, 147, 92, 1), "erase_only": tuple(range(1, 16))},
        },
        # the part types on their buttons (palette 5, 6 when highlighted: the words take the cell's palette)
        "words": {"shop_head": button_word(0xA7, "HEAD", 15.5, 11, (68, 21, 91, 28, 5)),
                  "shop_right_arm": button_word(0xB4, "RIGHT ARM", 23.5, 10, (17, 44, 63, 51, 5)),
                  "shop_left_arm": button_word(0xBB, "LEFT ARM", 23.5, 10, (99, 44, 140, 51, 5)),
                  "shop_legs": button_word(0xD1, "LEGS", 15.5, 9, (69, 67, 91, 74, 5))},
        "icons": [
            # the D-pad at 12 px (16 looked much bigger than the A beside it, user 07/12), on the same centre
            {"bg": 2, "tile": 0xDD, "dx": 2.0, "dy": 1.5, "w": 12, "h": 12, "icon": "PlusControlPad_Default",
             "erase": (17, 80, 31, 94, 2, frozenset(range(1, 16)))},
            {"bg": 2, "tile": 0xE5, "dx": 1.0, "dy": -0.5, "w": 16, "h": 16, "icon": "A_Button",
             "erase": (91, 81, 103, 94, 2, frozenset(range(1, 16)))},
        ],
    },
    {   # 17: shop_list.c shop_list_init (the shop's buy / sell list): the shop menu's tiles, loaded with it
        # (shop_menu_load_graphics), on the panel maps 0x1B / 0x1A whose cells take 0x1F8 more (the tileset and the
        # part slot icons), the list's own palettes
        "name": "shop_list", "bg": 1, "bgcnt": 0x1B05, "bgcnts": (0x500, 0x1B05, 0x1A06, 0x1C07), "palette": 0x798D2C,
        "folder": "ShopList", "blend": True,
        "loads": [(0x79691C, 0x06004000), (0x4C4DB0, 0x06007B80), (0x798F2C, 0x06007F00), (0x784CB0, 0x06009160)],
        "layers": [(1, 0x799838, 0x1F8, 0x4000), (2, 0x7999EC, 0x1F8, 0x4000), (3, 0x798A34, 0, 0x4000)],
        # the quantity (draw_number_tall from bg_tile_base + 1: gMenuDigitTilesLz, as the Item list's)
        "numbers": [dict(numbers(0x28B, count=20, rows=2, top=5, grad=(5,) * 5, rim=7), cb=0x4000)],
        "lines": {
            "title_shop": title("MEDAPARTS SHOP", 2, 0, 18, 150, (17, 1, 130, 13), erase_only=MENU_ONLY),
            # the hints as the shop menu's: no outline on the pink background
            "shop_details": {"bg": 1, "x": 40, "y": 36, "x_end": 104, "text": "··· DETAILS", "pal": 1, "ink": 15,
                             "outline": False, "erase": (39, 35, 88, 44, 1), "erase_only": tuple(range(1, 16))},
            "shop_decide": {"bg": 1, "x": 40, "y": 52, "x_end": 104, "text": "··· DECIDE", "pal": 1, "ink": 15,
                            "outline": False, "erase": (39, 51, 82, 60, 1), "erase_only": tuple(range(1, 16))},
            # TOTAL on its green plate (BG2), the same hint font, dark
            "shop_total": {"bg": 1, "x": 111, "y": 44, "x_end": 152, "text": "TOTAL", "pal": 4, "ink": 15,
                           "outline": False, "erase": (110, 43, 141, 52, 4), "erase_only": tuple(range(1, 16))},
            # the columns' heads, the labels of the Medaparts list (palette 5: fill 1 1 1 2 2, rim 3)
            "shop_part_name": label("MEDAPART NAME", 1, 5, 16, 79, (1, 1, 1, 2, 2), 3, (15, 73, 84, 80), only=(1, 2, 3),
                                    x_end=95),   # up to the next column

            "shop_pos_sex": label("×POS SEX", 1, 5, 97, 79, (1, 1, 1, 2, 2), 3, (96, 73, 136, 80), only=(1, 2, 3),
                                  x_end=150),
        },
        "icons": [   # START = the + button; both 10 px, 3 px left of their "···", centred on the dots' row
            {"bg": 1, "tile": 0x1F9, "dx": 19.0, "dy": 2.5, "w": 10, "h": 10, "icon": "Plus_Button",
             "erase": (8, 34, 37, 45, 2, frozenset(range(1, 16)))},
            {"bg": 1, "tile": 0x21A, "dx": 3.0, "dy": 2.5, "w": 10, "h": 10, "icon": "A_Button",
             "erase": (24, 49, 37, 61, 2, frozenset(range(1, 16)))},
        ],
    },
    {   # 18: title_menu.c title_menu_load_graphics (Continue / New Game / Options on BG0, gTitleMenuBgTiles at BG
        # char base 1): each word on its own tiles, row j in palette j (the selected one pulses by palette, and
        # title_menu_load_save clears Continue's cells without a save: the words follow the cells). No options
        # panel on the PC (its options screen has them): title_menu.c clears BG1 and BG0 from row 9.
        # The GBA mode's words from the translation's telas/TitleMenu/bg0.png (gba_*: its rows 0-8 only)
        "name": "title_menu", "bg": 0, "bgcnt": 0x1F04,
        "loads": [], "icons": [], "lines": {},
        "gba_folder": "TitleMenu", "gba_palette": 0x78E3F4, "gba_loads": [(0x78E5F4, 0x06004000)],
        "gba_layers": [(0, 0x78FBB4, 0, 0x4000)], "gba_bgcnts": (0x1F04, 0x1E05, 0x3D06, 0x3C07), "gba_skip": [(0, (0, 72, 256, 256, 0))],
        "words": {"title_continue": title_word(0x01, 17, "CONTINUE"),
                  "title_new_game": title_word(0x12, 15, "NEW GAME"),
                  "title_options": title_word(0x21, 16, "OPTIONS")},
    },
    {   # 19: title_screen.c title_screen_load_graphics (the title: PRESS START, the copyright). The copyright is BG0
        # art (tiles 0x99-0xCD at char base 0, palette 4, its own): blanked, two lines in the labels' font (fill
        # 1 1 1 1 4 3 3, rim 5). PRESS START is sprite 2 (frame 0x212, OBJ palette 2: a blue gradient on a black
        # plate), reported by title_screen.c each frame (port_ui_sprite 0: its centre, its growing vertical scale,
        # hidden while it blinks off) and drawn there.
        # With the game's text, the translation's telas/TitleScreen/press_start.png (112 x 16) is PRESS START: the
        # frame's four OBJs (32 x 16, 32 x 16, 32 x 16, 16 x 16; tiles 254-281, 1D) in OBJ palette 2.
        "name": "title_screen", "bg": 0, "text_map": 0, "bgcnt": 0xD01, "icons": [],
        "gba_obj": {"file": "TitleScreen/press_start.png", "tile": 254, "objs": (4, 4, 4, 2), "palette": 0x7C320 + 2 * 32},
        "blank": {0x06000000 + t * 32: bytes(32) for t in range(0x99, 0xCE)},
        "lines": {
            "title_copyright": dict(COPYRIGHT, base=144, text="© 1997 / 2002 Imagineer · Natsume"),
            "title_publisher": dict(COPYRIGHT, base=155, text="Published by Natsume Inc."),
            # the sprite's letters: 5 rows 5 4 3 2 1 (light to blue) on a navy plate (6) with a black edge (7);
            # a second rim in black (drop at (0, 0)), no shadow; 104 px wide in the art: --ui-press-font (default: the labels' face) at the art's 5 rows,
            # stretched 2x across
            "title_press_start": {"face": "press", "bg": 4, "pal": 18, "spr": 0, "wide": 2.0, "center": 0.0, "x": 0,
                                  "x_min": -120, "base": 2, "x_end": 120, "text": "PRESS START",
                                  "grad": (5, 4, 3, 2, 1), "rim": 6, "drop": 7, "drop_at": (0, 0), "track": 0.0,
                                  "space": -1.0, "size": 5.0},
        },
    },
    {   # 20: battle_graphics.c battle_load_graphics_step (the Robattle's BGs, again after a full-screen menu): the MF
        # gauge's numbers (gMedaforceGaugeTiles at BG1 tile 0x220: "0/80" in the HUD and the MF menu)
        "name": "robattle", "blend": True, "bg": 1, "bgcnt": 0x1901, "icons": [], "lines": {},
        "numbers": [numbers(0x220, **GAUGE_DIGITS)],
    },
    {   # 21: action_steps.c attack_hit_load_graphics, battle_sequence.c battle_seq_cmd_armor_panel (over the Robattle):
        # the armour panel's numbers (gMedaforceGaugeTiles again, at BG1 tile 0x330)
        "name": "armor_panel", "blend": True, "overlay": True, "bg": 1, "bgcnt": 0, "icons": [], "lines": {},   # bgcnt: 0x1901, or 0x1801 in a close-up
        "numbers": [numbers(0x330, **GAUGE_DIGITS)],
    },
    {   # 22: prebattle.c prebattle_load_gfx / afterbattle_part_detail_restore_screen: the Rubberobo Medal prompt
        # (sprite frame 0x700: two 64x32 pieces of gPrebattleObjTiles, OBJ palette 11, its plate in colours 12-14).
        # START's capsule becomes the pad's button, "··· RUBBEROBO MEDAL" a line; both follow the sprite (hook 1).
        "name": "prebattle", "bg": 1, "bgcnt": 0x1801,
        # GET READY TO ROBATTLE (BG1 palette 12: the titles' style) and ROBATTLE FIELD (palette 10: fill 5 5 5 6 6,
        # rim 7, on the field box's top) at the window's resolution, the art's letters erased (the GBA's translated
        # art stays in telas/Prebattle for the ROM, not used here: its box moves with the words)
        "bgcnts": (0x500, 0x1801, 0x590A, 0x5B0B), "loads": [(0x4E6C9C, 0x06004000)],
        "layers": [(1, 0x4EFA34, 0x200, 0x0)],
        "erase_extra": [(1, (6, 17, 74, 18, 10, (5, 6, 7), 15)),          # the letters' top rim: the box's edge
                        (1, (6, 18, 74, 24, 10, (5, 6, 7, 13), 9))],      # the rest: the box's colour
        "obj_art": (0x4C7D10, 0x06012800, [(0, 0), (64, 0)], (12, 13, 14)),
        "obj_erase": [((5, 13, 108, 23), (1, 2, 3, 4, 5, 6), False), ((5, 2, 40, 13), (7, 8, 9, 10, 11), True)],
        # With the pad's buttons: [button] ··· WORDS on one row, centred on the plate (x 5-106, rows 2-21); with the
        # GBA's own (its capsule kept on top) the words on the art's row.
        "icons": [{"bg": 4, "tile": 1, "dx": 0.0, "dy": 0.0, "w": 10, "h": 10, "icon": "Plus_Button"}],
        "lines": {
            # smaller than the menus' titles (7 rows, as the Spain ROM's letters look): the bar is a thin one
            "prebattle_title": dict(TITLE_STYLE, bg=1, pal=12, x=18, x_end=238, text="GET READY TO ROBATTLE",
                                    base=10.5, grad=(3, 2, 1, 1, 1, 2, 3), size=7.0,
                                    erase=(17, 0, 240, 13, 12), erase_only=(1, 2, 3, 4, 13, 15)),
            "prebattle_field": label("ROBATTLE FIELD", 1, 10, 6, 23, (5, 5, 5, 6, 6), 7, (6, 17, 74, 24), size=5.0,
                                     only=(5, 6, 7), center=40.0, x_min=6, x_end=74, drop=13, drop_at=(1, 1)),
            "prebattle_rubberobo": {"bg": 4, "spr": 1, "pal": 27, "dots": True, "center": 56.0, "x_min": 6,
                                    "x_end": 106, "base": 14.5, "lead_icon": 0, "mode": "icons",
                                    "text": "RUBBEROBO MEDAL", "grad": (1,) * 5, "rim": 15, "drop": None,
                                    "drop_at": (0, 0), "track": 0.0, "space": -1.0, "size": 5.0},
            "prebattle_rubberobo_gba": {"bg": 4, "spr": 1, "pal": 27, "dots": True, "x": 7, "x_end": 106, "base": 21,
                                        "text_key": "prebattle_rubberobo", "mode": "gba",
                                        "text": "RUBBEROBO MEDAL", "grad": (1,) * 6, "rim": 15, "drop": None,
                                        "drop_at": (0, 0), "track": 0.0, "space": -1.0, "size": 6.0},
        },
    },
    {   # 23: name_entry.c name_entry_init_graphics (the player's / a Medal's name; gNameEntryBgTiles at BG char base 1,
        # gMedalIconTiles after them). The grid is the Spain ROM's in every language (tools/native/name_grid.py);
        # the title, the hint and the buttons' words are the language's.
        "name": "name_entry", "bg": 1, "bgcnt": 0x1F05, "bgcnts": (0x500, 0x1F05, 0x1E06, 0x1D07), "palette": 0x793428,
        "folder": "NameEntry", "loads": [(0x793628, 0x06004000)],
        "layers": [(1, 0x794E6C, 0, 0x4000), (2, 0x79514C, 0, 0x4000), (3, 0x795418, 0, 0x4000)],
        "busy": [(0x7520, 0x8000)],   # gMedalIconTiles
        # the GBA mode's art (es: the Spain ROM's capitals page, bg1_maiusculas.png): not over the grid, which
        # name_entry.c draws (name_grid.c)
        "free": [(0xA400, 0xC000)],   # after name_grid.c's tiles (0x8520-0xA3FF), up to tile 0x3FF
        # the title's letters erased to the backdrop (not to the bar's green under them)
        "erase_extra": [(1, (16, 0, 100, 13, 0, (1, 2, 3, 4, 13, 15), 0))],
        "gba_alias": {1: "bg1_maiusculas.png"}, "gba_skip": [(1, (0, 64, 256, 136)), (2, (0, 64, 256, 136))],
        "lines": {
            "ne_title": title("NAME ENTRY", 1, 0, 18, 236, (16, 0, 100, 13), erase_only=(1, 2, 3, 4, 13, 15)),
            # the hint: the art's antialiased letters in palette 1's 15 (yellow-green), right-aligned at 221
            "ne_hint": {"bg": 1, "pal": 1, "ink": 15, "outline": False, "x": 142, "right": 221.0, "x_min": 104,
                        "x_end": 222, "base": 32.0, "text": "TYPE YOUR NAME", "erase": (141, 24, 222, 34, 1)},
            "ne_max": {"bg": 1, "pal": 1, "ink": 15, "outline": False, "x": 181, "right": 221.0, "x_min": 104,
                       "x_end": 222, "base": 44.0, "text": "(MAX.10)", "erase": (180, 36, 222, 46, 1)},
            # the buttons (plates on BG2, palettes 8-10: fill 1 1 1 2 2, rim 3, shadow 4 a row under), centred on
            # their plates; BACK SPACE in two rows (a one-row word: ne_back_base = 146, ne_back_2 empty)
            "ne_space": label("SPACE", 1, 8, 43, 146, (1, 1, 1, 2, 2), 3, (43, 140, 69, 148), center=56.0, x_min=35,
                              x_end=78, drop=4, drop_at=(0, 1)),
            "ne_back": label("BACK", 1, 9, 106, 143, (1, 1, 1, 2, 2), 3, (106, 137, 132, 152), center=120.0,
                             x_min=99, x_end=142, drop=4, drop_at=(0, 1)),
            "ne_back_2": label("SPACE", 1, 9, 106, 150, (1, 1, 1, 2, 2), 3, (106, 137, 132, 152), center=120.0, x_min=99,
                               x_end=142, drop=4, drop_at=(0, 1)),
            "ne_end": label("END", 1, 10, 175, 146, (1, 1, 1, 2, 2), 3, (175, 140, 192, 148), center=184.0,
                            x_min=163, x_end=206, drop=4, drop_at=(0, 1)),
        },
        "icons": [],
    },
    # 24-30: the last screens of the game with drawn text (21/12/2026). Titles as the other screens'; tile bank 0x4000.
    link_screen("link_menu", "LinkMenu", 0x79AA40, 0x79AC40, [(1, 0x79C06C), (2, 0x79C260), (3, 0x79C3A0)],   # link_menu.c
                {"title_link": title("CONNECTION", 1, 0, 18, 238, (16, 0, 104, 13), erase_only=MENU_ONLY),
                 "link_fun": link_entry("JUST FOR FUN", 35), "link_real": link_entry("REAL ROBATTLE", 51),
                 "link_trade": link_entry("TRADE MEDAPARTS", 67), "link_give": link_entry("GIVE MEDAL", 83),
                 "link_exit": link_entry("DISCONNECT (SAVE)", 99)}),
    link_screen("part_trade", "PartTrade", 0x79C69C, 0x79C89C, [(1, 0x79DDCC), (3, 0x79E1DC)],   # link_trade.c
                {"title_part_trade": title("TRADE MEDAPARTS", 1, 0, 18, 238, (16, 0, 136, 13), erase_only=MENU_ONLY)}),
    # link_trade.c medal_trade_init_screen; "Lv." and the level beside it stay as art (the medals' lists do it too)
    link_screen("medal_trade", "MedalTrade", 0x79E4D8, 0x79E618, [(1, 0x79FDC0), (2, 0x79FEFC), (3, 0x7A0050)],
                {"title_medal_trade": title("GIVE MEDAL", 1, 5, 18, 238, (16, 0, 96, 13), erase_only=MENU_ONLY)})
    | {"game_cells": {0x0600E800 + 2 * c for c in (0x10B, 0x10C, 0x10D, 0x12B, 0x12C, 0x12D)},   # "Lv." hidden
       "busy": [(0x6EC0, 0x76C0)], "sentinel": (1, 1, 0)},   # the title's note   # after the 374 tiles: the digits, the small digits, the Medal's icon
    dict(link_screen("medal_rename", "MedalRename", 0x799B98, 0x799D98,   # medal_shop.c medal_rename_load_graphics
                     [(1, 0x79A634), (2, 0x79A78C), (3, 0x79A8BC)],
                     {"title_rename": title("NAME CHANGE SHOP", 1, 0, 18, 238, (16, 0, 142, 13), erase_only=MENU_ONLY)}),
         bgcnt=0x1F05, bgcnts=(0x500, 0x1F05, 0x1E06, 0x1D07), busy=[(0x4E20, 0x5E20)]),   # gMedalIconTiles
    {   # 28: race.c race_load_frame_bgs: gRaceBgTiles at char base 3; its maps have no header and take palette 12
        # (RAW_MAPS); the title's (gRaceBg2Tilemap, telas/Race/bg2.png) shows on BG1
        "name": "race", "folder": "Race", "bg": 1, "bgcnt": 0x1D0D, "bgcnts": (0x500, 0x1D0D, 0x1E0A, 0x1F0F),
        "palette": 0x7B3AF0 - 12 * 32, "loads": [(0x7B2CCC, 0x0600C000)], "free": [(0xDA80, 0xE800)],
        "layers": [(1, 0x7B3710, 0, 0xC000)], "art_bg": {1: 2}, "icons": [],
        "lines": {"title_race": title("MEDAROAD RACE", 1, 12, 18, 238, (16, 0, 120, 13), erase_only=MENU_ONLY)},
    },
    {   # 29: town_map.c town_map_load_graphics (maps of 30 x 20 cells; gMenuDigitTilesLz after the 516 tiles)
        "name": "town_map", "folder": "TownMap", "bg": 1, "bgcnt": 0x1E05, "bgcnts": (0x500, 0x1E05, 0x1D06, 0x1C07),
        "palette": 0x7871E4, "loads": [(0x7877C4, 0x06004000), (0x784CB0, 0x06008080)], "free": [(0x8460, 0xC000)],
        "layers": [(1, 0x78A844, 0, 0x4000), (2, 0x78A918, 0, 0x4000), (3, 0x78AA0C, 0, 0x4000)], "icons": [],
        "lines": {"title_town_map": title("TOWN MAP", 1, 0, 18, 238, (16, 0, 80, 13), erase_only=MENU_ONLY)},
    },
    dict(link_screen("test_mode", "TestMode", 0x790400, 0x790600,   # test_mode.c (the title's SELECT + START)
                     [(1, 0x791694), (2, 0x7917F4), (3, 0x7919C4)],
                     {"title_test_mode": title("TEST MODE", 1, 0, 18, 238, (16, 0, 88, 13), erase_only=MENU_ONLY),
                      "test_music": test_entry("MUSIC", 39), "test_effect": test_entry("EFFECT", 55),
                      "test_erase": test_entry("ERASE SAVED GAME", 71), "test_exit": test_entry("EXIT", 87)}),
         # the words' shadows, drawn on the panel under them (BG2, palette 3, colour 1)
         erase_extra=[(2, (28, 33, 116, 94, 3, (1,)))],
         loads=[(0x790600, 0x06004000), (0x784CB0, 0x06006940)],
         numbers=[dict(numbers(0x15F, count=10, rows=1, top=2, grad=(5,) * 5, rim=7), cb=0x4000)]),
    {   # 31: save_lost.c save_lost_load_graphics ("the saved data has been lost"): BG0 holds only the three lines (grey,
        # palette 0) over the panel of BG1; all of it erased, the lines in the message font
        "name": "save_lost", "folder": "SaveLost", "bg": 0, "bgcnt": 0x1F04, "bgcnts": (0x1F04, 0x1E05, 0x1D06, 0x3C07),
        "palette": 0x791CA8, "loads": [(0x791D88, 0x06004000)], "icons": [],
        "layers": [(0, 0x792CD0, 0, 0x4000), (1, 0x792E6C, 0, 0x4000), (3, 0x792FC4, 0, 0x4000)],
        "erase_extra": [(0, (40, 76, 212, 130, 0, tuple(range(1, 16)), 0))],
        "lines": {k: {"face": "msg", "bg": 0, "pal": 0, "x": 48, "base": b, "x_end": 206, "text": t, "ink": 15,
                      "outline": False}
                  for k, b, t in (("save_lost_1", 91, "We're very sorry."),
                                  ("save_lost_2", 107, "The saved data has been lost."),
                                  ("save_lost_3", 123, "Please start a new game."))},
    },
    {   # 32: medals_screen.c medalia_load_gfx (PC only, EXP_MEDALIA): the Medaforce page's art, its right half and
        # START / HELP cleared by the game; the title and the L / R icons as the Medaforce page's
        "name": "medalia", "numbers": [numbers(0x314, **LEVEL_DIGITS)], "busy": [(0x6600, 0x6680)], "folder": "MedalMedaforce", "palette": 0x4F2F20, "bg": 1, "bgcnt": 0,
        "loads": [(0x4E9020, 0x06004000), (0x4C3208, 0x06006280), (0x4C3524, 0x06006000), (0x4C3648, 0x06006680)],
        "layers": [(0, 0x4EF3F4, 0x200, 0x0), (1, 0x4EFCDC, 0x200, 0x0), (2, 0x4F07B8, 0x200, 0x0), (3, 0x4F187C, 0x200, 0x0)],
        "lines": {
            "title_medals": title("MEDALS", 1, 7, 18, 108, (16, 0, 68, 13)),
            "page_medalia": page("MEDALIA", 8, 131, 205),
        },
        "icons": [
            {"bg": 0, "tile": 0x201, "dx": 0.0, "dy": -1.0, "w": 16, "h": 16, "icon": "L_Button", "erase": (112, 1, 128, 13, 8)},
            {"bg": 0, "tile": 0x20D, "dx": 0.0, "dy": -1.0, "w": 16, "h": 16, "icon": "R_Button", "erase": (208, 1, 224, 13, 8)},
        ],
    },
]
assert len(SCREENS) <= 64, "port_text.c keeps the screens in 64-bit masks (UI_SCREENS_MAX)"
# The PC options screen (src/menu/options_screen.c, PC only): its texts by key (translation/<lang>/ui_text.txt
# overrides them, as the screens' lines); drawn at run time by port_text.c (port_opt_*). "|" splits a description's
# two lines. Faces: the tabs and the title in the titles' face, the rows in the menus' face, the descriptions in the
# message face, the key caps in the labels' face.
OPT_TEXT = {
    "pco_title": "OPTIONS", "pco_menu": "OPTIONS",   # pco_menu: the field menu's 5th entry
    "pco_tab_game": "GAME", "pco_tab_screen": "SCREEN", "pco_tab_sound": "SOUND", "pco_tab_controls": "CONTROLS",
    "pco_tab_mods": "MODS",
    "pco_mods_none": "No mods in the mods folder.",
    "pco_mods_restart": "A mod turned on or off works from|the next time the game starts.",
    "pco_mods_error": "ERROR",
    "pco_text_speed": "Text speed", "pco_text_speed_d": "How fast the dialogue appears|in the text box.",
    "pco_messages": "Messages", "pco_messages_d": "The Robattles' messages.|OFF skips them.",
    "pco_time": "Robattle time", "pco_time_d": "The Robattle clock starts at|40 (LONG), 30 (NORMAL) or 20 (SHORT).",
    "pco_bgm": "Battle music", "pco_bgm_d": "The Robattles' music.|Changing it plays a sample.",
    "pco_scene": "Battle animations", "pco_scene_d": "The attacks' close-ups in Robattle.|OFF makes the battles faster.",
    "pco_speed": "Game speed", "pco_speed_d": "Fast forward. Also keys {K:1} to {K:5},|or {ZR} / {ZL} on a controller.",
    "pco_hd_text": "Text", "pco_hd_text_d": "HD: the game's text at the window's|size; GBA: the game's own text.",
    "pco_msg_font": "Dialogue font", "pco_msg_font_d": "The letters of the conversations.|This text shows how they look.",
    "pco_msg_size": "Dialogue size", "pco_msg_size_d": "LARGE makes the letters of the|conversations bigger.",
    "pco_wide": "Widescreen", "pco_wide_d": "The map wider, for wide screens;|the other screens keep their size.",
    "pco_voxel": "Field view", "pco_voxel_d": "The map in 3D, drawn from the game's own art;|menus and battles stay as they are.",
    "pco_fullscreen": "Full screen", "pco_fullscreen_d": "The game on the whole screen.|Also {K:F11} or {K:ALT}+{K:ENTER}.",
    "pco_scale": "Picture", "pco_scale_d": "FIT fills the window; INTEGER keeps|every pixel the same size.",
    "pco_volume": "Volume", "pco_volume_d": "The volume of the music|and the sounds.",
    "pco_song_test": "Music test", "pco_song_test_d": "{A} plays the song. Leaving the|screen puts the last one back.",
    "pco_se_test": "Effect test", "pco_se_test_d": "{A} plays the sound effect.|The game's own sound test.",
    "pco_icons": "Button icons", "pco_icons_d": "AUTO follows the last device used;|GBA shows the game's own icons.",
    "pco_key_a": "A Button", "pco_key_b": "B Button", "pco_key_select": "SELECT", "pco_key_start": "START",
    "pco_key_right": "Right", "pco_key_left": "Left", "pco_key_up": "Up", "pco_key_down": "Down",
    "pco_key_r": "R Button", "pco_key_l": "L Button",
    "pco_key_d": "Press {A} to choose another key.|Swapped if another button had it.",
    "pco_key_wait": "Press the new key...|{K:ESC} cancels.",
    "pco_lang": "Language", "pco_lang_d": "The game's language: dialogue,|menus and screens.",
    # the languages' names (port_text.c: each in its own words): their letters in every language's faces
    "pco_lang_names": "ENGLISH ESPAÑOL PORTUGUÊS",
    "pco_reset_keys": "Reset keys", "pco_reset_keys_d": "The keyboard's keys back to|{K:Z} {K:X} {K:A} {K:S}, arrows, {K:ENTER}, {K:BKSP}.",
    "pco_v_on": "ON", "pco_v_off": "OFF", "pco_v_2d": "2D", "pco_v_3d": "3D", "pco_v_normal": "NORMAL", "pco_v_large": "LARGE", "pco_v_fast": "FAST", "pco_v_faster": "FASTER",
    "pco_v_instant": "INSTANT", "pco_v_long": "LONG", "pco_v_short": "SHORT", "pco_v_theme": "THEME",
    "pco_v_hd": "HD", "pco_v_gba": "GBA", "pco_v_fit": "FIT", "pco_v_integer": "INTEGER", "pco_v_auto": "AUTO",
    "pco_v_switch": "SWITCH", "pco_v_xbox": "XBOX", "pco_v_ps": "PLAYSTATION", "pco_v_keys": "KEYBOARD",
    "pco_ruleset": "Ruleset", "pco_ruleset_d": "Chosen at New Game and kept with|the save: it cannot change in the game.",
    # the first-run screen (platform/pc/port_first_run.c): # in pfr_save_ok is the slot's number; pfr_rom_<patch>:
    # the ROM that patches/<patch>.bps took
    "pfr_title": "WELCOME",
    "pfr_intro": "Medabots Native does not come with the game. Choose the .gba file of your own Medabots cartridge: "
                 "Rokusho or Metabee, USA or Europe. It is checked and set up once; from then on the game starts "
                 "straight away.",
    "pfr_lang": "Language", "pfr_pick": "CHOOSE ROM", "pfr_quit": "QUIT",
    "pfr_drop": "You can also drag the .gba file onto this window.",
    "pfr_err_rom": "This ROM is not one of the accepted versions (Medabots Rokusho or Metabee, USA or Europe). Use "
                   "an unmodified dump of your cartridge.",
    "pfr_err_read": "The file could not be read.", "pfr_err_write": "The game could not be written to its folder.",
    "pfr_done": "ALL SET", "pfr_ok": "ROM accepted:",
    "pfr_rom_medabots": "Medabots Rokusho (USA)", "pfr_rom_metabee_us": "Medabots Metabee (USA)",
    "pfr_rom_metabee_eu": "Medabots Metabee (Europe)", "pfr_rom_rokusho_eu": "Medabots Rokusho (Europe)",
    "pfr_rom_rokusho_eu_gbatemp": "Medabots Rokusho (Europe)",
    "pfr_save_d": "Optional: bring a save of Medabots Expanded (.sav). It goes to the first free save slot. You can "
                  "also drag it onto this window.",
    "pfr_save": "IMPORT SAVE", "pfr_save_ok": "Save brought to slot #.",
    "pfr_save_bad": "This file is not a Medabots save.", "pfr_save_full": "All 10 save slots are taken.",
    "pfr_play": "PLAY",
    # the packs (platform/pc/port_packs.c): another game's Medabots, from the player's own ROM of it
    "pfr_packs_d": "Optional: the Medabots of Shingata Medarot and Medarot Navi come from your own ROM of those "
                   "games (Japan, Kabuto or Kuwagata).",
    "pfr_pack_shingata": "SHINGATA: CHOOSE ROM", "pfr_pack_navi": "NAVI: CHOOSE ROM",
    "pfr_pack_shingata_ok": "SHINGATA: OK", "pfr_pack_navi_ok": "NAVI: OK",
    "pfr_pack_ok": "Pack imported: #.",
    "pfr_err_pack_rom": "This ROM is not one of the packs' (Shingata Medarot or Medarot Navi, Japan, Kabuto or "
                        "Kuwagata).",
    "pcp_needs_navi": "Needs the Navi pack:|OPTIONS, MODS.",
    "pcp_needs_shingata": "Needs the Shingata pack:|OPTIONS, MODS.",
    "pcp_needs_mod": "Needs its mod:|OPTIONS, MODS.",
    "pcp_shingata": "SHINGATA MEDAROT", "pcp_navi": "MEDAROT NAVI",
    "pcp_no_rom": "NOT ADDED", "pcp_in": "ON", "pcp_off": "OFF",
    "pcp_toggle_d": "Turns its Ruleset on or off, from|the next time the game starts.",
    "pcp_title": "Changed only from the title|screen.",
    "pcp_unused": "This game's Ruleset does not use this pack.",
    "pcp_d": "{A}: choose any ROM to add another|Ruleset.",
    "pcp_restart": "Pack imported. It is in from|the next time the game starts.",
    # the save slots (src/menu/save_slots.c): pcs_date is strftime's format
    "pcs_title_load": "CONTINUE", "pcs_title_new": "NEW GAME", "pcs_empty": "EMPTY",
    "pcs_time": "Time", "pcs_rules": "Ruleset", "pcs_saved": "Last played", "pcs_date": "%m/%d/%Y %H:%M",
    "pcs_empty_load_d": "Nothing saved here.|Pick a saved game.",
    "pcs_empty_new_d": "{A} starts a new game.",
    "pcs_overwrite": "Replace this save?|Only when the new game is saved.",
    # the rulesets (the slot list's New Game, after the slot): pcr_<ruleset>_d describes one
    "pcr_title": "RULESET", "pcr_missing": "Not in this build yet.",
    "pcr_kabuto_d": "The Kabuto version with the fixes and|with the Japanese content.",
    "pcr_kuwagata_d": "The Kuwagata version with the fixes and|with the Japanese content.",
    "pcr_2core_d": "The Expanded without extra bots:|every Medal and the event changes.",
    "pcr_shingata_d": "2CORE with the Shingata Medarot bots.",
    "pcr_navi_d": "2CORE with the Medarot Navi bots|and the Medachange.",
    "pcr_custom_d": "2CORE with the mods that are on.",
    "pcr_expanded_d": "Everything: the Shingata and Navi bots,|every Medal and the Medachange.",
    "pcr_ngplus": "NEW GAME+",
    "pcr_ngplus_d": "A finished game's Medals (level 1, skills|kept) and parts. Much stronger foes.",
    "pcr_ngplus_missing": "Needs a finished game (in its|post-game) in another slot.",
    "pcs_title_ngplus": "FINISHED GAME",
    "pcs_ngplus_need": "Not finished yet:|pick a game in its post-game.",
}
ASCII = "".join(chr(c) for c in range(32, 127))


STYLES = {
    "sharp": {"ss": 1, "gain": 1.8, "cut": 70, "shadow": True},
    "sharp-flat": {"ss": 1, "gain": 1.8, "cut": 70, "shadow": False},
    "smooth": {"ss": SS, "gain": 1.0, "cut": 9, "shadow": False},
}
# "hd" (default): not tiles; the text layer at the window's resolution (platform/pc/port_text.c)


def gba_lz77(rom, off):
    """The BIOS's LZ77 (header 0x10, as LZ77UnCompVram / dma3_copy_or_decompress)."""
    size, out, i = int.from_bytes(rom[off + 1:off + 4], "little"), bytearray(), off + 4
    while len(out) < size:
        flags = rom[i]
        i += 1
        for b in range(8):
            if len(out) >= size:
                break
            if flags & 0x80 >> b:
                d = rom[i] << 8 | rom[i + 1]
                i += 2
                for _ in range((d >> 12) + 3):
                    out.append(out[-(d & 0xFFF) - 1])
            else:
                out.append(rom[i])
                i += 1
    return bytes(out)


def lz_decompress(rom, off):
    """The game's LZ ("Le" header), as src/engine/decompress.c; the BIOS's LZ77 (0x10) too."""
    if rom[off] == 0x10:
        return gba_lz77(rom, off)
    assert rom[off:off + 2] == b"Le", f"no LZ block at {off:#x}"
    size = rom[off + 2] | rom[off + 3] << 8 | rom[off + 4] << 16
    out, i = bytearray(), off + 6
    while len(out) < size:
        flags = rom[i]
        i += 1
        for _ in range(4):
            if len(out) >= size:
                break
            mode, flags = flags & 3, flags >> 2
            if mode == 0:
                tok = rom[i] | rom[i + 1] << 8
                i += 2
                back, n = (tok & 0xFFF) + 5, (tok >> 12) + 3
            elif mode == 1:
                tok = rom[i]
                i += 1
                back, n = (tok & 3) + 1, (tok >> 2) + 2
            else:
                n = 1 if mode == 2 else 3
                out += rom[i:i + n]
                i += n
                continue
            for _ in range(n):
                out.append(out[-back])
    return bytes(out[:size])


RAW_MAPS = {0x7B3710: (32, 0xC000)}   # tilemaps with no header: (columns, what the game adds to each cell)


def read_map(rom, off):
    m = lz_decompress(rom, off)
    if off in RAW_MAPS:
        w, add = RAW_MAPS[off]
        m = w.to_bytes(4, "little") + (len(m) // 2 // w).to_bytes(4, "little") + bytes(8) + b"".join(
            (int.from_bytes(m[i:i + 2], "little") + add & 0xFFFF).to_bytes(2, "little") for i in range(0, len(m), 2))
    return bytearray(m), int.from_bytes(m[0:4], "little")


class Face:
    """Font + style; spec = TTF[@weight[,width]]. Sized so that "H" is cap px tall."""

    def __init__(self, spec, cap=7, style="sharp"):
        self.cap, self.style = cap, STYLES[style]
        ss = self.ss = self.style["ss"]
        path, _, axes = spec.partition("@")
        want = dict(zip((b"Weight", b"Width"), (float(v) for v in axes.split(",")))) if axes else {}

        def make(size):
            f = ImageFont.truetype(path, size)
            if want:
                f.set_variation_by_axes([want.get(a["name"] if isinstance(a["name"], bytes) else a["name"].encode(),
                                                  a["default"]) for a in f.get_variation_axes()])
            b = f.getbbox("H", anchor="ls")
            return f, b[3] - b[1]

        size = cap * ss
        while make(size + 1)[1] <= cap * ss:
            size += 1
        while size > 1 and make(size)[1] > cap * ss:
            size -= 1
        self.font = make(size)[0]


def raster(face, text):
    """text -> (width in px, 8 rows of indices 0-15); capitals from the top row."""
    ss, st, font = face.ss, face.style, face.font
    w = int(font.getlength(text)) + 2 * ss
    im = Image.new("L", (w + (-w % ss), 8 * ss))
    ImageDraw.Draw(im).text((0, face.cap * ss), text, font=font, fill=255, anchor="ls")
    if ss > 1:
        im = im.resize((im.width // ss, 8), Image.BOX)
    rows = [[min(15, round(v * st["gain"] * 15 / 255)) if v >= st["cut"] else 0 for v in
             (im.getpixel((x, y)) for x in range(im.width))] for y in range(8)]
    if st["shadow"]:
        for y in range(7, 0, -1):
            for x in range(len(rows[0]) - 1, 0, -1):
                if not rows[y][x] and rows[y - 1][x - 1] > 4:
                    rows[y][x] = 1
    return max((x + 1 for row in rows for x, v in enumerate(row) if v), default=0), rows


def read_texts(path):
    out = {}
    if path:
        for ln in Path(path).read_text(encoding="utf-8").splitlines():
            if ln.strip() and not ln.lstrip().startswith("#") and "=" in ln:
                k, v = ln.split("=", 1)
                out[k.strip()] = v.strip()
    return out


def build(rom, s, face, texts):
    """-> (tiles {n: 32 bytes}, cells {cell index: raw map value}) to write over what the game loaded."""
    ntiles = len(lz_decompress(rom, s["tiles"])) // 32
    maps = [read_map(rom, off) for off in s["maps"]]
    uses = {}
    for m, w in maps:
        for i in range((len(m) - 16) // 2):
            n = int.from_bytes(m[16 + 2 * i:18 + 2 * i], "little") & 0x3FF
            uses[n] = uses.get(n, 0) + 1
    m, w = maps[s["text_map"]]
    pal = s["pal"][1]
    tiles, cells = {}, {}
    for name, ln in s["lines"].items():
        text = texts.get(name, ln["text"])
        width, rows = raster(face, text)
        if ln["x"] + width > ln["x_end"]:
            raise SystemExit(f"ui_text: '{text}' ({name}) is {width} px; {ln['x_end'] - ln['x']} fit")
        for cy in range(ln["y"] // 8, (ln["y"] + 7) // 8 + 1):
            for cx in range(ln["x"] // 8, (ln["x_end"] - 1) // 8 + 1):
                i = cy * w + cx
                cell = cells.get(i, int.from_bytes(m[16 + 2 * i:18 + 2 * i], "little"))
                n = cell & 0x3FF
                px = [[0] * 8 for _ in range(8)]
                for y in range(8):
                    for x in range(8):
                        sy, sx = cy * 8 + y - ln["y"], cx * 8 + x - ln["x"]
                        if 0 <= sy < 8 and 0 <= sx < len(rows[0]):
                            px[y][x] = rows[sy][sx]
                ink = any(v for r in px for v in r)
                owned = n in tiles or (n != 0 and uses[n] == 1 and cell >> 12 == pal and not cell & 0xC00)
                if not owned:
                    if not ink:
                        continue
                    if n != 0:
                        raise SystemExit(f"ui_text: {name} crosses cell ({cx},{cy}), tile {n:#x} of other art")
                    n = ntiles
                    ntiles += 1
                    if n >= s["max_tiles"]:
                        raise SystemExit(f"ui_text: {s['name']}: no VRAM left for new tiles ({s['max_tiles']})")
                    cells[i] = n | pal << 12
                old = tiles.get(n, bytes(32))
                tiles[n] = bytes((old[y * 4 + x // 2] if not (px[y][x] or px[y][x + 1]) else
                                  px[y][x] | px[y][x + 1] << 4) for y in range(8) for x in range(0, 8, 2))
    return tiles, cells


BAKE = 8   # atlas pixels per GBA pixel (linear filtering takes it down to the window's size)


def owned_tiles(rom, s):
    """The tiles that belong only to the screen's text lines (unique in the 4 maps, text palette, not flipped)."""
    maps = [read_map(rom, off) for off in s["maps"]]
    uses = {}
    for m, w in maps:
        for i in range((len(m) - 16) // 2):
            n = int.from_bytes(m[16 + 2 * i:18 + 2 * i], "little") & 0x3FF
            uses[n] = uses.get(n, 0) + 1
    m, w = maps[s["text_map"]]
    out = set()
    for ln in s["lines"].values():
        for cy in range(ln["y"] // 8, (ln["y"] + 7) // 8 + 1):
            for cx in range(ln["x"] // 8, (ln["x_end"] - 1) // 8 + 1):
                i = cy * w + cx
                cell = int.from_bytes(m[16 + 2 * i:18 + 2 * i], "little")
                n = cell & 0x3FF
                if n and uses[n] == 1 and cell >> 12 == s["pal"][1] and not cell & 0xC00:
                    out.add(n)
    return sorted(out)


def erase(rom, s, rects):
    """rects = [(x0, y0, x1, y1[, palette[, bg]])] on the text BG (or BG bg) (pixels, end excluded): those pixels of the
    tiles under them (only the cells of that palette, if given) cleared; the rest of each tile stays.
    -> {VRAM address: 32 bytes}."""
    data = lz_decompress(rom, s["tiles"])
    maps = [read_map(rom, off) for off in s["maps"]]
    cells = {}
    for r in rects:
        x0, y0, x1, y1 = r[:4]
        m, w = maps[r[5] if len(r) > 5 else s["text_map"]]
        for y in range(y0, y1):
            for x in range(x0, x1):
                i = (y // 8) * w + x // 8
                c = int.from_bytes(m[16 + 2 * i:18 + 2 * i], "little")
                if len(r) > 4 and r[4] is not None and c >> 12 != r[4]:
                    continue
                xx, yy = (7 - x % 8 if c & 0x400 else x % 8), (7 - y % 8 if c & 0x800 else y % 8)
                cells.setdefault((id(m), i), (c, set(), i, w, r[6] if len(r) > 6 else None))[1].add((xx, yy))
    uses = {}
    for mm, _ in maps:
        for i in range((len(mm) - 16) // 2):
            n = int.from_bytes(mm[16 + 2 * i:18 + 2 * i], "little") & 0x3FF
            uses[n] = uses.get(n, 0) + 1
    out = {}
    for c, pts, i, w, only in cells.values():
        n = c & 0x3FF
        if n == 0:
            continue
        if uses[n] > 1 and only is None:
            raise SystemExit(f"ui_text: {s['name']}: tile {n:#x} (cell {i % w},{i // w}) is used {uses[n]} times")
        t = bytearray(out.get(s["tile_vram"] + n * 32, data[n * 32:n * 32 + 32]))
        for xx, yy in pts:
            f = fill_at(data[n * 32:n * 32 + 32], only, xx, yy) if only is not None else 0
            if only is None or (t[yy * 4 + xx // 2] >> 4 * (xx & 1) & 15) in only:
                t[yy * 4 + xx // 2] = t[yy * 4 + xx // 2] & 0xF0 | f if xx & 1 == 0 else t[yy * 4 + xx // 2] & 0x0F | f << 4
        out[s["tile_vram"] + n * 32] = bytes(t)
    return out


def fill_index(t, only):
    """The colour index the erased label pixels take: the tile's commonest index outside the label's (0 if none)."""
    n = {}
    for b in t:
        for v in (b & 15, b >> 4):
            if v not in only:
                n[v] = n.get(v, 0) + 1
    return max(n, key=n.get) if n else 0


def fill_at(t, only, x, y):
    """The colour an erased label pixel (x, y) of tile t takes: its nearest pixel in the row outside the label's
    colours (the band or panel the word sits on, row by row), else transparent when the tile has transparent pixels
    (a title over the background: its bottom rows, all letter, would take the bar under it), else fill_index."""
    row = [t[y * 4 + k // 2] >> 4 * (k & 1) & 15 for k in range(8)]
    for d in range(1, 8):
        for k in (x - d, x + d):
            if 0 <= k < 8 and row[k] not in only:
                return row[k]
    if 0 not in only and any(b & 15 == 0 or b >> 4 == 0 for b in t):
        return 0
    return fill_index(t, only)


def screen_vram(rom, s):
    vram = bytearray(0x10000)
    for off, addr in s["loads"]:
        b = lz_decompress(rom, off)
        vram[addr - 0x06000000:addr - 0x06000000 + len(b)] = b[:0x10000 - (addr - 0x06000000)]
    return vram


DEFAULT_BGCNTS = (0x500, 0x1801, 0x1902, 0x1A03)   # the menus' BG0-3 (medals_screen.c and the others)


def sentinel_cell(rom, s):
    """(VRAM address, value) of the screen's "sentinel": (bg, column, row) of a cell the game never writes over."""
    bg, cx, cy = s["sentinel"]
    off = next(o for lb, o, _, _ in s["layers"] if lb == bg)
    m, w = read_map(rom, off)
    v = int.from_bytes(m[16 + 2 * (cy * w + cx):18 + 2 * (cy * w + cx)], "little")
    return 0x06000000 + (s.get("bgcnts", DEFAULT_BGCNTS)[bg] >> 8 & 31) * 0x800 + 2 * (cy * 32 + cx), v


def free_tiles(rom, s):
    """VRAM addresses of BG tiles (0x4000-0x7FFF, tile numbers 0x200-0x3FF) nothing loads, draws ("busy": the
    screen's own copies at run time, such as the medal's icon) or shows on this screen: room for the translation's
    art where it needs a tile of its own."""
    busy = set()
    for off, addr in s["loads"]:
        a = addr - 0x06000000
        busy.update(range(a & ~31, a + len(lz_decompress(rom, off)), 32))
    for a0, a1 in s.get("busy", []):
        busy.update(range(a0, a1, 32))
    for bg, off, base, cb in s["layers"]:
        (m, w) = read_map(rom, off)
        busy.update(cb + ((int.from_bytes(m[16 + 2 * i:18 + 2 * i], "little") & 0x3FF) + base) * 32
                    for i in range((len(m) - 16) // 2))
    lo = min(cb for _, _, _, cb in s["layers"])   # a cell counts its tile from the layer's char base
    return [a for a in range(max(lo, 0x4000), 0x8000, 32) if a not in busy] +         [a for a0, a1 in s.get("free", []) for a in range(a0, a1, 32)]   # past 0x8000: the screen's own room


def apply_art(rom, s, vram, art_dir, items, report, cells_out=None, gba=False):
    """The translation's edited layers (art_dir/<folder>/bg<n>.png, 256x256 RGBA, as ui_referencia/telas has them):
    the cells that differ from the untouched extraction (art_dir/../_original/telas/<folder>/bg<n>.png; not the
    game's tiles, which hold other values at run time, such as gauges and digits), each pixel back to an index of
    its cell's palette (nearest colour), written into vram. A change that touches an area drawn as text at the window's resolution (items) is
    left out (that text comes from ui_text.txt). A cell that was empty, or whose tile the screen also shows elsewhere,
    gets a free tile of its own (free_tiles) and its tilemap entry in cells_out {VRAM address: value}.
    -> the VRAM offsets changed."""
    folder = Path(art_dir) / s.get("folder", "-") if art_dir else None
    if not folder or not folder.is_dir() or "palette" not in s or not any(folder.glob("bg*.png")):
        return set()   # (FieldMenu holds the labels in pixels instead: menu_word_art)
    pal = [int.from_bytes(rom[s["palette"] + 2 * i:s["palette"] + 2 * i + 2], "little") for i in range(256)]
    rgb = [((c & 31) * 255 // 31, (c >> 5 & 31) * 255 // 31, (c >> 10 & 31) * 255 // 31) for c in pal]
    changed = set()
    free = free_tiles(rom, s)
    bgcnts = s.get("bgcnts", DEFAULT_BGCNTS)

    def quantise(im, cx, cy, p):
        t = bytearray(32)
        for y in range(8):
            for x in range(8):
                r, g, b, al = im[cx * 8 + x, cy * 8 + y]
                v = 0 if al < 128 else min(range(16), key=lambda k: (rgb[p * 16 + k][0] - r) ** 2 +
                                           (rgb[p * 16 + k][1] - g) ** 2 + (rgb[p * 16 + k][2] - b) ** 2)
                t[y * 4 + x // 2] |= v << 4 * (x & 1)
        return bytes(t)

    for bg, off, base, cb in s["layers"]:
        n = s.get("art_bg", {}).get(bg, bg)   # the art's file is named after the ROM's map
        png = folder / f"bg{n}.png"
        orig = folder.parents[1] / "_original" / "telas" / s["folder"] / f"bg{n}.png"
        if gba:   # the GBA mode's art (gba_art): against the game's own (the USA extraction)
            png, orig = gba_layer(folder, s["folder"], n, gba == "whole", s.get("gba_alias", {}).get(bg))
        if not png or not png.exists():
            continue
        if not orig.exists():
            report.append(f"{s['folder']}/bg{bg}: no {orig} to compare with; not applied")
            continue
        im, om = Image.open(png).convert("RGBA"), Image.open(orig).convert("RGBA")
        same = lambda q, r: q == r or q[3] < 128 and r[3] < 128
        (m, w) = read_map(rom, off)
        h = (len(m) - 16) // 2 // w
        need = (min(w, 32) * 8, min(h, 32) * 8)   # (an old extraction of a 30 x 20 map: 152 rows, sheared)
        if im.size != om.size or im.size[0] < need[0] or im.size[1] < need[1]:
            report.append(f"{s['folder']}/bg{n}: {im.size} against {om.size}, the map needs {need}; not applied")
            continue
        im, om = im.load(), om.load()
        uses = {}
        for i in range(w * h):
            c = int.from_bytes(m[16 + 2 * i:18 + 2 * i], "little")
            uses.setdefault(cb + ((c & 0x3FF) + base) * 32, []).append(i)
        cells = {}   # cell -> new 32 bytes
        repal = set()   # cells that take another palette (and so a tile of their own)
        layer_pals = sorted({int.from_bytes(m[16 + 2 * j:18 + 2 * j], "little") >> 12 for j in range(w * h)
                             if int.from_bytes(m[16 + 2 * j:18 + 2 * j], "little") & 0x3FF})
        for i in range(w * h):
            cx, cy = i % w, i // w
            if cx >= 32 or cy >= 32:
                continue
            if all(same(im[cx * 8 + x, cy * 8 + y], om[cx * 8 + x, cy * 8 + y]) for y in range(8) for x in range(8)):
                continue
            c = int.from_bytes(m[16 + 2 * i:18 + 2 * i], "little")
            a = cb + ((c & 0x3FF) + base) * 32
            p = c >> 12

            def err(q):   # how far the art's colours are from palette q's
                return sum(min((rgb[q * 16 + k][0] - r) ** 2 + (rgb[q * 16 + k][1] - g) ** 2 +
                               (rgb[q * 16 + k][2] - b) ** 2 for k in range(1, 16))
                           for y in range(8) for x in range(8) for r, g, b, al in (im[cx * 8 + x, cy * 8 + y],)
                           if al >= 128)
            if err(p):   # the art moved other colours into the cell (a bar where a digit's colon
                q = min(layer_pals, key=err)   # was): the layer's palette that has them, on a tile of its own
                if err(q) < err(p):
                    c, p = c & 0x0FFF | q << 12, q
                    repal.add(i)
            t = bytearray(vram[a:a + 32])
            diff = False
            for y in range(8):
                for x in range(8):
                    r, g, b, al = im[cx * 8 + x, cy * 8 + y]
                    tx, ty = (7 - x if c & 0x400 else x), (7 - y if c & 0x800 else y)
                    o = ty * 4 + tx // 2
                    old = t[o] >> 4 * (tx & 1) & 15
                    if al < 128:
                        v = 0
                    else:   # nearest colour; index 0 too (the bottom layer shows it as the backdrop), the
                        # tile's own index when it is as near (the palettes repeat colours)
                        d = [(rgb[p * 16 + k][0] - r) ** 2 + (rgb[p * 16 + k][1] - g) ** 2 +
                             (rgb[p * 16 + k][2] - b) ** 2 for k in range(16)]
                        v = old if d[old] <= min(d) else d.index(min(d))
                    if old != v:
                        diff = True
                        t[o] = (t[o] & (0x0F if tx & 1 else 0xF0)) | v << 4 * (tx & 1)
            if diff or i in repal:
                cells[i] = (a, bytes(t), c)
        # changes in groups of touching cells; a group that meets a text-at-window-resolution area is left out
        left = set(cells)
        while left:
            grp, todo = set(), [left.pop()]
            while todo:
                i = todo.pop()
                grp.add(i)
                for dy in (-1, 0, 1):
                    for dx in (-1, 0, 1):
                        j = i + dy * w + dx
                        if j in left and abs(j % w - i % w) <= 1:
                            left.discard(j)
                            todo.append(j)
            xs = [i % w * 8 for i in grp]
            ys = [i // w * 8 for i in grp]
            box = (min(xs), min(ys), max(xs) + 8, max(ys) + 8)
            where = f"{s['folder']}/bg{bg} ({box[0]},{box[1]})-({box[2]},{box[3]})"
            under = [r for ib, r in items if ib == bg and r[0] < box[2] and box[0] < r[2] and r[1] < box[3] and box[1] < r[3]]
            if under and (not all(len(r) > 5 for r in under) or any(   # the text's area: the art stays out of it,
                    (cells[i][1][k // 2] >> 4 * (k & 1) & 15) in r[5] for r in under for i in grp for k in range(64)
                    if cells[i][2] >> 12 == r[4]   # each text against its own cells and colours
                    and r[0] < i % w * 8 + 8 and i % w * 8 < r[2] and r[1] < i // w * 8 + 8 and i // w * 8 < r[3]
                    and r[0] <= i % w * 8 + k % 8 <= r[2] and r[1] <= i // w * 8 + k // 8 <= r[3])):
                # unless only the label's colours are erased there and the art has none of them (a bar cleaned of
                # its word: the bar stays, the text is drawn over it)
                report.append(f"{where}: text at the window's resolution there (ui_text.txt)")
                continue
            if any(ib == bg and r[0] < box[2] and box[0] < r[2] and r[1] < box[3] and box[1] < r[3]
                   for ib, r in s.get("game_draws", [])):
                report.append(f"{where}: the game draws there (gauges, digits); not applied")
                continue
            news = {}   # tile -> the contents the group's cells want for it (several cells may show one tile)
            for i in grp:
                news.setdefault(cells[i][0], set()).add(cells[i][1])
            own = [i for i in grp if any(u not in grp for u in uses[cells[i][0]])   # empty or shared tiles,
                   or len(news[cells[i][0]]) > 1 or i in repal]       # or one tile, different edits; another palette
            if len(own) > len(free) or (own and cells_out is None):
                report.append(f"{where}: {len(own)} cells need a tile of their own, {len(free)} free; not applied")
                continue
            sbb = 0x06000000 + (bgcnts[bg] >> 8 & 31) * 0x800
            pals = [cells[i][2] >> 12 for i in grp if i not in own] or \
                   [int.from_bytes(m[16 + 2 * j:18 + 2 * j], "little") >> 12 for j in range(w * h)
                    if int.from_bytes(m[16 + 2 * j:18 + 2 * j], "little") & 0x3FF and
                    abs(j % w - min(grp) % w) <= 2 and abs(j // w - min(grp) // w) <= 2] or [0]
            for i in grp:
                a, t, c = cells[i]
                if i in own:   # a free tile, unflipped, in the palette of the art around it: its row's first (a
                    # word wider than its tiles, the title menu's NOVO JOGO, whose group meets OPÇÕES under it)
                    rp = [cells[j][2] >> 12 for j in grp if j not in own and j // w == i // w] or pals
                    p = c >> 12 if c & 0x3FF or i in repal else max(set(rp), key=rp.count)
                    a = free.pop(0)
                    t = quantise(im, i % w, i // w, p)
                    cells_out[sbb + 2 * (i // w * 32 + i % w)] = (a - cb) // 32 | p << 12   # VRAM: 32 a row
                vram[a:a + 32] = t
                changed.add(a)
            report.append(f"{where}: applied ({len(grp)} cells" + (f", {len(own)} on free tiles)" if own else ")"))
    return changed


def usa_layer(folder, name, bg):
    """The game's own layer (the USA extraction: en-US's, pt-BR's or the language's _original)."""
    rel = Path("ui_referencia/_original/telas") / name / f"bg{bg}.png"
    return next((r / rel for r in (folder.parents[3] / "en-US", folder.parents[3] / "pt-BR", folder.parents[2])
                 if (r / rel).exists()), None)


def gba_layer(folder, name, bg, whole=False, alias=None):
    """The art the GBA mode shows for a layer, and the game's to compare with -> (png or None, usa png): the
    translation's bg<n>_gba.png (its GBA version); with whole (ui_text.txt "gba_art = telas": the telas are the
    language's GBA art, es the Spain ROM's), its telas/bg<n>.png. Otherwise not the plain bg<n>.png: a USA-based
    translation's are the HD mode's art (bars cleaned of their words)."""
    usa = usa_layer(folder, name, bg)
    if usa is None:
        return None, None
    if (folder / f"bg{bg}_gba.png").exists():
        return folder / f"bg{bg}_gba.png", usa
    if whole and (folder / f"bg{bg}.png").exists():
        return folder / f"bg{bg}.png", usa
    if whole and alias and (folder / alias).exists():   # the layer's art under another name (NameEntry's pages)
        return folder / alias, usa
    return None, usa


def gba_obj_art(rom, s, art_dir):
    """A sprite's art in the GBA mode (s["gba_obj"]: the translation's PNG cut into the frame's OBJs, each 2 tiles
    high, 1D from tile, each pixel the nearest colour of the OBJ palette; transparent 0) -> {VRAM address: 32 bytes}."""
    o = s.get("gba_obj")
    png = Path(art_dir) / o["file"] if o and art_dir else None
    if not png or not png.exists():
        return {}
    im = Image.open(png).convert("RGBA").load()
    pal = [int.from_bytes(rom[o["palette"] + 2 * k:o["palette"] + 2 * k + 2], "little") for k in range(16)]
    rgb = [((c & 31) * 255 // 31, (c >> 5 & 31) * 255 // 31, (c >> 10 & 31) * 255 // 31) for c in pal]
    out, tile, x0 = {}, o["tile"], 0
    for wt in o["objs"]:
        for k in range(wt * 2):
            t = bytearray(32)
            for y in range(8):
                for x in range(8):
                    r, g, b, al = im[x0 + (k % wt) * 8 + x, (k // wt) * 8 + y]
                    v = 0 if al < 128 else min(range(1, 16), key=lambda i: (rgb[i][0] - r) ** 2 + (rgb[i][1] - g) ** 2 +
                                                (rgb[i][2] - b) ** 2)
                    t[y * 4 + x // 2] |= v << 4 * (x & 1)
            out[0x06010000 + (tile + k) * 32] = bytes(t)
        tile += wt * 2
        x0 += wt * 8
    return out


def gba_art(rom, s, art_dir, report, whole=False, skip=()):
    """The translation's art in the GBA mode (gba_layer), whole (text areas too) -> ({VRAM address: 32 bytes},
    {tilemap address: value})."""
    obj = gba_obj_art(rom, s, art_dir)
    if obj:
        return obj, {}
    if "gba_folder" in s:   # a screen whose HD text is not the general form (the title menu)
        s = dict(s, folder=s["gba_folder"], palette=s["gba_palette"], loads=s["gba_loads"], layers=s["gba_layers"],
                 bgcnts=s["gba_bgcnts"])
    if not art_dir or "layers" not in s or "palette" not in s or "folder" not in s or s["folder"] in skip:
        return {}, {}
    vram, cells = screen_vram(rom, s), {}
    rep = []
    changed = apply_art(rom, s, vram, art_dir, s.get("gba_skip", []), rep, cells, gba="whole" if whole else True)
    report += [f"{ln} (GBA mode)" for ln in rep   # (a "not applied" too: art that did not fit)
               if ("applied" not in ln or "not applied" in ln) and "window's resolution" not in ln]
    return {0x06000000 + a: bytes(vram[a:a + 32]) for a in changed}, cells


def erase_layers(rom, s, items, art_dir=None, report=None, cells=None):
    """General form: items = [(bg, (x0, y0, x1, y1, palette))] -> {VRAM address: 32 bytes}: the translation's edited
    art first (apply_art), then those pixels cleared in the tiles under them (cells of that palette only); a tile the
    maps also show outside these areas is an error."""
    vram = screen_vram(rom, s)
    art = apply_art(rom, s, vram, art_dir, items, report if report is not None else [], cells)
    layers = {bg: (read_map(rom, off), base, cb) for bg, off, base, cb in s["layers"]}
    uses = {}   # tile address -> the (bg, cell) that show it
    for bg, ((m, w), base, cb) in layers.items():
        for i in range((len(m) - 16) // 2):
            a = cb + ((int.from_bytes(m[16 + 2 * i:18 + 2 * i], "little") & 0x3FF) + base) * 32
            uses.setdefault(a, []).append((bg, i))
    covered = {(bg, (y // 8) * layers[bg][0][1] + x // 8) for bg, (x0, y0, x1, y1, *_) in items
               for y in range(y0, y1) for x in range(x0, x1)}
    bgcnts = s.get("bgcnts", DEFAULT_BGCNTS)
    moved = {(bg, k // 32 * layers[bg][0][1] + k % 32) for a in (cells or {}) for bg in layers   # (the map's grid)
             for k in [(a - 0x06000000 - (bgcnts[bg] >> 8 & 31) * 0x800) // 2] if 0 <= k < 0x400}
    # (cells the art gave a tile of their own)
    out = {}
    for bg, (x0, y0, x1, y1, pal, *rest) in items:
        only = rest[0] if rest else None   # only these colour indices (the label's), so shared tiles may stay
        fixed = rest[1] if len(rest) > 1 else None   # the erased pixels in this index (the box under the word)
        (m, w), base, cb = layers[bg]
        for y in range(y0, y1):
            for x in range(x0, x1):
                i = (y // 8) * w + x // 8
                c = int.from_bytes(m[16 + 2 * i:18 + 2 * i], "little")
                if (pal is not None and c >> 12 != pal) or not c & 0x3FF:
                    continue
                a = cb + ((c & 0x3FF) + base) * 32
                if a in art or (bg, i) in moved:   # the translation's art there (a bar cleaned of its word): kept
                    continue
                if only is None and any(u not in covered for u in uses[a]):   # shared with art that stays
                    raise SystemExit(f"ui_text: {s['name']}: tile at VRAM {a:#x} (cell {x // 8},{y // 8}) is also "
                                     f"shown outside the erased areas ({len(uses[a])} uses)")
                xx, yy = (7 - x % 8 if c & 0x400 else x % 8), (7 - y % 8 if c & 0x800 else y % 8)
                t = out.setdefault(0x06000000 + a, bytearray(vram[a:a + 32]))
                f = 0
                if only is not None:
                    if (t[yy * 4 + xx // 2] >> 4 * (xx & 1) & 15) not in only:
                        continue
                    f = fill_at(vram[a:a + 32], only, xx, yy) if fixed is None else fixed
                t[yy * 4 + xx // 2] = t[yy * 4 + xx // 2] & 0xF0 | f if xx & 1 == 0 else t[yy * 4 + xx // 2] & 0x0F | f << 4
    for a in art:
        out.setdefault(0x06000000 + a, bytearray(vram[a:a + 32]))
    return {a: bytes(t) for a, t in out.items()}


# The game's text codes 0x00-0x7F (../Medabots/tools/medarom.py ENCODING; 0x4C is the dollar sign in the USA font)
MSG_CHARS = (" ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789\u00b7"
             ".,'-/:?!\"()\u2665$&%\u00f5"
             "\u00c4\u00e4\u00c1\u00e1\u00c2\u00e2\u00c8\u00e8\u00c9\u00e9\u00ca\u00ea\u00cb\u00eb\u00ce\u00ee"
             "\u00cf\u00ef\u00cd\u00ed\u00d6\u00f6\u00d4\u00f4\u00d3\u00f3\u00dc\u00fc\u00db\u00fb\u00d9\u00f9"
             "\u00da\u00fa\u00df\u00c7\u00e7\u00d1\u00f1\u00a1\u00bf\u00c0\u00e0\u00c6\u00e6\u00c3\u00e3\u00d5")
assert len(MSG_CHARS) == 0x80
MSG_BAKE = 6     # the message fonts hold all 128 glyphs: a smaller atlas
TITLE_CAP = 9.0    # the titles' capitals: rows 2-10
TITLE_SLANT = 0.25
ITALIC = 0.2     # slant of the alternate message font (Roboto's variable font has no italic)


def hd_font(spec, cap=7, bake=BAKE):
    """Font sized so that "H" is cap * bake px (no hinting needed at this size)."""
    path, _, axes = spec.partition("@")
    want = dict(zip((b"Weight", b"Width"), (float(v) for v in axes.split(",")))) if axes else {}

    def make(size):
        f = ImageFont.truetype(path, size)
        if want:
            f.set_variation_by_axes([want.get(a["name"] if isinstance(a["name"], bytes) else a["name"].encode(),
                                              a["default"]) for a in f.get_variation_axes()])
        return f

    size = round(cap * bake)
    for _ in range(4):
        b = make(size).getbbox("H", anchor="ls")
        size = max(1, round(size * cap * bake / (b[3] - b[1])))
    return make(size)


def italic_of(spec):
    """The italic file next to a font (Roboto-VariableFont_wdth,wght.ttf -> Roboto-Italic-VariableFont_wdth,wght.ttf,
    Foo-Regular.ttf -> Foo-Italic.ttf), with the same axes; None when there is none."""
    path, at, axes = spec.partition("@")
    p = Path(path)
    for name in (p.name.replace("-VariableFont", "-Italic-VariableFont"), p.name.replace("-Regular", "-Italic")):
        if name != p.name and (p.parent / name).exists():
            return str(p.parent / name) + at + axes
    return None


def _fallback_font():
    """A character the font lacks (the game's heart, 0x4B) comes from here: MEDABOTS_UI_FALLBACK_FONT, else OpenMono
    (SIL OFL, credited in a release), else Segoe UI Symbol (Windows' own: dev builds only, not for a release)."""
    for p in (os.environ.get("MEDABOTS_UI_FALLBACK_FONT"),
              Path(os.environ.get("LOCALAPPDATA", "")) / "Microsoft/Windows/Fonts/OpenMono-Regular.ttf",
              "C:/Windows/Fonts/OpenMono-Regular.ttf", "C:/Windows/Fonts/seguisym.ttf"):
        if p and Path(p).exists():
            return Path(p)
    return Path("C:/Windows/Fonts/seguisym.ttf")


FALLBACK_FONT = _fallback_font()

# The kana page's letters (the unified text: 0xF6 turns it on, the J font's codes inside) come from Japanese fonts
# where the line's own font lacks them: KANA_FONTS["smooth"] (the lines, menus, dialogue), ["title"] (the slanted
# titles), ["pixel"] {em px: TTF} (the pixel faces: the labels, FUSION PIXEL). Set by generate() (build.py's
# --ui-kana-* flags); None / {} = the old fallback only. A smooth spec may end in ~K: its glyphs K times as wide
# (the titles' Noto Sans JP at the Latin's 70% width: TTF@800~0.7).
KANA_FONTS = {"smooth": None, "title": None, "pixel": {}}


def kana_items():
    """[(0x100 + J code, character)]: the kana page's glyphs in the by-code message fonts (text_codec, ../Medabots)."""
    import sys
    tools = Path(os.environ.get("MEDABOTS_DIR", ROOT.parent / "Medabots")) / "tools"
    if str(tools) not in sys.path:
        sys.path.insert(0, str(tools))
    import text_codec
    # + the name entry's ゛ / ゜ keys (GRID_DAKU / HANDAKU in src/menu/name_entry.c)
    return sorted((0x100 + code, ch) for ch, code in text_codec.KANA_ENC.items() if len(ch) == 1) + \
        [(0x200, "\u309b"), (0x201, "\u309c")]


def _kana_font(role, base_font, mono):
    """The Japanese font for a glyph base_font lacks: (font, mono, width scale) or None. A pixel one at whole
    pixels."""
    if role == "pixel":
        fonts = KANA_FONTS["pixel"]
        if not fonts:
            return None
        em = min(fonts, key=lambda e: abs(base_font.size / max(1, round(base_font.size / e)) - e))
        return ImageFont.truetype(fonts[em], em * max(1, round(base_font.size / em))), True, 1.0
    spec = KANA_FONTS.get(role) or KANA_FONTS["smooth"]
    if not spec:
        return None
    spec, _, k = spec.partition("~")
    path, _, axes = spec.partition("@")
    f = ImageFont.truetype(path, round(base_font.size))
    if axes:
        want = dict(zip((b"Weight", b"Width"), (float(v) for v in axes.split(","))))
        f.set_variation_by_axes([want.get(a["name"] if isinstance(a["name"], bytes) else a["name"].encode(),
                                          a["default"]) for a in f.get_variation_axes()])
    return f, mono, float(k or 1)


def lacks(font, ch):
    """1 when the font draws ch as its missing-glyph box (the mask of a private-use character no font has)."""
    def mask(c):
        m = font.getmask(c)
        return m.size, bytes(m)
    return ch.strip() != "" and mask(ch) == mask("\U000FFFFD")


def bake_atlas(font, items, slant=0.0, width=1024, pad=2, mono=False, kana=None):
    """items = [(code, character)] -> (atlas L image, [(code, x, y, w, h, ox, oy, adv)]), offsets from the pen on the
    baseline. slant > 0 leans the glyphs right (fake italic); mono: a pixel font, drawn without smoothing. A
    character the font lacks comes from the kana role's Japanese font (KANA_FONTS: "smooth", "title", "pixel"), else
    FALLBACK_FONT at the same size."""
    glyphs, x, y, row_h, ims = [], pad, pad, 0, []
    base_font, base_mono = font, mono
    kfont = None
    for cp, ch in items:
        font, mono, sq = base_font, base_mono, 1.0
        if lacks(font, ch):
            if kana and kfont is None:
                kfont = _kana_font(kana, base_font, base_mono) or False
            if kfont and not lacks(kfont[0], ch):
                font, mono, sq = kfont
            elif FALLBACK_FONT.exists():
                font = ImageFont.truetype(str(FALLBACK_FONT), round(base_font.size))
        l, t, r, b = font.getbbox(ch, anchor="ls")
        adv = font.getlength(ch) * sq
        if r <= l or b <= t:
            glyphs.append((cp, 0, 0, 0, 0, 0.0, 0.0, adv))
            continue
        gw = r - l   # the ink's width (narrowed by sq: a kana fallback ~K)
        if sq != 1.0:
            gw = max(1, round((r - l) * sq))
        lean = int(slant * max(-t, b)) + 1 if slant else 0
        w, h = gw + 2 * pad + 2 * lean, b - t + 2 * pad
        if x + w > width:
            x, y, row_h = pad, y + row_h + pad, 0
        im = Image.new("L", (w, h))
        if sq != 1.0:
            ink = Image.new("L", (r - l, b - t))
            ImageDraw.Draw(ink).text((-l, -t), ch, font=font, fill=255, anchor="ls")
            im.paste(ink.resize((gw, b - t), Image.LANCZOS), (pad + lean, pad))
            l = round(l * sq)
        else:
            d = ImageDraw.Draw(im)
            if mono:
                d.fontmode = "1"
            d.text((pad + lean - l, pad - t), ch, font=font, fill=255, anchor="ls")
        if slant:   # out(x, y) = in(x - slant * (baseline - y), y)
            base = pad - t
            im = im.transform(im.size, Image.AFFINE, (1, slant, -slant * base, 0, 1, 0),
                              Image.NEAREST if mono else Image.BICUBIC)
        ims.append((im, x, y))
        glyphs.append((cp, x, y, w, h, float(l - pad - lean), float(t - pad), adv))
        x += w + pad
        row_h = max(row_h, h)
    atlas = Image.new("L", (width, y + row_h + pad))
    for im, ax, ay in ims:
        atlas.paste(im, (ax, ay))
    return atlas, glyphs


ICON_STYLE = "Solid Duo/Dark theme"   # light icons with a dark letter, like the GBA's on the menus' dark backgrounds
ICON_BAKE = 6


ICON_OUTLINE = 0.06   # the icons' black outline, of the icon's width (as the dark rim of the text beside them)


def outlined(im):
    """The icon a little smaller, inside a black outline of its own shape (same size in all)."""
    from PIL import ImageFilter
    t = max(1, round(im.width * ICON_OUTLINE))
    inner = im.resize((im.width - 2 * t, im.height - 2 * t), Image.LANCZOS)
    out = Image.new("RGBA", im.size)
    out.paste(inner, (t, t))
    a = out.getchannel("A")
    for _ in range(t):
        a = a.filter(ImageFilter.MaxFilter(3))
    rim = Image.new("RGBA", im.size, (0, 0, 0, 255))
    rim.putalpha(a)
    return Image.alpha_composite(rim, out)


# The other button sets (Kenney's Input Prompts 1.5, CC0, kenney.nl), chosen at run time (port_sdl.c: --buttons, or
# Auto = the last device used): the GBA buttons as the port maps them (A, B, L, R, START, SELECT, Control Pad).
KENNEY_SETS = {
    "xbox": ("Xbox Series/Vector", {"A_Button": "xbox_button_color_a", "B_Button": "xbox_button_color_b",
                                    "L_Button": "xbox_lb", "R_Button": "xbox_rb", "Plus_Button": "xbox_button_menu",
                                    "Minus_Button": "xbox_button_view", "PlusControlPad_Default": "xbox_dpad",
                                    "ZR_Button": "xbox_rt", "ZL_Button": "xbox_lt"}),
    "ps": ("PlayStation Series/Vector", {"A_Button": "playstation_button_color_cross",
                                         "B_Button": "playstation_button_color_circle",
                                         "L_Button": "playstation_trigger_l1", "R_Button": "playstation_trigger_r1",
                                         "Plus_Button": "playstation5_button_options",
                                         "Minus_Button": "playstation5_button_create",
                                         "PlusControlPad_Default": "playstation_dpad",
                                         "ZR_Button": "playstation_trigger_r2", "ZL_Button": "playstation_trigger_l2"}),
    # the keyboard keys of port_sdl.c's read_keys: Z, X, A (L), S (R), Return (START), Backspace (SELECT), arrows
    "keys": ("Keyboard & Mouse/Vector", {"A_Button": "keyboard_z", "B_Button": "keyboard_x", "L_Button": "keyboard_a",
                                         "R_Button": "keyboard_s", "Plus_Button": "keyboard_return",
                                         "Minus_Button": "keyboard_backspace_icon_alternative",
                                         "PlusControlPad_Default": "keyboard_arrows",
                                         # no triggers on a keyboard: the options' "on a controller" hints show Xbox's
                                         "ZR_Button": "../../Xbox Series/Vector/xbox_rt",
                                         "ZL_Button": "../../Xbox Series/Vector/xbox_lt"}),
}
# the icons the options' descriptions put in a line ({A} {B} {L} {R} {START} {SELECT} {ZR} {ZL}, port_text.c)
OPT_INLINE_ICONS = ("A_Button", "B_Button", "L_Button", "R_Button", "Plus_Button", "Minus_Button", "ZR_Button",
                    "ZL_Button")
KENNEY_INK = (51, 51, 51, 255)   # the cut-out letters filled dark, as the Switch set's dark letter


def svg_image(path, size, fit=None):
    """An SVG rasterized size pixels wide (fit: a (x0, y0, x1, y1) box of the size x size square: its drawn part,
    cropped, fitted into that box, centred there)."""
    import pymupdf
    import io
    page = pymupdf.open(path)[0]
    z = size / page.rect.width * (4 if fit else 1)
    im = Image.open(io.BytesIO(page.get_pixmap(matrix=pymupdf.Matrix(z, z), alpha=True).tobytes("png"))).convert("RGBA")
    if not fit:
        return im
    im = im.crop(im.getchannel("A").getbbox())
    x0, y0, x1, y1 = fit
    k = min((x1 - x0) / im.width, (y1 - y0) / im.height)
    im = im.resize((max(1, round(im.width * k)), max(1, round(im.height * k))), Image.LANCZOS)
    out = Image.new("RGBA", (size, size))
    out.paste(im, ((x0 + x1 - im.width) // 2, (y0 + y1 - im.height) // 2))
    return out


def filled(im, ink):
    """The icon over its own silhouette in ink (the holes - the letter cut out of the button - become ink)."""
    from PIL import ImageDraw
    a = im.getchannel("A").point(lambda v: 255 if v > 24 else 0)
    pad = Image.new("L", (a.width + 2, a.height + 2), 0)
    pad.paste(a, (1, 1))
    ImageDraw.floodfill(pad, (0, 0), 128)
    inside = pad.crop((1, 1, a.width + 1, a.height + 1)).point(lambda v: 0 if v == 128 else 255)
    base = Image.new("RGBA", im.size, ink)
    base.putalpha(inside)
    return Image.alpha_composite(base, im)


def bake_icons(folder, names, kenney=None):
    """The icon set's SVGs (Switch Button Icons [Essential pack], CC BY 4.0, Gioele Casazza) rasterized at ICON_BAKE
    pixels per GBA pixel for a 16-pixel icon, then with kenney (the Input Prompts folder) one row per KENNEY_SETS set
    -> (RGBA atlas, [(x, y, w, h)] set by set, the number of sets)."""
    size = 16 * ICON_BAKE
    sets = [None] + ([k for k in KENNEY_SETS] if kenney else [])
    atlas = Image.new("RGBA", (max(1, len(names)) * (size + 2), len(sets) * (size + 2)))
    rects, ink = [], []
    # each other set's icon takes the Switch icon's drawn box (L / R are wide and low there, the rest round)
    boxes = {n: svg_image(Path(folder) / ICON_STYLE / f"{n}.svg", size).getchannel("A").getbbox() for n in names}
    for row, key in enumerate(sets):
        for k, n in enumerate(names):
            if key is None:
                im = svg_image(Path(folder) / ICON_STYLE / f"{n}.svg", size)
            else:
                sub, files = KENNEY_SETS[key]
                im = filled(svg_image(Path(kenney) / sub / f"{files[n]}.svg", size, fit=boxes[n]), KENNEY_INK)
            im = outlined(im)
            x, y = k * (size + 2) + 1, row * (size + 2) + 1
            atlas.paste(im, (x, y))
            rects.append((x, y, im.width, im.height))
            if key is None:   # the drawn part's columns (the options' descriptions set icons in a line by them)
                box = im.getchannel("A").getbbox() or (0, 0, im.width, im.height)
                ink.append((box[0], box[2]))
    return atlas, rects, len(sets), ink


def text_width(font, text, track=0.0, space=-1.0, size=0.0):
    """GBA pixels; track, space as PortUiStyle; size: the glyphs' scale over the font's (0 = 1)."""
    k = size or 1.0
    if not track and space < 0:
        return font.getlength(text) / BAKE * k
    w = 0.0
    for n, ch in enumerate(text):
        w += space if ch == " " and space >= 0 else font.getlength(ch) / BAKE * k + (track if n < len(text) - 1 else 0)
    return w


def art_style(d):
    """A word's or number's style tuple (palette indices within its cells' palette)."""
    return (d["rim"], d.get("drop", 0), *d.get("drop_at", (0, 0)), list(d["grad"]), d.get("track", LABEL_TRACK),
            d.get("space", LABEL_SPACE), d.get("size", 0.0))


def c_style(st):
    rim, drop, ddx, ddy, grad, track, space, size = st or (0, 0, 0, 0, [], 0.0, -1.0, 0.0)
    return (f"{{{rim}, {drop}, {ddx}, {ddy}, {len(grad)}, {{{', '.join(str(g) for g in grad) or '0'}}}, "
            f"{track:.2f}f, {space:.2f}f, {size:.2f}f}}")


LABEL_CAP = 5.0   # the labels' pixel font is baked at this cap height (their size scales from it), apart from the hints'


PRESS_CAP = 5.0   # the title screen's PRESS START face (--ui-press-font) is baked at this cap height


def lf_cap(ln, cap):
    """The cap height the line's face was baked at (the titles' and the labels' own; the others the hints' cap)."""
    return {"title": TITLE_CAP, "label": LABEL_CAP, "press": PRESS_CAP}.get(ln.get("face"), cap)


def c_str(t):
    return '"' + "".join(c if 32 <= ord(c) < 127 and c not in '"\\' else "".join(f"\\{v:03o}" for v in c.encode())
                         for c in t) + '"'


# The options screen's own art (src/menu/options_screen.c): the player's edits in ui_referencia/telas/OptionsScreen
# (the translation's, else pt-BR's: the art has no words): bg2.png (the long bar: its rows 3-4 are the template of
# every row's bar) and one BG1 per tab, a file whose name has the tab's (jogo / game, tela / screen, som / sound,
# controles / controls). Turned into 4bpp tiles in the Medaparts list's palettes (rows 0-13, the screen loads them).
OPT_PALETTE = 0x4F3460   # gMedapartsListBgPalette (baserom)
OPT_PAGES = (("jogo", "juego", "game"), ("tela", "pantalla", "screen"), ("som", "sonido", "sound"),
             ("controles", "controle", "controls", "control"), ("mods",))   # a tab's BG1 file: a name with its word (pt-BR, es or en-US)
# the save screens' titles (src/menu/save_slots.c): CONTINUE, NEW GAME, the finished save (NEW GAME+), RULES; a BG1 like
# a tab's, its title only. gPortOptArt[6 + k]
SLOT_PAGES = (("continuar", "continue", "load"), ("novojogo", "nuevapartida", "partidanueva", "newgame", "new"),
              ("zerado", "terminado", "finished", "ngplus", "novojogo+", "partidanueva+", "nuevapartida+",
               "newgame+"), ("regras", "reglas", "rules"))
OPT_ART_COUNT = 1 + len(OPT_PAGES) + len(SLOT_PAGES)   # the bars, the tabs, the save screens' titles
# the tabs' word colours: the Medal pages' titles (ABILITY orange, MEDAFORCE blue, ROTATION purple, SKILL red):
# their palette (baserom) and row


def gba_rgb(c):
    return ((c & 31) * 255 // 31, (c >> 5 & 31) * 255 // 31, (c >> 10 & 31) * 255 // 31)


OPT_MATCH_ROWS = 11          # the Medaparts list's palette rows 0-10 are the art's to share (BG3 1-4, bars 10...)
OPT_EXTRA_ROWS = (11, 12, 13)  # free on the options screen (no layer uses them): a tab's own colours go there


def opt_art_layer(png, rows, report, extra=False, alt=None):
    """A 256x256 RGBA layer -> (tiles: [32 bytes], map: [1024 entries: tile index (0 = empty) | palette << 12],
    palette: [16 halfwords] per OPT_EXTRA_ROWS row it fills). Colours are compared at the GBA's 5 bits (an export
    writes 0xFF, a screenshot 0xF8). A cell whose colours are not all in one of the Medaparts rows 0-10 goes, with
    extra, to a row of its own colours (cells packed into OPT_EXTRA_ROWS); else it takes the nearest."""
    ims = [Image.open(png).convert("RGBA")] + ([alt] if alt else [])   # alt: a second map, same tiles and rows
    if ims[0].size != (256, 256):
        raise SystemExit(f"ui_text: {png}: 256x256 expected (as the export), got {ims[0].size}")
    five = lambda c: (c[0] >> 3, c[1] >> 3, c[2] >> 3)
    rows = [list(r) for r in rows[:OPT_MATCH_ROWS]]
    grid = []
    for im in ims:
        px = im.load()
        for cy in range(32):
            for cx in range(32):
                cols = [px[cx * 8 + x, cy * 8 + y] for y in range(8) for x in range(8)]
                grid.append([None if c[3] < 128 else five(c) for c in cols])
    # the cells no row holds: their colours packed into extra rows
    extras = []   # [[colours]] (index 0 transparent: colours from 1)
    where = {}
    for n, cols in enumerate(grid):
        used = {c for c in cols if c}
        if not used or any(used <= set(r[1:]) for r in rows) or not extra:
            continue
        for e, ex in enumerate(extras):
            if len(set(ex) | used) <= 15:
                ex += [c for c in sorted(used) if c not in ex]
                where[n] = e
                break
        else:
            if len(extras) < len(OPT_EXTRA_ROWS) and len(used) <= 15:
                extras.append(sorted(used))
                where[n] = len(extras) - 1
    full = rows + [[(0, 0, 0)] for _ in range(OPT_EXTRA_ROWS[0] - len(rows))] + [[(0, 0, 0)] + ex for ex in extras]
    tiles, index, cells, off = [bytes(32)], {bytes(32): 0}, [], 0
    for n, cols in enumerate(grid):
        used = {c for c in cols if c}
        if not used:
            cells.append(0)
            continue
        if n in where:
            best = OPT_EXTRA_ROWS[where[n]]
        else:   # the row with all its colours (else the fewest misses: those take the nearest)
            best = min(range(len(rows)), key=lambda r: (sum(c not in rows[r][1:] for c in used), r))
            if any(c not in rows[best][1:] for c in used):
                off += 1
        row = full[best]
        idx = [0 if c is None else row.index(c, 1) if c in row[1:] else
               1 + min(range(len(row) - 1), key=lambda k: sum((a - b) ** 2 for a, b in zip(c, row[1 + k])))
               for c in cols]
        b = bytes(idx[i] | idx[i + 1] << 4 for i in range(0, 64, 2))
        if b not in index:
            index[b] = len(tiles)
            tiles.append(b)
        cells.append(index[b] | best << 12)
    if off:
        report.append(f"{png.parent.name}/{png.name}: {off} cells with colours not in a palette row (nearest taken)")
    pal = [[0] + [r | g << 5 | b << 10 for r, g, b in ex] + [0] * (15 - len(ex)) for ex in extras]
    return tiles, cells[:1024], pal, cells[1024:]


OPT_LANG_TAGS = {"ptbr": "pt-BR", "pt-br": "pt-BR", "es": "es", "en-us": "en-US", "ja": "ja"}
OPT_TITLE_ART = "green"   # bg1_<lang>_green.png: the title as the title menu's OPTIONS (from the title screen)
OPT_TITLE_BOX = (0, 0, 112, 16)   # the title's part of a tab's BG1 (left of L)


def opt_art(rom, art_dir, report):
    """-> [(tiles, map, palette, map from the title screen) or None] for bg2, the five tabs' BG1 and the save
    screens' titles (SLOT_PAGES), then the field menu's and the team pick's labels, from the edited
    art (if any). A tab's file: bg1_<lang>_<tab word>.png (lang ptbr, es or en-US: in any language's folder) or
    bg1_<tab word>.png in the language's own; bg1_<lang>_green.png: its title for the options opened from the title
    screen (OPT_TITLE_BOX of it over each tab's)."""
    out = [None] * OPT_ART_COUNT
    if not art_dir:
        return out + [None, None]
    lang = Path(art_dir).parents[1].name
    own = Path(art_dir) / "OptionsScreen"
    ptbr = Path(art_dir).parents[2] / "pt-BR" / "ui_referencia" / "telas" / "OptionsScreen"
    # the bars (no text) fall back to pt-BR's
    folder = own if (own / "bg2.png").exists() else ptbr
    rows = [[(v & 31, v >> 5 & 31, v >> 10 & 31) for v in
             (int.from_bytes(rom[OPT_PALETTE + 32 * r + 2 * k:OPT_PALETTE + 32 * r + 2 * k + 2], "little")
              for k in range(16))] for r in range(14)]
    if (folder / "bg2.png").exists():
        out[0] = opt_art_layer(folder / "bg2.png", rows, report)
    pages, slots, title = {}, {}, None
    for d in dict.fromkeys((own, ptbr)):
        for f in sorted(d.glob("bg1_*.png")) if d.exists() else ():
            parts = f.stem.lower().split("_")[1:]
            tag = OPT_LANG_TAGS.get(parts[0]) if parts else None
            if (tag or (lang if d == own else None)) != lang:
                continue   # another language's words
            word = parts[-1] if len(parts) > (1 if tag else 0) else ""
            if word == OPT_TITLE_ART:
                title = title or f
            for k, names in enumerate(OPT_PAGES):
                if word and any(n.startswith(word) or word.startswith(n) for n in names) and k not in pages:
                    pages[k] = f
            for k, names in enumerate(SLOT_PAGES):
                if word and word in names and k not in slots:
                    slots[k] = f
    for k, f in pages.items():
        alt = None
        if title:
            alt = Image.open(f).convert("RGBA")
            alt.paste(Image.open(title).convert("RGBA").crop(OPT_TITLE_BOX), OPT_TITLE_BOX[:2])
        out[1 + k] = opt_art_layer(f, rows, report, extra=True, alt=alt)
        report.append(f"OptionsScreen: tab {k} <- {f.name}" + (f" (title from {title.name})" if title else ""))
    for k, f in slots.items():
        out[1 + len(OPT_PAGES) + k] = opt_art_layer(f, rows, report, extra=True)
        report.append(f"OptionsScreen: save screen title {SLOT_PAGES[k][-1]} <- {f.name}")
    out.append(menu_word_art(rom, lang, own, ptbr, report))
    out.append(team_role_art(rom, own.parent / "TeamRoles", report))
    out.append(cross_icon_art(rom, own.parent / "BattleCross"))
    out.append(choice_word_art(own.parent / "ChoiceMenu" / "sim_nao.png"))
    return out


TEAM_ROLES = ("leader", "partner1", "partner2")   # gTeamRoleLabelTiles' 32x16 sprites (frames 0x401-0x403)
TEAM_ROLE_PALETTE = 0x4E2ED8                      # gTeamRoleLabelObjPalette


def team_role_art(rom, folder, report):
    """The Robattle team pick's labels (LEADER, PARTNER 1, PARTNER 2) from telas/TeamRoles/<role>.png, 32x16 each
    in the labels' palette (transparent = empty) -> [8 tiles 4bpp or None] by role."""
    out = []
    for name in TEAM_ROLES:
        f = folder / f"{name}.png"
        if rom is None or not f.exists():
            out.append(None)
            continue
        row = [(v & 31, v >> 5 & 31, v >> 10 & 31) for v in
               (int.from_bytes(rom[TEAM_ROLE_PALETTE + 2 * k:TEAM_ROLE_PALETTE + 2 * k + 2], "little") for k in range(16))]
        im = Image.open(f).convert("RGBA")
        if im.size != (32, 16):
            raise SystemExit(f"ui_text: {f}: 32x16 expected, got {im.size}")
        px, tiles, miss = im.load(), bytearray(), set()
        for t in range(8):
            idx = []
            for y in range(8):
                for x in range(8):
                    c = px[(t % 4) * 8 + x, (t // 4) * 8 + y]
                    if c[3] < 128:
                        idx.append(0)
                        continue
                    c = (c[0] >> 3, c[1] >> 3, c[2] >> 3)
                    if c not in row[1:]:
                        miss.add(c)
                    idx.append(row.index(c, 1) if c in row[1:] else
                               1 + min(range(15), key=lambda k: sum((a - b) ** 2 for a, b in zip(c, row[1 + k]))))
            tiles += bytes(idx[i] | idx[i + 1] << 4 for i in range(0, 64, 2))
        if miss:
            report.append(f"TeamRoles: {f.name} ({len(miss)} colours not in the labels' palette: nearest)")
        out.append(bytes(tiles))
    return out


# The battle command cross's letters (H R L; the Spanish game's are C D I): files in telas/BattleCross, in the order of
# gBattleUiSpriteTiles' tiles 0x10-0x15 (bright) and 0x18-0x1D (blue, "_apagado"), 2 tiles each
CROSS_ICONS = (("cabeca", 16, 8), ("direito", 8, 16), ("esquerdo", 8, 16))
CROSS_PALETTE = 0x4E2F58                          # gPartsMenuObjPalette


def cross_icon_art(rom, folder):
    """-> the 12 tiles 4bpp, or None when the language has no letters of its own."""
    if rom is None or not folder.is_dir():
        return None
    row = [(v & 31, v >> 5 & 31, v >> 10 & 31) for v in
           (int.from_bytes(rom[CROSS_PALETTE + 2 * k:CROSS_PALETTE + 2 * k + 2], "little") for k in range(16))]
    out = bytearray()
    for tail in ("", "_apagado"):
        for name, w, h in CROSS_ICONS:
            f = folder / f"{name}{tail}.png"
            im = Image.open(f).convert("RGBA")
            if im.size != (w, h):
                raise SystemExit(f"ui_text: {f}: {w}x{h} expected, got {im.size}")
            idx = []
            for y in range(16 if h == 16 else 8):
                for x in range(w):
                    c = im.getpixel((x, y))
                    rgb = tuple(v >> 3 for v in c[:3])
                    if c[3] >= 128 and rgb not in row[1:]:
                        raise SystemExit(f"ui_text: {f}: colour {c[:3]} is not in the cross's palette")
                    idx.append(row.index(rgb, 1) if c[3] >= 128 else 0)
            for t in range(2):   # side by side (16x8) or one under the other (8x16)
                for y in range(8):
                    at = y * 16 + t * 8 if w == 16 else (t * 8 + y) * 8
                    out += bytes(idx[at + x] | idx[at + x + 1] << 4 for x in range(0, 8, 2))
    return bytes(out)


def choice_word_art(f):
    """Yes / No of the choice menus as the GBA draws them (gChoiceMenuLabelTiles: an empty tile, then 2x2 tiles a word),
    from a 32x16 grey PNG whose levels are the palette's indices x 17 (the game's own font); None = the game's."""
    if not f.is_file():
        return None
    im = Image.open(f).convert("L")
    if im.size != (32, 16):
        raise SystemExit(f"ui_text: {f}: 32x16 expected, got {im.size}")
    out = bytearray(b"\x11" * 32)
    for k in range(8):
        x0, y0 = k // 4 * 16 + k % 2 * 8, k % 4 // 2 * 8
        out += bytes(im.getpixel((x0 + x, y0 + y)) // 17 | im.getpixel((x0 + x + 1, y0 + y)) // 17 << 4
                     for y in range(8) for x in range(0, 8, 2))
    return bytes(out)


OPT_MENU_PALETTE = 0x488A84   # the field menu's labels' colours (BG palette 15 there)


FIELD_LABELS = ("medawatch", "item", "vehicle", "save", "options")


def menu_word_art(rom, lang, own, ptbr, report):
    """The field menu's labels drawn in the game's pixels, for the game's text (telas/FieldMenu/<label>.png, 96x16:
    the whole 12 x 2 label, swoosh and bar; white touching the edge is empty) -> [24 tiles 4bpp in the labels'
    palette, or None] for FIELD_LABELS. Without FieldMenu/options.png, OPTIONS is OptionsScreen/menu_opcoes_<lang>
    in the language of the other labels (the ROM's English unless the translation has a FieldMenu)."""
    field = own.parent / "FieldMenu"
    files = [field / f"{n}.png" for n in FIELD_LABELS]
    if not files[4].exists():
        word = lang if field.exists() else "en-US"
        files[4] = next((f for f in (ptbr / f"menu_opcoes_{word}.png", own / f"menu_opcoes_{word}.png",
                                     own / "menu_opcoes.png" if word == "pt-BR" else None) if f and f.exists()), files[4])
    row = [(v & 31, v >> 5 & 31, v >> 10 & 31) for v in
           (int.from_bytes(rom[OPT_MENU_PALETTE + 2 * k:OPT_MENU_PALETTE + 2 * k + 2], "little") for k in range(16))]
    out = []
    for f in files:
        if not f.exists():
            out.append(None)
            continue
        im = Image.open(f).convert("RGBA")
        if im.size != (96, 16):
            raise SystemExit(f"ui_text: {f}: 96x16 expected (the 12 x 2 label), got {im.size}")
        px, tiles, miss = im.load(), bytearray(), set()
        bg = px[0, 0]
        if bg[3] >= 128 and bg[:3] in ((255, 255, 255), (248, 248, 248)):   # an opaque background: empty
            seen, todo = set(), [(x, y) for x in range(96) for y in (0, 15)] + [(x, y) for y in range(16) for x in (0, 95)]
            while todo:
                x, y = todo.pop()
                if (x, y) in seen or not (0 <= x < 96 and 0 <= y < 16) or px[x, y][:3] != bg[:3]:
                    continue
                seen.add((x, y))
                px[x, y] = (0, 0, 0, 0)
                todo += [(x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)]
        for t in range(24):
            idx = []
            for y in range(8):
                for x in range(8):
                    c = px[(t % 12) * 8 + x, (t // 12) * 8 + y]
                    if c[3] < 128:
                        idx.append(0)
                        continue
                    c = (c[0] >> 3, c[1] >> 3, c[2] >> 3)
                    if c not in row[1:]:
                        miss.add(c)
                    idx.append(row.index(c, 1) if c in row[1:] else
                               1 + min(range(15), key=lambda k: sum((a - b) ** 2 for a, b in zip(c, row[1 + k]))))
            tiles += bytes(idx[i] | idx[i + 1] << 4 for i in range(0, 64, 2))
        report.append(f"FieldMenu: {f.parent.name}/{f.name}" +
                      (f" ({len(miss)} colours not in the labels' palette: nearest)" if miss else ""))
        out.append(bytes(tiles))
    return out


def write_opt_art(c, rom, art):
    entries = []
    for k, layer in enumerate(art):
        if not layer:
            entries.append("    {0, 0, 0, 0, 0},")
            continue
        tiles, cells, pal, alt = layer
        if alt:
            c.append(f"static const uint16_t sOptArtAlt{k}[1024] = {{")
            c += ["    " + ",".join(str(v) for v in alt[i:i + 32]) + "," for i in range(0, 1024, 32)]
            c.append("};")
        c.append(f"static const uint16_t sOptArtPal{k}[] = {{" + ", ".join(str(v) for r in pal for v in r) + (
            "" if pal else "0") + "};")
        c.append(f"static const uint8_t sOptArtTiles{k}[] = {{")
        c += ["    " + ",".join(str(v) for v in t) + "," for t in tiles]
        c += ["};", f"static const uint16_t sOptArtMap{k}[1024] = {{"]
        c += ["    " + ",".join(str(v) for v in cells[i:i + 32]) + "," for i in range(0, 1024, 32)]
        c.append("};")
        entries.append(f"    {{sOptArtTiles{k}, {len(tiles)}, sOptArtMap{k}, sOptArtPal{k}, {len(pal)}, "
                       f"{f'sOptArtAlt{k}' if alt else '0'}}},")
    c += [f"const struct PortOptArt gPortOptArt[{OPT_ART_COUNT}] = {{", *entries, "};", ""]


def write_c(path, label, screens, fonts=(), icons=None, label_face=-1, opt=None, opt_faces=(-1, -1, -1),
            icon_names=(), rom=None, opt_art_layers=None, msg_faces=()):
    """screens: per screen {tiles: {n: 32 bytes}, cells: {i: value}, lines: [(x, y, text)]} or None;
    fonts: [(atlas L image, glyphs, bake, cap)] (0 = the screens' lines, 1 / 2 = the message window)."""
    nl = chr(10)
    c = [f"// Generated by tools/native/ui_text.py ({label}): do not edit.",
         "// Glyphs baked from a font, the screens' text lines and VRAM writes (tile numbers, blank or font tiles);",
         "// no game graphics.", '#include "port_text.h"', ""]
    entries = []
    for k, (atlas, glyphs, bake, cap, *code) in enumerate(fonts):
        a4 = bytes(v >> 4 for v in atlas.tobytes())
        if len(a4) % 2:
            a4 += bytes(1)
        packed = bytes(a4[i] | a4[i + 1] << 4 for i in range(0, len(a4), 2))
        c.append(f"static const uint8_t sAtlas{k}[] = {{")
        c += ["    " + ",".join(str(v) for v in packed[i:i + 96]) + "," for i in range(0, len(packed), 96)]
        c += ["};", f"static const struct PortGlyph sGlyphs{k}[] = {{"]
        c += [f"    {{{g[0]}, {g[1]}, {g[2]}, {g[3]}, {g[4]}, {g[5]:.2f}f, {g[6]:.2f}f, {g[7]:.2f}f}}," for g in glyphs]
        c += ["    {0, 0, 0, 0, 0, 0, 0, 0}", "};", ""]
        entries.append(f"    {{sGlyphs{k}, {len(glyphs)}, sAtlas{k}, {atlas.width}, {atlas.height}, {float(bake)!r}f, "
                       f"{float(cap)!r}f, {int(bool(code and code[0]))}, {int(len(code) > 1 and bool(code[1]))}}},")
    c += ["const struct PortFont gPortFonts[] = {", *(entries or ["    {0, 0, 0, 0, 0, 0, 0, 0}"]), "};",
          f"const int gPortFontCount = {len(entries)};",
          "const uint32_t gPortMsgUnicode[128] = {" + ", ".join(str(ord(ch)) for ch in MSG_CHARS) + "};", ""]
    c.append(f"const int gPortFontLabel = {label_face}; // the labels' pixel face (its digits, x): -1 = none")
    c.append(f"const int gPortFontTitle = {opt_faces[0]}, gPortFontMenu = {opt_faces[1]}, gPortFontMsgU = {opt_faces[2]};")
    c.append("const struct PortMsgFace gPortMsgFaces[] = {" + "".join(
        f"{{{c_str(n)}, {a}, {b}, {u}, {px}, {large:.4f}f}}, " for n, a, b, u, px, large in msg_faces) + "{0}};")
    c.append(f"const int gPortMsgFaceCount = {len(msg_faces)};")
    c.append("const struct PortOptText gPortOptText[] = {")
    c += [f"    {{{c_str(k)}, {c_str(v)}}}," for k, v in (opt or {}).items()] + ["    {0, 0}", "};", ""]
    atlas, rects, nsets, ink = icons or (Image.new("RGBA", (1, 1)), [], 1, [])
    data = atlas.tobytes()
    c.append(f"const int gPortIconAtlasW = {atlas.width}, gPortIconAtlasH = {atlas.height}, "
             f"gPortIconCount = {len(rects) // nsets}, gPortIconSetCount = {nsets};")
    c.append("const uint8_t gPortIconAtlas[] = {")
    c += ["    " + ",".join(str(v) for v in data[i:i + 96]) + "," for i in range(0, len(data), 96)]
    c += ["};", "const struct PortIconRect gPortIcons[] = {"]
    c += [f"    {{{x}, {y}, {w}, {h}}}," for x, y, w, h in rects] + ["    {0, 0, 0, 0}", "};", ""]
    c.append("const uint16_t gPortIconInk[][2] = {" + "".join(f"{{{a}, {b}}}, " for a, b in ink) + "{0, 0}};")
    c.append("const char *const gPortIconNames[] = {" + "".join(f"{c_str(n)}, " for n in icon_names) + "0};")
    if rom:
        write_opt_art(c, rom, (opt_art_layers or [None] * OPT_ART_COUNT)[:OPT_ART_COUNT])
    else:
        c += [f"const struct PortOptArt gPortOptArt[{OPT_ART_COUNT}] = {{" + ", ".join(["{0}"] * OPT_ART_COUNT) + "};"]
    labels = ((opt_art_layers or [])[OPT_ART_COUNT:OPT_ART_COUNT + 1] or [None])[0] or [None] * 5
    c.append("const int gPortFieldLabelMask = %d; // the field menu's labels in pixels (telas/FieldMenu), by bit"
             % sum(1 << k for k, t in enumerate(labels) if t))
    c.append("const uint8_t gPortFieldLabels[5][24 * 32] = {" + ", ".join(
        "{" + ",".join(str(v) for v in (t or bytes(1))) + "}" for t in labels) + "};")
    roles = ((opt_art_layers or [])[OPT_ART_COUNT + 1:OPT_ART_COUNT + 2] or [None])[0] or [None] * 3
    c.append("const int gPortTeamRoleMask = %d; // the team pick's LEADER / PARTNER labels (telas/TeamRoles), by bit"
             % sum(1 << k for k, t in enumerate(roles) if t))
    c.append("const uint8_t gPortTeamRoles[3][8 * 32] = {" + ", ".join(
        "{" + ",".join(str(v) for v in (t or bytes(1))) + "}" for t in roles) + "};")
    cross = ((opt_art_layers or [])[OPT_ART_COUNT + 2:OPT_ART_COUNT + 3] or [None])[0]
    c.append("const int gPortCrossIconMask = %d; // the battle command cross's letters (telas/BattleCross)" % bool(cross))
    c.append("const uint8_t gPortCrossIcons[12 * 32] = {" + ",".join(str(v) for v in (cross or bytes(1))) + "};")
    words = ((opt_art_layers or [])[OPT_ART_COUNT + 3:OPT_ART_COUNT + 4] or [None])[0]
    c.append("const int gPortChoiceWordMask = %d; // Yes / No of the GBA's choice menus (telas/ChoiceMenu)" % bool(words))
    c.append("const uint8_t gPortChoiceWords[9 * 32] = {" + ",".join(str(v) for v in (words or bytes(1))) + "};")
    entries = []
    for k, (s, r) in enumerate(zip(SCREENS, screens or [None] * len(SCREENS))):
        if not r:
            entries.append("    {0},")
            continue
        c.append(f"static const struct PortUiTile sTiles{k}[] = {{")
        c += [f"    {{0x{(n if n >= 0x06000000 else s['tile_vram'] + n * 32):08X}, {{{', '.join(str(v) for v in b)}}}}},"
              for n, b in sorted(r["tiles"].items())]
        c += ["    {0, {0}}", "};", f"static const struct PortUiCell sCells{k}[] = {{"]
        c += [f"    {{0x{i:08X}, 0x{v:04X}}}," if i >= 0x06000000 else   # an address: the general form
              f"    {{0x{s['map_vram'] + 2 * i:08X}, 0x{(v + s['map_base']) & 0xFFFF:04X}}},"
              for i, v in sorted(r["cells"].items(), key=lambda iv: (iv[0] in s.get("game_cells", ()), iv[0]))]
        # (the first cell tells the port the screen is still up: not one the game itself writes over; with only
        # those, a cell nothing changes, written with its own value, goes first)
        if r["cells"] and all(i in s.get("game_cells", ()) for i in r["cells"]) and "sentinel" in s:
            c.insert(len(c) - len(r["cells"]), "    {0x%08X, 0x%04X}," % sentinel_cell(rom, s))
        c += ["    {0, 0}", "};", f"static const struct PortUiLine sLines{k}[] = {{"]
        for x, y, t, ink, shadow, bg, fi, st, *ext in r["lines"]:
            ext = list(ext) + [0, 0, 0, 0.0, 0, 0][len(ext):]
            c.append(f"    {{{x:.2f}f, {y:.2f}f, {c_str(t)}, {ink}, {shadow}, {bg}, {fi}, {c_style(st)}, "
                     f"{ext[0]}, {ext[1]}, {ext[2]}, {ext[3]:.2f}f, {ext[4]}, {ext[5]}}},")
        c += ["    {0}", "};", f"static const struct PortUiAnchor sAnchors{k}[] = {{"]
        afont = 1 if len(fonts) > 1 else 0   # the message font when there is one: same style as the window's text
        c += [f"    {{0x{t:03X}, {dx:.2f}f, {dy:.2f}f, {cp:.2f}f, {c_str(tx)}, 15, {afont}}}," for t, dx, dy, cp, tx in
              r.get("anchors", [])]
        c += ["    {0, 0, 0, 0, 0, 0, 0}", "};", f"static const struct PortUiIcon sIcons{k}[] = {{"]
        c += [f"    {{{bg}, 0x{t:03X}, {dx}, {dy}, {w}, {h}, {n}}}," for bg, t, dx, dy, w, h, n in r.get("icons", [])]
        c += ["    {0, 0, 0, 0, 0, 0, 0}", "};", f"static const struct PortUiWord sWords{k}[] = {{"]
        c += [f"    {{{bg}, 0x{t:03X}, {c_str(tx)}, {dx:.2f}f, {dy:.2f}f, {fi}, {c_style(st)}}},"
              for bg, t, tx, dx, dy, fi, st in r.get("words", [])]
        c += ["    {0}", "};", f"static const struct PortUiNumber sNumbers{k}[] = {{"]
        c += [f"    {{0x{t:03X}, {fi}, {right:.2f}f, {dy:.2f}f, {c_style(st)}, "
              f"{{{', '.join(f'[{row}] = {d:.2f}f' for row, d in sorted(sh.items())) or '0'}}}, "
              f"{{{', '.join(f'[{col}] = {x:.2f}f' for col, x in sorted(ce.items())) or '0'}}}}},"
              for t, fi, right, dy, st, sh, ce in r.get("numbers", [])]
        c += ["    {0}", "};", f"static const struct PortUiAlt sAlts{k}[] = {{"]
        c += [f"    {{0x{(n if n >= 0x06000000 else s['tile_vram'] + n * 32):08X}, {int(b is None)}, "
              f"{{{', '.join(str(v) for v in (b or bytes(32)))}}}}}," for n, b in r.get("alts", [])]
        gt, gc = r.get("gba", ({}, {}))
        c += ["    {0}", "};", f"static const struct PortUiTile sGbaTiles{k}[] = {{"]
        c += [f"    {{0x{n:08X}, {{{', '.join(str(v) for v in b)}}}}}," for n, b in sorted(gt.items())]
        c += ["    {0, {0}}", "};", f"static const struct PortUiCell sGbaCells{k}[] = {{"]
        c += [f"    {{0x{i:08X}, 0x{v:04X}}}," for i, v in sorted(gc.items())]
        c += ["    {0, 0}", "};", ""]
        entries.append(f"    {{{int(s.get('overlay', 0))}, {s.get('bg', s.get('text_map'))}, 0x{s['bgcnt']:04X}, sTiles{k}, {len(r['tiles'])}, sCells{k}, "
                       f"{len(r['cells'])}, sLines{k}, {len(r['lines'])}, sAnchors{k}, {len(r.get('anchors', []))}, "
                       f"sIcons{k}, {len(r.get('icons', []))}, {', '.join(str(v) for v in r.get('spr', (0, 0, 0)))}, "
                       f"sWords{k}, {len(r.get('words', []))}, sNumbers{k}, {len(r.get('numbers', []))}, "
                       f"{int(bool(s.get('blend')))}, sAlts{k}, {len(r.get('alts', []))}, "
                       f"sGbaTiles{k}, {len(gt)}, sGbaCells{k}, {len(gc)}}},")
    c += ["const struct PortUiScreen gPortUiScreens[] = {", *entries, "};",
          f"const int gPortUiScreenCount = {len(SCREENS) if screens else 0};", ""]
    text = nl.join(c)
    if not path.exists() or path.read_text(encoding="utf-8") != text:
        path.write_text(text, encoding="utf-8")


def icon_size(ic):
    """An icon's (dx, dy, w, h): the face buttons at the user's size (SMALL_ICONS), on the same centre."""
    dx, dy, w, h = ic["dx"], ic["dy"], ic["w"], ic["h"]
    if ic["icon"] in SMALL_ICONS and w > SMALL_ICONS[ic["icon"]]:
        dx, dy, w, h = dx + (w - SMALL_ICONS[ic["icon"]]) / 2, dy + (h - SMALL_ICONS[ic["icon"]]) / 2,             SMALL_ICONS[ic["icon"]], SMALL_ICONS[ic["icon"]]
    return dx, dy, w, h


def icon_right(rom, s, ic):
    """Where an icon's right edge falls on the screen (x): its tile's first cell in the map (as port_text.c finds it)
    plus dx and the width it is drawn at."""
    if "layers" in s:
        off, base = next((o, b) for lb, o, b, _ in s["layers"] if lb == ic["bg"])
    else:
        off, base = s["maps"][ic["bg"]], s.get("map_base", 0)
    m, w = read_map(rom, off)
    for i in range((len(m) - 16) // 2):
        c = int.from_bytes(m[16 + 2 * i:18 + 2 * i], "little") & 0x3FF
        if c and (c + base) & 0x3FF == ic["tile"]:
            dx, _, iw, _ = icon_size(ic)
            return (i % w) * 8 + dx + iw
    raise SystemExit(f"ui_text: {s['name']}: icon tile {ic['tile']:#x} not in BG{ic['bg']}'s map")


HINT_GAP = 3   # px (GBA) between a hint's icon and its dots, on every screen (the user's choice, 07/12)


LEAD_GAP = 2.0   # GBA px between a button and the text it leads


def obj_erase(rom, s, icons):
    """obj_art = (LZ offset, OBJ VRAM address, [(x, y) of each 64x32 piece]); obj_erase = [((x0, y0, x1, y1), colour
    indices, only with the button icons)]: those pixels get the plate's colour (per row and column parity, the most common
    of the plate's colours elsewhere on the row) -> {VRAM address: 32 bytes} of the tiles changed."""
    off, vram, pieces, plate = s["obj_art"]
    t = bytearray(lz_decompress(rom, off))
    def at(x, y):   # piece, tile, byte, shift of pixel (x, y)
        for k, (px, py) in enumerate(pieces):
            if px <= x < px + 64 and py <= y < py + 32:
                n = k * 32 + (y - py) // 8 * 8 + (x - px) // 8
                return n * 32 + (y - py) % 8 * 4 + (x - px) % 8 // 2, 4 * ((x - px) & 1)
        return None
    w = max(px for px, _ in pieces) + 64
    h = max(py for _, py in pieces) + 32
    get = lambda x, y: (t[at(x, y)[0]] >> at(x, y)[1]) & 15
    fill = {}
    for y in range(h):
        for par in (0, 1):
            seen = [get(x, y) for x in range(par, w, 2) if get(x, y) in plate]
            if seen:
                fill[y, par] = max(set(seen), key=seen.count)
    changed = set()
    for (x0, y0, x1, y1), idx, only_icons in s["obj_erase"]:
        if only_icons and not icons:
            continue
        for y in range(y0, y1):
            for x in range(x0, x1):
                if get(x, y) in idx and (y, x & 1) in fill:
                    b, sh = at(x, y)
                    t[b] = t[b] & ~(15 << sh) | fill[y, x & 1] << sh
                    changed.add(b // 32)
    return {vram + n * 32: bytes(t[n * 32:n * 32 + 32]) for n in sorted(changed)}


def build_hd(rom, s, font, texts, cap, msg_cap, icon_names=None, art_dir=None, report=None, faces=None, skip=()):
    if art_dir and "art_layout" in s and (Path(art_dir) / s["folder"] / "bg1.png").exists():
        texts = {**s["art_layout"], **texts}   # the layout that goes with the screen's standard edited art
    """faces: {line "face": (font, index in gPortFonts)} for lines drawn with another font than font (index 0); skip:
    faces left to the game's art (no line, nothing erased).
    -> {tiles: {VRAM address: 32 bytes} to blank, cells: {}, lines: [(x, baseline y, text, ink, outline, bg, font,
    style)], anchors: [(tile, dx, baseline dy, cap, text)]}; style = None or (rim, drop, drop x, drop y, [fill rows])."""
    lines = []
    s = dict(s, lines={k: v for k, v in s["lines"].items() if v.get("face") not in skip})
    key, first, count = s.get("sprite_shift", ("", 0, 0))   # the game's sprite text there, moved by the translation
    spr = (first, count, int(texts.get(key, 0) or 0)) if key else (0, 0, 0)
    # the words and numbers the game writes as tiles, in the labels' face; their tiles blanked
    lab = (faces or {}).get("label", (font, 0))[1]
    s = dict(s, words={k: v for k, v in s.get("words", {}).items() if v.get("face", "label") not in skip})
    words = []
    for name, w in s["words"].items():
        text, dx = texts.get(name, w["text"]), w["dx"]
        wf, wfi = (faces or {}).get(w.get("face", "label"), (font, 0))
        if "center" in w:   # centred on that x from the word's first tile
            dx = w["center"] - text_width(wf, text, w.get("track", 0.0), w.get("space", -1.0),
                                          w.get("size", 0.0) / lf_cap(w, cap)) / 2
        words.append((w["bg"], w["tile"], text, dx, w["dy"], wfi, art_style(w)))
    # the translation's art may move a row of the game's digits (the Spanish save screen's WINS / TOTAL bar 10 px
    # up): "<screen>_digits_row<cell row>_dy = <px>"
    shift = {int(k[len(s["name"]) + 11:-3]): float(v) for k, v in texts.items()
             if k.startswith(s["name"] + "_digits_row") and k.endswith("_dy")}
    nums = [(n["tile"], lab, n["right"], n["dy"], art_style(n), shift, n.get("centers", {}))
            for n in s.get("numbers", [])]
    blank = {0x06000000 + w.get("cb", 0) + t * 32: bytes(32) for w in s.get("words", {}).values()
             if "clear" not in w and "erase" not in w for t in range(w["tile"], w["tile"] + w["cells"])}
    for first, last, fill in s.get("fill", []):   # tiles that only hold the words: one colour (their background)
        blank.update({0x06000000 + t * 32: bytes([fill * 17]) * 32 for t in range(first, last + 1)})
    for w in s["words"].values():   # a word sharing its tiles with other art: only its colours cleared, in its box
        if "clear" not in w:
            continue
        vram = screen_vram(rom, s)
        (x0, y0, x1, y1), only = w["clear"]
        for y in range(y0, y1):
            for x in range(x0, x1):
                a = 0x06000000 + (w["tile"] + y // 8 * w["cols"] + x // 8) * 32
                t = blank.setdefault(a, bytes(vram[a - 0x06000000:a - 0x06000000 + 32]))
                o = (y % 8) * 4 + (x % 8) // 2
                if (t[o] >> 4 * (x & 1) & 15) in only:
                    t = bytearray(t)
                    t[o] &= 0xF0 if x & 1 == 0 else 0x0F
                    blank[a] = bytes(t)
    blank.update({0x06000000 + n.get("cb", 0) + t * 32: bytes(32) for n in s.get("numbers", [])
                  for t in range(n["tile"], n["tile"] + n["count"])})
    if "obj_art" in s:   # a sprite's art with words / a button drawn at the window's resolution: those pixels erased
        blank.update(obj_erase(rom, s, icon_names is not None))
    dots = []   # the art's dots between a hint's icon and its word: erased, drawn with the word
    ends = {}   # each line's right edge (a line that follows another)
    for name, ln in s["lines"].items():
        text = texts.get(ln.get("text_key", name), ln["text"])
        if ln.get("dots"):   # "··· WORD" beside a button drawn as an icon
            text = "··· " + text
        gba_x = 0.0
        if "after" in ln:   # "icon ··· WORD": the dots in the font, HINT_GAP px right of the icon as drawn
            ic = s["icons"][ln["after"]]
            text = "··· " + text
            ln = dict(ln, x=icon_right(rom, s, ic) + HINT_GAP)
            # with the GBA's own icon (--buttons gba): right of that icon's box instead
            gba_x = ic["erase"][2] + HINT_GAP if "erase" in ic else 0.0   # the GBA icon's own box on screen
            dots.append((ln.get("bg", s.get("text_map", 0)), tuple(ln.get("dots_box") or
                         (ic["erase"][2], ln["erase"][1], ln["erase"][0], ln["erase"][3]))))
        if name + "_wide" in texts and "grad" in ln:   # the translation narrows (widens) a styled word that does not fit
            ln = dict(ln, wide=float(texts[name + "_wide"]))
        lf, fi = (faces or {}).get(ln.get("face"), (font, 0))
        w = text_width(lf, text, ln.get("track", 0.0), ln.get("space", -1.0), ln.get("size", 0.0) / (lf_cap(ln, cap)))
        if "wide" in ln and "spr" not in ln:   # drawn narrowed / stretched across: its width on screen
            w *= ln["wide"]
        x = ln["center"] - w / 2 if "center" in ln else ln["right"] - w if "right" in ln else ln["x"]
        if "lead_icon" in ln:   # [button] text, the two centred together; the icon put left of the text
            ic = s["icons"][ln["lead_icon"]]
            _, _, iw, ih = icon_size(ic)
            x = ln["center"] - (iw + LEAD_GAP + w) / 2 + iw + LEAD_GAP
            icons_ = list(s["icons"])
            icons_[ln["lead_icon"]] = dict(ic, dx=x - LEAD_GAP - iw, dy=ln["base"] - ln.get("size", cap) / 2 - ih / 2)
            s = dict(s, icons=icons_)
        if name + "_center" in texts:   # the translation's art moved the box: the word centred in it
            x = float(texts[name + "_center"]) - w / 2
        if name + "_x" in texts:        # ... or put it elsewhere (its left edge)
            x = float(texts[name + "_x"])
        if "follow" in ln and ln["follow"][0] in ends and name + "_x" not in texts:   # right after another line
            x = ends[ln["follow"][0]] + ln["follow"][1]
        x = max(ln.get("x_min", x), min(x, ln["x_end"] - w))   # a longer word may start left of x
        ends[name] = x + w
        if x + w > ln["x_end"]:
            raise SystemExit(f"ui_text: '{text}' ({name}) is {w:.1f} px; {ln['x_end'] - x} fit")
        # capitals centred on the band of the game's letters (rows 0-6 of the line); colour index 15 of the palette,
        # the hints' dark outline from index 1
        pal = 0 if "cell" in ln else ln.get("pal", s.get("pal", (0, 0))[1]) * 16   # "cell": the cell's palette, live
        style = (pal + ln["rim"] if ln["rim"] else 0, pal + ln["drop"] if ln.get("drop") else 0, *ln["drop_at"], [pal + g for g in ln["grad"]],
                 ln.get("track", 0.0), ln.get("space", -1.0), ln.get("size", 0.0)) if "grad" in ln else None
        base = float(texts[name + "_base"]) if name + "_base" in texts else ln["base"] if "base" in ln             else ln["y"] + (7 + cap) / 2   # the translation's art may put the word on another row
        lines.append((x, base, text, pal + ln.get("ink", 15),
                      pal + 1 if ln.get("outline", "pal" not in ln) else 0, ln.get("bg", s.get("text_map", 0)), fi,
                      style, 1 + ln["cell"][1] * 32 + ln["cell"][0] if "cell" in ln else 0,
                      1 + ln["spr"] if "spr" in ln else 0, round(ln.get("wide", 1.0) * 100) if "wide" in ln else 0,
                      gba_x + (x - ln["x"]) if gba_x else 0.0, 1 + ln["after"] if "after" in ln else 0,
                      {"icons": 1, "gba": 2}.get(ln.get("mode"), 0)))
    if "layers" in s:   # the general form
        # (erase_extra first: boxes erased in a set colour, before the lines' own erasing reads the same pixels)
        items = [(bg, box[:5] + (frozenset(box[5]),) + box[6:]) for bg, box in s.get("erase_extra", [])]
        # (a title is on a layer with nothing behind it: transparent under its letters, never the bar's colour, which
        # a tile whose upper rows are all letter would take)
        items += [(ln["bg"], ln["erase"] + ((frozenset(ln["erase_only"]),) if "erase_only" in ln else ()) +
                   ((0,) if ln.get("erase_only") == MENU_ONLY else ()))
                  for ln in s["lines"].values() if "erase" in ln]
        items += [(w["bg"], w["erase"] + ((frozenset(w["erase_only"]),) if "erase_only" in w else ()))
                  for w in s["words"].values() if "erase" in w]   # words erased in place (they share tiles)
        items += [(bg, box + (None, frozenset(range(1, 16)))) for bg, box in dots]   # any palette

        icons = []
        if icon_names is not None:
            for ic in s["icons"]:
                if "erase" in ic:
                    items.append((ic["bg"], ic["erase"]))
                cb = (s.get("bgcnts", DEFAULT_BGCNTS)[ic["bg"]] >> 2 & 3) * 0x4000 if ic["bg"] < 4 else 0   # bg 4: a sprite
                blank.update({0x06000000 + cb + n * 32: bytes(32) for n in ic.get("tiles", [])})   # drawn by the game later
                if ic["icon"] not in icon_names:
                    icon_names.append(ic["icon"])
                dx, dy, w, h = icon_size(ic)
                icons.append((ic["bg"], ic["tile"], dx, dy, w, h, icon_names.index(ic["icon"])))
        cells = {}   # {VRAM address: tilemap value} for the art that took a free tile
        tiles = erase_layers(rom, s, items, art_dir, report, cells)
        bgcnts = s.get("bgcnts", DEFAULT_BGCNTS)
        for bg, (sc, sr), (dc, dr) in s.get("move_cells", []):   # art moved by whole cells (the hint's dots)
            off, base = next((o, b) for lb, o, b, _ in s["layers"] if lb == bg)
            m, w = read_map(rom, off)
            c = int.from_bytes(m[16 + 2 * (sr * w + sc):18 + 2 * (sr * w + sc)], "little")
            sbb = 0x06000000 + (bgcnts[bg] >> 8 & 31) * 0x800
            cells[sbb + 2 * (dr * 32 + dc)] = c & 0xFC00 | ((c & 0x3FF) + base if c & 0x3FF else 0)
            cells[sbb + 2 * (sr * 32 + sc)] = 0
        return {"tiles": {**tiles, **blank}, "cells": cells, "lines": lines, "anchors": [], "icons": icons,
                "spr": spr, "words": words, "numbers": nums}
    rects = [ln["erase"] + ((ln["bg"],) if "bg" in ln else ()) + ((frozenset(ln["erase_only"]),) if "erase_only" in ln
             else ()) for ln in s["lines"].values() if "erase" in ln]
    if "blank" in s:
        tiles = dict(s["blank"])
    elif "maps" not in s:
        tiles = {}
    else:   # the lines without an erase rectangle: their own tiles blanked
        plain = dict(s, lines={k: v for k, v in s["lines"].items() if "erase" not in v})
        tiles = {s["tile_vram"] + n * 32: bytes(32) for n in owned_tiles(rom, plain)}
    icons = []
    if icon_names is not None:
        rects += [ic["erase"] for ic in s.get("icons", []) if "erase" in ic]
        for ic in s.get("icons", []):
            tiles.update({s["tile_vram"] + n * 32: bytes(32) for n in ic.get("tiles", [])})
            if ic["icon"] not in icon_names:
                icon_names.append(ic["icon"])
            dx, dy, w, h = icon_size(ic)
            icons.append((ic["bg"], ic["tile"], dx, dy, w, h, icon_names.index(ic["icon"])))
    rects += [box + (None, bg, frozenset(range(1, 16))) for bg, box in dots]
    if rects:
        tiles.update(erase(rom, s, rects))
    anchors = [(an["tile"], an["dx"], (an["band"][0] + an["band"][1]) / 2 + msg_cap / 2, msg_cap,
                texts.get(name, an["text"])) for name, an in s.get("anchors", {}).items()]
    tiles.update(blank)
    return {"tiles": tiles, "cells": {}, "lines": lines, "anchors": anchors, "icons": icons, "spr": spr,
            "words": words, "numbers": nums}


LARGE_CAP = 6.4   # the dialogue's capitals with the options' text size LARGE (NORMAL: --ui-msg-cap)


def parse_faces(spec):
    """--ui-msg-faces "NAME=TTF[@axes][!px=em,cap];..." -> [(name, TTF spec, (em, cap) or None)]."""
    out = []
    for part in (spec or "").split(";"):
        if part.strip():
            name, _, rest = part.partition("=")
            rest, _, px = rest.partition("!px=")
            out.append((name.strip(), rest.strip(), tuple(int(v) for v in px.split(",")) if px else None))
    return out


def msg_face_fonts(fonts, faces, msg_font, msg_cap, uchars, msg_u):
    """The dialogue's faces the options offer: each its normal, alternate and by-character fonts appended to fonts
    (the one that is msg_font reuses fonts 1, 2 and msg_u) -> [(name, normal, alt, u, pixel, large)], large: the
    scale of the size LARGE. A pixel face is drawn whole pixels: 4 atlas px per font px, the GBA px per font px the
    quarter nearest to the capitals' height."""
    out, items = [], list(enumerate(MSG_CHARS)) + kana_items()
    uitems = [(ord(ch), ch) for ch in uchars]
    for name, spec, px in faces:
        if spec == msg_font and not px:
            out.append((name, 1, 2, msg_u, 0, LARGE_CAP / msg_cap))
            continue
        n0 = len(fonts)
        if px:
            em, capunits = px
            k, kl = (max(1, round(cap * 4 / capunits)) / 4 for cap in (msg_cap, LARGE_CAP))
            f = ImageFont.truetype(spec, em * 4)
            for its, slant, code in ((items, 0.0, 1), (items, ITALIC, 1), (uitems, 0.0, 0)):
                fonts.append(bake_atlas(f, its, slant, mono=True, kana="pixel") + (4 / k, capunits * k, code, 1))
            out.append((name, n0, n0 + 1, n0 + 2, 1, kl / k))
            continue
        mf = hd_font(spec, msg_cap, MSG_BAKE)
        ital = italic_of(spec)
        fonts.append(bake_atlas(mf, items, kana="smooth") + (MSG_BAKE, msg_cap, 1))
        fonts.append((bake_atlas(hd_font(ital, msg_cap, MSG_BAKE), items, kana="smooth") if ital
                      else bake_atlas(mf, items, ITALIC, kana="smooth")) + (MSG_BAKE, msg_cap, 1))
        fonts.append(bake_atlas(hd_font(spec, msg_cap), uitems, kana="smooth") + (BAKE, msg_cap))
        out.append((name, n0, n0 + 1, n0 + 2, 0, LARGE_CAP / msg_cap))
    return out


def generate(out_c, font_spec="original", text_path=None, style="hd", cap=4.0, msg_cap=5.4,
             rom_path=ROOT / "baserom.gba", msg_font=None, icons_dir=None, icons_kenney=None, art_dir=None, label_font=None,
             title_font=None, titles="hd", press_font=None, msg_faces=None, kana_fonts=None):
    """msg_cap = 0: the message window keeps the game's font; msg_font: its TTF (default font_spec);
    label_font: TTF of the lines with "face": "label" (the coloured skill labels; default font_spec);
    title_font: TTF of the titles ("face": "title", slanted TITLE_SLANT; default font_spec); titles = "art": the
    titles stay the game's art (or the translation's edited art) instead."""
    if font_spec == "original":
        write_c(out_c, "original", None)
        return []
    rom = Path(rom_path).read_bytes()
    texts = read_texts(text_path)
    KANA_FONTS.update(kana_fonts or {})
    label = Path(font_spec.split("@")[0]).name + " " + font_spec.partition("@")[2] + " " + style
    if style == "hd":
        font = hd_font(font_spec, cap)
        icon_names = [] if icons_dir else None
        report = []
        # the lines' other faces, after the line font and the two message fonts: name -> (font, cap, slant)
        extra = {}
        if label_font:
            extra["label"] = (hd_font(label_font, LABEL_CAP), LABEL_CAP, 0.0)
        # PRESS START (title screen): its own blocky face (default the labels')
        extra["press"] = (hd_font(press_font or label_font or font_spec, PRESS_CAP), PRESS_CAP, 0.0)
        if titles == "hd":
            extra["title"] = (hd_font(title_font or font_spec, TITLE_CAP), TITLE_CAP, TITLE_SLANT)
        if msg_cap:   # the message font by character (its own atlas is by the game's codes): words as the dialogue
            extra["msg"] = (hd_font(msg_font or font_spec, msg_cap), msg_cap, 0.0)
            # the menus' entries: the dialogue's font at SemiBold (its weight axis at 600, the same width)
            path, _, axes = (msg_font or font_spec).partition("@")
            extra["menu"] = (hd_font(path + "@600" + ("," + axes.split(",")[1] if "," in axes else "") if axes
                                     else msg_font or font_spec, msg_cap), msg_cap, 0.0)   # a static font: as it is
        first = 1 + (2 if msg_cap else 0)
        faces = {k: (v[0], first + n) for n, (k, v) in enumerate(extra.items())}
        screens = [build_hd(rom, s, font, texts, cap, msg_cap or 6.0, icon_names, art_dir, report, faces,
                            () if titles == "hd" else ("title",)) for s in SCREENS]
        if icon_names is not None:   # the GBA-icon mode (--buttons gba): the screens again without the icons erased
            plain = [build_hd(rom, s_, font, texts, cap, msg_cap or 6.0, None, art_dir, None, faces,
                              () if titles == "hd" else ("title",)) for s_ in SCREENS]
            for s_, r, n in zip(SCREENS, screens, plain):
                r["alts"] = [(a, None if a not in n["tiles"] else n["tiles"][a]) for a, px in sorted(r["tiles"].items())
                             if a not in n["tiles"] or n["tiles"][a] != px]
        for s_, r in zip(SCREENS, screens):   # the GBA mode's art (the translation's GBA version)
            r["gba"] = gba_art(rom, s_, art_dir, report, texts.get("gba_art") == "telas",
                               texts.get("gba_art_skip", "").split())   # (telas that are the HD mode's art)
        for ln in report:
            print("ui art:", ln)
        chars = sorted(set("".join(ln[2] for r in screens for ln in r["lines"] if ln[6] == 0)
                           + "".join(a[4] for r in screens for a in r["anchors"])))
        fonts = [bake_atlas(font, [(ord(ch), ch) for ch in chars], kana="smooth") + (BAKE, cap)]
        if msg_cap:
            msg_font = msg_font or font_spec
            mfont = hd_font(msg_font, msg_cap, MSG_BAKE)
            items = list(enumerate(MSG_CHARS)) + kana_items()   # the kana page: 0x100 + its code
            fonts.append(bake_atlas(mfont, items, kana="smooth") + (MSG_BAKE, msg_cap, 1))
            ital = italic_of(msg_font)
            if ital:   # the alternate font: the family's italic, or the regular one slanted
                fonts.append(bake_atlas(hd_font(ital, msg_cap, MSG_BAKE), items, kana="smooth") + (MSG_BAKE, msg_cap, 1))
            else:
                fonts.append(bake_atlas(mfont, items, ITALIC, kana="smooth") + (MSG_BAKE, msg_cap, 1))
        opt = {k: texts.get(k, v) for k, v in OPT_TEXT.items()}
        opt_chars = ("".join(opt.values()).replace("|", "") + ASCII + "".join(n for n, _, _ in parse_faces(msg_faces))
                     + "".join(UI_LANG_SHOWN.values()))   # every language's name, in every language's fonts
        uchars = ""
        for k, (f, fcap, slant) in extra.items():
            fchars = sorted(set("".join(ln[2] for r in screens for ln in r["lines"] if ln[6] == faces[k][1])
                                + (opt_chars if k in ("title", "menu", "msg", "label") else "")
                                + "".join(w[2] for r in screens for w in r.get("words", []) if w[5] == faces[k][1])
                                + ("0123456789-x" if k == "label" else "")))
            fonts.append(bake_atlas(f, [(ord(ch), ch) for ch in fchars], slant,
                                    kana={"title": "title", "label": "pixel", "press": "pixel"}.get(k, "smooth"))
                         + (BAKE, fcap))
            if k == "msg":
                uchars = fchars
        face_tbl = msg_face_fonts(fonts, parse_faces(msg_faces), msg_font, msg_cap, uchars,
                                  faces["msg"][1] if "msg" in faces else -1) if msg_cap else []
        if icon_names is not None:   # the options' descriptions: {ZR} {ZL} (fast forward) and the face buttons
            icon_names += [n for n in OPT_INLINE_ICONS if n not in icon_names]
        write_c(out_c, label, screens, fonts, bake_icons(icons_dir, icon_names, icons_kenney) if icons_dir else None,
                faces["label"][1] if "label" in faces else -1, opt,
                tuple(faces[k][1] if k in faces else -1 for k in ("title", "menu", "msg")), icon_names or (),
                rom, opt_art(rom, art_dir, report), face_tbl)
        for ln in report[len(report) - sum(1 for r in report if r.startswith("OptionsScreen/")):]:
            print("ui art:", ln)
    else:
        face = Face(font_spec, 7, style)
        screens = []
        for s in SCREENS:
            if "maps" not in s:
                screens.append(None)
                continue
            tiles, cells = build(rom, s, face, texts)
            screens.append({"tiles": tiles, "cells": cells, "lines": []})
        write_c(out_c, label, screens)
    return [s["name"] for s in SCREENS] + (["messages"] if style == "hd" and msg_cap else [])


def render(rom, s, tiles, cells):
    """The text BG over the ones under it, rows 16-20, with the screen's palette."""
    base = bytearray(lz_decompress(rom, s["tiles"]))
    for n, b in tiles.items():
        base[len(base):] = bytes(max(0, (n + 1) * 32 - len(base)))
        base[n * 32:n * 32 + 32] = b
    at = s["pal"][0]
    pal = [int.from_bytes(rom[at + 2 * i:at + 2 * i + 2], "little") for i in range(224)]
    im = Image.new("RGB", (160, 40), (40, 0, 40))
    p = im.load()
    for k in s["under"] + [s["text_map"]]:
        m, w = read_map(rom, s["maps"][k])
        for i, v in (cells.items() if k == s["text_map"] else ()):
            m[16 + 2 * i:18 + 2 * i] = v.to_bytes(2, "little")
        for y in range(128, 168):
            for x in range(160):
                c = int.from_bytes(m[16 + 2 * ((y // 8) * w + x // 8):18 + 2 * ((y // 8) * w + x // 8)], "little")
                xx, yy = (7 - x % 8 if c & 0x400 else x % 8), (7 - y % 8 if c & 0x800 else y % 8)
                n = c & 0x3FF
                if n * 32 < len(base):
                    v = base[n * 32 + yy * 4 + xx // 2] >> (4 * (xx & 1)) & 15
                    if v:
                        col = pal[(c >> 12) * 16 + v]
                        p[x, y - 128] = ((col & 31) * 255 // 31, (col >> 5 & 31) * 255 // 31,
                                         (col >> 10 & 31) * 255 // 31)
    return im


def main():
    ap = argparse.ArgumentParser(description=__doc__.split(chr(10))[0])
    ap.add_argument("--rom", default=str(ROOT / "baserom.gba"))
    ap.add_argument("--font", required=True)
    ap.add_argument("--text")
    ap.add_argument("--style", default="sharp", choices=list(STYLES))
    ap.add_argument("--preview", required=True)
    a = ap.parse_args()
    rom = Path(a.rom).read_bytes()
    face = Face(a.font, 7, a.style)
    shots = []
    for s in SCREENS:
        shots += [render(rom, s, {}, {}), render(rom, s, *build(rom, s, face, read_texts(a.text)))]
    out = Image.new("RGB", (160, sum(i.height + 2 for i in shots)), (255, 255, 255))
    for k, i in enumerate(shots):
        out.paste(i, (0, k * 42))
    out.resize((800, out.height * 5), Image.NEAREST).save(a.preview)
    print(f"preview: {a.preview}")


if __name__ == "__main__":
    main()


# ---- every language in one build (tools/native/build.py): ui_text_<tag>.c each, ui_text.c chooses (port_text.h)
UI_LANG_NAMES = ("Fonts", "FontCount", "FontLabel", "FontTitle", "FontMenu", "FontMsgU", "MsgFaces", "MsgFaceCount",
                 "MsgUnicode", "IconAtlas",
                 "IconAtlasW", "IconAtlasH", "IconCount", "IconSetCount", "Icons", "IconInk", "IconNames", "OptText",
                 "OptArt", "FieldLabelMask", "FieldLabels", "TeamRoleMask", "TeamRoles", "CrossIconMask",
                 "CrossIcons", "ChoiceWordMask", "ChoiceWords", "UiScreens",
                 "UiScreenCount")
UI_LANG_SCALAR = {"FontCount", "FontLabel", "FontTitle", "FontMenu", "FontMsgU", "MsgFaceCount", "IconAtlasW", "IconAtlasH",
                  "IconCount", "IconSetCount", "FieldLabelMask", "TeamRoleMask", "CrossIconMask", "ChoiceWordMask",
                  "UiScreenCount"}
UI_LANG_SHOWN = {"en-US": "ENGLISH", "es": "ESPAÑOL", "ja": "にほんご", "pt-BR": "PORTUGUÊS"}   # each in its own words


def lang_tag(code):
    return re.sub(r"[^A-Za-z0-9]", "", code)


def as_language(path, code):
    """A generated ui_text.c as one language's: its names with _<tag>, PORT_UI_LANG_FILE, and its PortUiLang."""
    tag = lang_tag(code)
    src = Path(path).read_text(encoding="utf-8")
    src = re.sub(r"\bgPort(" + "|".join(UI_LANG_NAMES) + r")\b", lambda m: f"gPort{m.group(1)}_{tag}", src)
    src = src.replace('#include "port_text.h"', '#define PORT_UI_LANG_FILE\n#include "port_text.h"', 1)
    fields = ", ".join(f"&gPort{n}_{tag}" if n in UI_LANG_SCALAR else f"gPort{n}_{tag}" for n in UI_LANG_NAMES)
    src += (f"\nconst struct PortUiLang gPortUiLang_{tag} = {{{c_str(code)}, "
            f"{c_str(UI_LANG_SHOWN.get(code, code.upper()))}, {fields}}};\n")
    Path(path).write_text(src, encoding="utf-8")


def write_languages(path, codes, first):
    tags = [lang_tag(c) for c in codes]
    k = codes.index(first) if first in codes else 0
    c = ["// Generated by tools/native/ui_text.py: the languages in this build (ui_text_<lang>.c); do not edit.",
         '#include "port_text.h"', ""]
    c += [f"extern const struct PortUiLang gPortUiLang_{t};" for t in tags]
    c += ["const struct PortUiLang *const gPortUiLangs[] = {" + ", ".join(f"&gPortUiLang_{t}" for t in tags) + "};",
          f"const int gPortUiLangCount = {len(tags)}, gPortUiLangDefault = {k};",
          f"const struct PortUiLang *gPortUi = &gPortUiLang_{tags[k]};", ""]
    Path(path).write_text("\n".join(c), encoding="utf-8")
