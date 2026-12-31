"""The name entry's letter grid for every language (src/menu/name_entry.c, PORTABLE): the Spain ROM's two pages
(capitals, small letters with the accents) and, with the Japanese translation's fonts, two kana pages (hiragana,
katakana) in the same frame. The box at the end of row 2 shows the next page: ABC -> abc -> かな -> カナ -> ABC.
The unified text: docs/superpowers/specs/2026-12-15-texto-unificado-es-jp.md.

From the Spanish translation's telas (translation/es/ui_referencia/telas/NameEntry: bg1_maiusculas.png,
bg1_minusculas.png, bg2.png, extracted from the Spain ROM): BG1's rows 8-16 of each page, and the cells of BG2 that
differ from the USA layer there (the box), each pixel back to an index of the USA palette (gNameEntryBgPalettes).
The kana pages are drawn here from the Medarot 2 Core's dialogue font (translation/ja/kana/font_glyphs.bin), each
letter on the Spain letters' cell and baseline, in their colours; the digits are the Spain page's.

-> build_native/name_grid.c: the box's tiles (loaded once at BG char base 1 + 0x4520, after gMedalIconTiles), each
page's own tiles (loaded after them when the page is shown: the four do not fit together), the pages' cells, the
box's cells, the kana pages' letters and the ゛ / ゜ keys' pairs. Without the Spain telas there are no pages and the
game keeps the USA grid; without the kana fonts there are two pages."""
import sys
import unicodedata
from pathlib import Path

from PIL import Image

PAL = 0x793428        # gNameEntryBgPalettes (baserom.gba)
BG1_MAP = 0x794E6C    # gNameEntryBg1Tilemap
BG2_MAP = 0x79514C    # gNameEntryBg2Tilemap
FIRST_TILE = 0x229    # VRAM 0x8520: after the screen's tiles and gMedalIconTiles (char base 1)
LAST_TILE = 0x320     # 0xA400 on: ui_text.py's name_entry "free" (the GBA mode's art)
ROW0, ROWS = 8, 9     # BG1 rows of the grid
DAKU, HANDAKU = 0x200, 0x201   # the ゛ / ゜ keys in gNameGridKana

# The kana pages, row by row (26, 26, 22 cells; the 22nd cell of row 2 is followed by the box): the gojūon order,
# the small letters, ゛ / ゜ (they voice the last letter), the J font's marks and the digits (Latin page).
KANA_PAGES = {
    "hiragana": ["あいうえおかきくけこさしすせそたちつてとなにぬねのは",
                 "ひふへほまみむめもやゆよらりるれろわをんぁぃぅぇぉっ",
                 "ゃゅょ゛゜ー・～！？「」0123456789"],
    "katakana": ["アイウエオカキクケコサシスセソタチツテトナニヌネノハ",
                 "ヒフヘホマミムメモヤユヨラリルレロワヲンァィゥェォッ",
                 "ャュョ゛゜ー・～！？「」0123456789"],
}
LABELS = {"abc": "かな", "hiragana": "カナ"}   # the box's word on a page (the next page); ABC / katakana: Spain's
PANEL, INK = (0, 208, 216), (0, 0, 96)        # the grid's cyan and the Spain letters' darkest blue


def find_art(dirs):
    """The first language folder (telas) with the Spain pages."""
    for d in dirs:
        if d and (Path(d) / "NameEntry" / "bg1_minusculas.png").exists():
            return Path(d) / "NameEntry"
    return None


def _codec(medabots):
    sys.path.insert(0, str(Path(medabots) / "tools"))
    import text_codec
    return text_codec


