"""The name entry's letter grid is drawn in the dialogue's face, as the rest of the screen's text (src/menu/name_entry.c,
platform/pc/port_text.c draw_name_grid).

Usage: py -3.12 tools/native/tests/test_name_grid_hd.py <tree>   (wide_test/t.sav and kboot.txt next to it).
--name-entry 0@3400 opens the player's name entry from the field. At frame AT (faded in):
- HD text (the default): the grid's BG1 cells (rows 8-16 of screen block 0x1F) are blank in a --dump, and the
  --shot-hd shows the art's dark blue ink in each letter's cell (A, the first one, and Z, the row's last);
- --original-ui: the cells hold the Spain grid's tiles again (the art's letters), not blank.
Select switches the page: the small letters' page is drawn the same way (its a), and so are the kana pages (あ, ア)
when the build has the kana fonts (--ui-kana-*)."""
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

from PIL import Image

AT = 3500
SCALE = 4
GRID = 0xF800 + 8 * 64     # BG1 screen block 0x1F, row 8
CELLS = (0, 25)            # the first row's A and Z: art x 16 + 8 * column, ink rows 68-75


def run(exe, tmp, tag, extra, keys):
    (tmp / f"k_{tag}.txt").write_text("\n".join(keys) + "\n")
    dump, shot = tmp / f"{tag}.dmp", tmp / f"{tag}.bmp"
    (tmp / f"o_{tag}.ini").write_text("hd_text = 1\n")   # the HD text (the default is the game's own)
    r = subprocess.run([str(exe), "--hidden", "--mute", "--save", str(tmp / "t.sav"), "--mods", str(tmp / "no_mods"),
                        "--options", str(tmp / f"o_{tag}.ini"),
                        "--keys", str(tmp / f"k_{tag}.txt"), "--frames", str(AT), "--scale", str(SCALE),
                        "--name-entry", "0@3400", "--buttons", "switch", "--dump", str(dump), "--shot-hd", str(shot)]
                       + extra, cwd=exe.parent, capture_output=True, text=True, timeout=600)
    if r.returncode or not dump.exists() or not shot.exists():
        raise RuntimeError(f"{tag}: exit {r.returncode}\n{r.stderr[-400:]}")
    b = dump.read_bytes()
    vram = b[b.index(b"\n", 8) + 1:][0x800:0x800 + 0x18000]
    cells = [int.from_bytes(vram[GRID + 2 * i:GRID + 2 * i + 2], "little") for i in range(9 * 32)]
    return cells, Image.open(shot).convert("RGB")


def ink(im, col, row=0):
    """Pixels of the art's dark blue (BG palette 2, 14: about 0, 16, 106) in the letter's cell of the HD shot."""
    w, h = im.size
    ox, oy = (w - 240 * SCALE) // 2, (h - 160 * SCALE) // 2
    x0, y0 = ox + (16 + 8 * col) * SCALE, oy + (66 + 24 * row) * SCALE
    n = 0
    for y in range(y0, y0 + 11 * SCALE):
        for x in range(x0, x0 + 8 * SCALE):
            r, g, bl = im.getpixel((x, y))
            n += r < 40 and g < 60 and 70 < bl < 140
    return n


def main(tree):
    tree = Path(tree).resolve()
    exe = tree / "build_native/medabots.exe"
    tmp = Path(tempfile.mkdtemp(prefix="mb_ng_"))
    try:
        boot = []
        for line in (tree.parent / "wide_test/kboot.txt").read_text().split("\n"):
            w = line.split()
            if len(w) == 2 and w[0].isdigit() and int(w[0]) < 3400:
                boot.append(f"{w[0]} {w[1]}")
        shutil.copy(tree.parent / "wide_test/t.sav", tmp / "t.sav")
        (tmp / "no_mods").mkdir()
        hd, im = run(exe, tmp, "hd", [], boot)
        orig, _ = run(exe, tmp, "orig", ["--original-ui"], boot)
        sel = lambda n: [f"{AT - 80 + 14 * i + d} {k}" for i in range(n) for d, k in ((0, 4), (6, 0))]   # n Selects
        small, im2 = run(exe, tmp, "small", [], boot + sel(1))   # the other page
        kana = [run(exe, tmp, f"kana{n}", [], boot + sel(n)) for n in (2, 3)]   # hiragana, katakana
        if not any(orig):
            return "--original-ui: the grid's cells are blank (the art's letters should be there)"
        if any(hd):
            return f"HD text: {sum(1 for c in hd if c)} grid cells still hold the art's tiles"
        for col in CELLS:
            if ink(im, col) < 4 * SCALE:
                return f"HD text: no dark blue letter in column {col}'s cell ({ink(im, col)} px)"
        if ink(im2, 0) < 4 * SCALE or any(small):
            return f"the small letters' page: {ink(im2, 0)} px of ink in a's cell, {sum(1 for c in small if c)} art cells"
        for name, (cells, kim) in zip(("hiragana", "katakana"), kana):
            if ink(kim, 0) < 4 * SCALE or any(cells):
                return f"the {name} page: {ink(kim, 0)} px of ink in its first cell, {sum(1 for c in cells if c)} art cells"
        print(f"the name grid in the dialogue's face (ink px A {ink(im, 0)}, Z {ink(im, 25)}, a {ink(im2, 0)}, "
              f"hiragana a {ink(kana[0][1], 0)}, katakana a {ink(kana[1][1], 0)}); "
              f"--original-ui keeps the art ({sum(1 for c in orig if c)} cells)")
        return None
    finally:
        if os.environ.get("NG_KEEP"):
            for f in tmp.glob("*.bmp"):
                Image.open(f).save(Path(os.environ["NG_KEEP"]) / (f.stem + ".png"))
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    err = main(sys.argv[1] if len(sys.argv) > 1 else "../Medabots/build/scratch/native_mods")
    if err:
        print("FAIL:", err)
        sys.exit(1)
