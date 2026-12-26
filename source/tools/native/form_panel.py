"""The armour panel of a Medabot in its Medachange form (src/battle/effect_sprites.c, PORTABLE): one bar, the form's
whole HP, and the icon's bigger frame, as the translation's art has it (ui_referencia/telas/BattleAttack/
bg1_medachange.png: BG1 of the right side's panel, 256x256 RGBA, like the bg1.png extraction next to it).

The art puts the bar and the numbers 4 px lower and 1 px left of the game's: the game draws the panel with BG1
moved by NUDGE (gArmorPanelNudge) and the numbers one cell left. So the art's static cells are cut here with that
move undone (map pixel = screen pixel + (1, -4)), leaving out what the game draws itself: the bar's fill (row 1,
cells 3..10 of the panel) and the numbers' row (row 2, cells 3..9: digits and the slash). The art's own digits are
erased first, so no piece of them stays in a cell next to the game's.
-> build_native/form_panel.c: gPortFormPanelTiles (the different cells, 64 pixels each: RGB555, bit 15 = opaque) and
gPortFormPanelCells {dx, dy, tile}, dx from the panel's icon column (x 16 on the right side, 2 on the left); the
game matches each pixel to its loaded palette.
Without the art the count is 0 and the form keeps the four bars."""
from pathlib import Path

from PIL import Image

NUDGE = (1, -4)           # BG1 scroll added while the form's panel shows (layer 1 px left, 4 px down)
ICON_X = 16               # the right side's icon column (armor_panel_draw_icons)
COLS = range(14, 30)      # map columns looked at
ROWS = range(0, 4)        # map rows: the first bar's frame and the icon
DIGITS = (159, 20, 212, 28)   # screen rect of the art's own numbers (x0, y0, x1, y1), erased
MAX_TILES = 16            # they go on the part icons' tiles (0x340..0x34F)


def find_art(dirs):
    for d in dirs:
        if d and (Path(d) / "BattleAttack" / "bg1_medachange.png").exists():
            return Path(d) / "BattleAttack" / "bg1_medachange.png"
    return None


def dynamic(dx, dy):
    """Cells the game draws: the bar's fill and the numbers' row (digits, slash)."""
    return (dy == 1 and 3 <= dx <= 10) or (dy == 2 and 3 <= dx <= 9)


def cells(png):
    im = Image.open(png).convert("RGBA")
    px = im.load()
    x0, y0, x1, y1 = DIGITS
    for y in range(y0, y1):
        for x in range(x0, x1):
            px[x, y] = (0, 0, 0, 0)
    out = []
    for ty in ROWS:
        for tx in COLS:
            dx, dy = tx - ICON_X, ty
            if dynamic(dx, dy):
                continue
            pix = []
            for y in range(8):
                for x in range(8):
                    sx, sy = tx * 8 + x - NUDGE[0], ty * 8 + y - NUDGE[1]
                    r, g, b, a = px[sx, sy] if 0 <= sx < 256 and 0 <= sy < 256 else (0, 0, 0, 0)
                    pix.append(0x8000 | (r >> 3) | (g >> 3) << 5 | (b >> 3) << 10 if a >= 128 else 0)
            if any(pix):
                out.append((dx, dy, pix))
    return out


def generate(png, out):
    found = cells(png) if png else []
    tiles, index, placed = [], {}, []
    for dx, dy, pix in found:
        key = tuple(pix)
        if key not in index:
            index[key] = len(tiles)
            tiles.append(pix)
        placed.append((dx, dy, index[key]))
    if len(tiles) > MAX_TILES:
        raise SystemExit(f"form_panel: {len(tiles)} different cells in {png}, room for {MAX_TILES}")
    lines = ["// tools/native/form_panel.py: the Medachange form's armour panel (bg1_medachange.png)", "#include <stdint.h>",
             f"const int gPortFormPanelTileCount = {len(tiles)}, gPortFormPanelCellCount = {len(placed)};",
             f"const int gPortFormPanelNudge[2] = {{{NUDGE[0]}, {NUDGE[1]}}};",
             "const uint16_t gPortFormPanelTiles[][64] = {"]
    lines += [f"    {{{', '.join(f'0x{q:04X}' for q in pix)}}}," for pix in tiles] or ["    {0},"]
    lines += ["};", "const int8_t gPortFormPanelCells[][3] = { // dx, dy, tile"]
    lines += [f"    {{{dx}, {dy}, {t}}}," for dx, dy, t in placed] or ["    {0, 0, 0},"]
    lines += ["};", ""]
    Path(out).write_text("\n".join(lines), encoding="utf-8")
    return len(tiles), len(placed)


if __name__ == "__main__":
    import sys
    print(generate(sys.argv[1], sys.argv[2]))