def _glyph(glyphs, code):
    """A dialogue-font letter (8 x 16, 4bpp, index 1 = paper, 2-15 = ink) as rows of intensities 0-14."""
    t = glyphs[code * 64:code * 64 + 64]
    return [[max(0, (t[(y // 8) * 32 + (y % 8) * 4 + x // 2] >> 4 * (x & 1) & 15) - 1) for x in range(8)]
            for y in range(16)]


def _mark(rows):
    """A key the font has no letter for, drawn as the font draws: rows 4 on of an 8 x 16 cell."""
    g = [[0] * 8 for _ in range(16)]
    for y, row in enumerate(rows):
        for x, ch in enumerate(row):
            g[4 + y][x] = 14 if ch == "#" else 0
    return g


MARKS = {DAKU: _mark(["....#.#.", "....#.#.", ".....#.#"]),
         HANDAKU: _mark([".....##.", "....#..#", "....#..#", ".....##."])}


def _put(im, x0, y0, g):
    for y in range(16):
        for x in range(8):
            k = g[y][x]
            if k:
                w = k / 14
                im.putpixel((x0 + x, y0 + y), tuple(round(a * (1 - w) + b * w) for a, b in zip(PANEL, INK)) + (255,))


def _copy(dst, src, x0, y0, x1, y1, w, h):
    dst.paste(src.crop((x0, y0, x0 + w, y0 + h)), (x1, y1))


def kana_layout(codec):
    """The kana pages' cells: 0x100 | code on the kana page, a Latin code, DAKU / HANDAKU."""
    pages = []
    for rows in KANA_PAGES.values():
        page = []
        for row in rows:
            cells = []
            for ch in row:
                if ch == "゛":
                    cells.append(DAKU)
                elif ch == "゜":
                    cells.append(HANDAKU)
                elif ch in codec.LATIN:
                    cells.append(codec.LATIN[ch])
                else:
                    cells.append(0x100 | codec.KANA_ENC[ch])
            page.append(cells + [0] * (26 - len(cells)))
        pages.append(page)
    return pages


def voice_pairs(codec):
    """゛ and ゜: a kana code -> its pair (both ways), 0 when it has none."""
    maps = []
    for mark in ("゙", "゚"):
        m = [0] * 256
        for ch, code in codec.KANA_ENC.items():
            v = unicodedata.normalize("NFC", ch + mark)
            if len(v) == 1 and v in codec.KANA_ENC:
                m[code], m[codec.KANA_ENC[v]] = codec.KANA_ENC[v], code
        maps.append(m)
    return maps


def generate(rom, art, out, kana=None, medabots=None, preview=None):
    from ui_text import read_map
    pal = [int.from_bytes(rom[PAL + 2 * i:PAL + 2 * i + 2], "little") for i in range(256)]
    rgb = [((c & 31) * 255 // 31, (c >> 5 & 31) * 255 // 31, (c >> 10 & 31) * 255 // 31) for c in pal]
    worst = [0]

    def cell(im, cx, cy, rows, tiles, index, first):
        px = [im[cx * 8 + x, cy * 8 + y] for y in range(8) for x in range(8)]
        if all(p[3] < 128 for p in px):
            return 0

        def fit(p):
            idx, err = [], 0
            for r, g, b, a in px:
                if a < 128:
                    idx.append(0)
                    continue
                d = [(rgb[p * 16 + k][0] - r) ** 2 + (rgb[p * 16 + k][1] - g) ** 2 + (rgb[p * 16 + k][2] - b) ** 2
                     for k in range(1, 16)]
                idx.append(1 + d.index(min(d)))
                err = max(err, min(d))
            return err, idx
        (err, idx), p = min(((fit(p), p) for p in rows), key=lambda f: f[0][0])
        worst[0] = max(worst[0], err)
        t = bytearray(32)
        for i, v in enumerate(idx):
            t[i // 2] |= v << 4 * (i & 1)
        t = bytes(t)
        if t not in index:
            index[t] = first + len(tiles)
            tiles.append(t)
        return index[t] | p << 12

    common, cindex = [], {bytes(32): None}
    box, images, pages, page_tiles = [], [], [], []
    kana_cells, pairs = None, None
    if art:
        es = [Image.open(art / n).convert("RGBA") for n in ("bg1_maiusculas.png", "bg1_minusculas.png")]
        images = [es[0], es[1].copy()]
        if kana and medabots:
            codec = _codec(medabots)
            glyphs = (Path(kana) / "font_glyphs.bin").read_bytes()
            kana_cells, pairs = kana_layout(codec), voice_pairs(codec)

            def label(im, word):    # the box's word: two letters on BG1 cells 25-26 of row 14
                for y in range(112, 128):
                    for x in range(200, 216):
                        im.putpixel((x, y), (0, 0, 0, 0))
                for i, ch in enumerate(word):
                    _put(im, 200 + 8 * i, 112, _glyph(glyphs, codec.KANA_ENC[ch]))

            label(images[1], LABELS["abc"])
            for name, cells in zip(KANA_PAGES, kana_cells):
                im = Image.new("RGBA", es[0].size, (0, 0, 0, 0))
                for r, row in enumerate(cells):
                    for c, v in enumerate(row):
                        x0, y0 = 16 + 8 * c, 64 + 24 * r
                        if v in MARKS:
                            _put(im, x0, y0, MARKS[v])
                        elif v & 0x100:
                            _put(im, x0, y0, _glyph(glyphs, v & 0xFF))
                        elif v:   # a digit: the Spain page's
                            d = codec.LATIN_DEC[v]
                            _copy(im, es[0], 16 + 8 * "0123456789".index(d), 112, x0, y0, 8, 16)
                if name in LABELS:
                    label(im, LABELS[name])
                else:
                    _copy(im, es[1], 200, 112, 200, 112, 16, 16)
                images.append(im)
        usa = next((p for p in (art.parents[3] / l / "ui_referencia/_original/telas/NameEntry/bg2.png"
                                for l in ("en-US", "pt-BR")) if p.exists()), None)
        if usa:
            m2, w2 = read_map(rom, BG2_MAP)
            im = Image.open(art / "bg2.png").convert("RGBA").load()
            om = Image.open(usa).convert("RGBA").load()
            for r in range(ROW0, ROW0 + ROWS):
                for c in range(32):
                    if all(im[c * 8 + x, r * 8 + y] == om[c * 8 + x, r * 8 + y] for y in range(8) for x in range(8)):
                        continue
                    p = int.from_bytes(m2[16 + 2 * (r * w2 + c):18 + 2 * (r * w2 + c)], "little") >> 12
                    box.append((r * 32 + c, cell(im, c, r, [p], common, cindex, FIRST_TILE)))
        if preview:   # the pages over the Spain screen, to look at (a folder)
            back = Image.open(art / "_composta_minusculas.png").convert("RGBA")
            for i, im in enumerate(images):
                shot = back.copy()
                shot.paste(PANEL + (255,), (16, 64, 196, 136))   # (the box keeps the screen's)
                shot.paste(PANEL + (255,), (196, 64, 232, 104))
                shot.alpha_composite(im.crop((0, 0, 240, 160)))
                shot.save(Path(preview) / f"page{i}.png")
        m1, w1 = read_map(rom, BG1_MAP)
        bg1_pals = sorted({int.from_bytes(m1[16 + 2 * i:18 + 2 * i], "little") >> 12
                           for i in range((len(m1) - 16) // 2)})
        for im in images:
            tiles, index = [], {bytes(32): None}
            px = im.load()
            pages.append([cell(px, c, r, [2] + [p for p in bg1_pals if p != 2], tiles, index,
                               FIRST_TILE + len(common)) for r in range(ROW0, ROW0 + ROWS) for c in range(32)])
            if FIRST_TILE + len(common) + len(tiles) > LAST_TILE:
                raise SystemExit(f"name_grid: page {len(pages)}: {len(tiles)} tiles do not fit")
            page_tiles.append(tiles)
    n = len(pages)

    def arr(data):
        return ", ".join(str(b) for b in data) or "0"
    lines = ["// generated by tools/native/name_grid.py: the name entry's grid (src/menu/name_entry.c)",
             "#include <stdint.h>", '#include "ptr32.h"', "",
             f"const int gNameGridPages = {n};",
             f"const int gNameGridTileCount = {len(common)};",
             f"const uint8_t gNameGridTiles[] = {{{arr(b for t in common for b in t)}}};"]
    for i in range(4):
        tl = page_tiles[i] if i < n else []
        lines.append(f"static const uint8_t sPage{i}[] = {{{arr(b for t in tl for b in t)}}};")
    lines += ["const uint8_t *PTR32 const gNameGridPageTiles[4] = {sPage0, sPage1, sPage2, sPage3};",
              "const int gNameGridPageTileCount[4] = {%s};" % ", ".join(
                  str(len(page_tiles[i]) if i < n else 0) for i in range(4)),
              "const uint16_t gNameGridBg1[4][%d] = {%s};" % (ROWS * 32, ", ".join(
                  "{" + arr(pages[i] if i < n else []) + "}" for i in range(4))),
              f"const int gNameGridBg2Count = {len(box)};",
              "const uint16_t gNameGridBg2[][2] = {" + (", ".join(f"{{{i}, {v}}}" for i, v in box) or "{0, 0}") + "};",
              "const uint16_t gNameGridKana[2][3][26] = {%s};" % ", ".join(
                  "{" + ", ".join("{" + arr(row) + "}" for row in pg) + "}" for pg in (kana_cells or [[[0]] * 3] * 2)),
              "const uint8_t gNameGridVoice[2][256] = {%s};" % ", ".join(
                  "{" + arr(m) + "}" for m in (pairs or [[0], [0]])),
              ""]
    out.write_text("\n".join(lines), encoding="utf-8")
    return sum(map(len, page_tiles)) + len(common), len(box), worst[0], n
