"""With the game's text (Text: GBA) the options' rows and description are written in the game's own font, not the HD ones.

Usage: py -3.12 tools/native/tests/test_opt_help_gba.py <tree>   (wide_test/t.sav and kboot.txt next to <tree>).
The field menu's OPTIONS opens on GAME, Language selected; its description has no button icon. The HD shot is the
window at 4x: the game's font (gFontGlyphs from the image, its shades as the ink's coverage) fills whole 4 x 4
blocks of one colour on the GBA's pixel grid, as the box under it; the HD face has smooth edges. Checked, in each
language: every 4 x 4 block of the message box's text area is one colour, and the text is there (dark blocks).
With Text: HD the same box is not (the HD face still draws it)."""
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

B, DOWN, A = 2, 0x80, 1
MENU = [(3700, B), (3706, 0)] + [k for f in (4100, 4130, 4160, 4190) for k in ((f, DOWN), (f + 6, 0))] + \
       [(4300, A), (4306, 0)]
AT = 4600
BOX = (14 * 4, 116 * 4, 226 * 4, 152 * 4)   # the message box's text area, in the 4x shot
ROWS = (24 * 4, 18 * 4, 228 * 4, 100 * 4)   # the rows' words and values (left of the arrows' blink: x 140-160 out)


def shot(exe, tree, tmp, lang, hd):
    (tmp / "o.ini").write_text(f"hd_text = {hd}\nbuttons = auto\n")
    shutil.copy(tree.parent / "wide_test/t.sav", tmp / "t.sav")
    r = subprocess.run([str(exe), "--hidden", "--mute", "--save", str(tmp / "t.sav"), "--mods", str(tmp / "nm"),
                        "--options", str(tmp / "o.ini"), "--lang", lang, "--keys", str(tmp / "k.txt"), "--frames",
                        str(AT + 2), "--shot-every", str(AT), str(tmp / f"s{lang}{hd}"), "--shot-hd",
                        str(tmp / "h.bmp")], cwd=exe.parent, capture_output=True, text=True, timeout=600)
    p = tmp / f"s{lang}{hd}_{AT:05d}_hd.bmp"
    return p if not r.returncode and p.exists() else None


def blocks(path, box=BOX):
    from PIL import Image
    im = Image.open(path).convert("RGB").crop(box)
    px = im.load()
    mixed = dark = 0
    for by in range(0, im.size[1], 4):
        for bx in range(0, im.size[0], 4):
            cols = {px[bx + i, by + j] for i in range(4) for j in range(4)}
            mixed += len(cols) > 1
            dark += any(sum(c) < 300 for c in cols)
    return mixed, dark


def main(tree):
    tree = Path(tree).resolve()
    exe = tree / "build_native/medabots.exe"
    tmp = Path(tempfile.mkdtemp(prefix="mb_help_"))
    try:
        keys = []
        for line in (tree.parent / "wide_test/kboot.txt").read_text().split("\n"):
            w = line.split()
            if len(w) == 2 and w[0].isdigit():
                keys.append((int(w[0]), int(w[1], 16)))
        (tmp / "k.txt").write_text("".join(f"{a} {b:x}\n" for a, b in sorted(keys + MENU)))
        for lang in ("en-US", "pt-BR", "es"):
            p = shot(exe, tree, tmp, lang, 0)
            if not p:
                return f"{lang}: no HD shot"
            mixed, dark = blocks(p)
            if dark < 40:
                return f"{lang}: no description in the box ({dark} dark blocks)"
            if mixed:
                return f"{lang}: the description is not in the game's font: {mixed} blocks of several colours"
            mixed, dark = blocks(p, ROWS)
            if dark < 40:
                return f"{lang}: no rows' words ({dark} dark blocks)"
            if mixed:
                return f"{lang}: the rows are not in the game's font: {mixed} blocks of several colours"
        p = shot(exe, tree, tmp, "en-US", 1)
        if not p or not blocks(p)[0]:
            return "Text: HD draws the description in the game's pixels too (or no shot)"
        print("ok: the description in the game's font with Text: GBA (en-US, pt-BR, es), the HD face with Text: HD")
        return None
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    err = main(sys.argv[1])
    print("FAIL: " + err if err else "PASS")
    sys.exit(1 if err else 0)
