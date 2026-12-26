"""With Text: GBA the save slots screen's words beside the list (the picture's lines, the notes) are in the game's font.

Usage: py -3.12 tools/native/tests/test_slots_gba.py <tree>   (wide_test/t.sav next to <tree>).
Slot 01: t.sav. Title, START twice, A: CONTINUE with slot 01 selected (its picture's lines), and the same then DOWN
(slot 02, empty: its note); and NEW GAME, UP to slot 01, A (the overwrite note under the picture's three lines,
whole on the screen: no ink in its last 2 GBA rows). HD shots. The game's font (FONT_GBA) fills whole 4 x 4 blocks of one colour on the GBA's
pixel grid; the HD faces have smooth edges. Checked: every 4 x 4 block right of the list (under the picture; for the empty slot from the picture's top) is one
colour, and words are there (dark rim blocks)."""
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

AT = 2950
BOX = (140 * 4, 86 * 4, 240 * 4, 160 * 4)   # under the picture (THUMB_Y + THUMB_H = 83), right of the list
NOTE = (140 * 4, 24 * 4, 240 * 4, 160 * 4)  # an empty slot: its note in the picture's place


def ink_bottom(path, box):
    from PIL import Image
    im = Image.open(path).convert("RGB").crop(box)
    px = im.load()
    rows = [y for y in range(im.size[1]) if any(min(px[x, y]) > 200 for x in range(im.size[0]))]
    return box[1] + max(rows) if rows else 0


def blocks(path, box):
    from PIL import Image
    im = Image.open(path).convert("RGB").crop(box)
    px = im.load()
    mixed = words = 0
    for by in range(0, im.size[1], 4):
        for bx in range(0, im.size[0], 4):
            cols = {px[bx + i, by + j] for i in range(4) for j in range(4)}
            mixed += len(cols) > 1
            words += any(max(c) > 230 and min(c) > 200 for c in cols)   # the white ink
    return mixed, words


def main(tree):
    tree = Path(tree).resolve()
    exe = tree / "build_native/medabots.exe"
    tmp = Path(tempfile.mkdtemp(prefix="mb_slotsgba_"))
    try:
        (tmp / "sl").mkdir()
        subprocess.run([str(exe), "--hidden", "--mute", "--frames", "1", "--save-convert",
                        str(tree.parent / "wide_test/t.sav"), str(tmp / "sl/slot01.sav")], cwd=exe.parent, timeout=120)
        if not (tmp / "sl/slot01.sav").exists():
            return "--save-convert failed"
        (tmp / "o.ini").write_text("hd_text = 0\n")
        base = [(2100, 8), (2106, 0), (2500, 8), (2506, 0), (2600, 1), (2606, 0)]
        new = [(2100, 8), (2106, 0), (2500, 8), (2506, 0), (2600, 0x80), (2606, 0), (2700, 1), (2706, 0),
               (2850, 0x40), (2856, 0), (2950, 1), (2956, 0)]   # NEW GAME, slot 01, A: replace it?
        for name, keys, box, at in (("label", base, BOX, AT), ("note", base + [(2800, 0x80), (2806, 0)], NOTE, AT),
                                    ("overwrite", new, BOX, 3050)):
            (tmp / "k.txt").write_text("".join(f"{a} {b:x}\n" for a, b in keys))
            r = subprocess.run([str(exe), "--hidden", "--mute", "--slots", str(tmp / "sl") + "/", "--mods",
                                str(tmp / "nm"), "--options", str(tmp / "o.ini"), "--lang", "pt-BR", "--keys",
                                str(tmp / "k.txt"), "--frames", str(at + 2), "--shot-every", str(at),
                                str(tmp / name), "--shot-hd", str(tmp / "h.bmp")], cwd=exe.parent,
                               capture_output=True, text=True, timeout=600)
            p = tmp / f"{name}_{at:05d}_hd.bmp"
            if r.returncode or not p.exists():
                return f"{name}: no shot"
            mixed, words = blocks(p, box)
            if words < 20:
                return f"{name}: no words under the picture ({words} blocks)"
            if mixed:
                return f"{name}: not in the game's font ({mixed} blocks of several colours)"
            if ink_bottom(p, box) >= 158 * 4:
                return f"{name}: the note runs off the screen (ink at HD row {ink_bottom(p, box)})"
        print("ok: the picture's lines, the empty slot's note and the overwrite note in the game's font, on the screen")
        return None
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    err = main(sys.argv[1])
    print(f"FAIL: {err}" if err else "PASS")
    sys.exit(1 if err else 0)
