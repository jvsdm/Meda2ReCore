"""With the game's text (Text: GBA) the options' value arrows are the game's pixel arrow, not the HD triangle.

Usage: py -3.12 tools/native/tests/test_opt_arrow_gba.py <tree>   (wide_test/t.sav and kboot.txt next to <tree>).
The field menu's OPTIONS opens on GAME, Language selected: its arrows blink (on every other 8 frames). Two HD shots
8 frames apart, one with the arrows and one without; the pixels that differ around the left arrow are the arrow.
The HD shot is the window at 4x: the game's arrow (kArrowTile, platform/pc/port_text.c) fills whole 4 x 4 blocks
of one colour on the GBA's pixel grid; the HD triangle has smooth edges. Checked: every 4 x 4 block the arrow
touches is one colour, with the buttons' icons on AUTO (the GBA icon set also drew it before)."""
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

B, DOWN, A = 2, 0x80, 1
MENU = [(3700, B), (3706, 0)] + [k for f in (4100, 4130, 4160, 4190) for k in ((f, DOWN), (f + 6, 0))] + \
       [(4300, A), (4306, 0)]
SHOTS = (4600, 4608)
BOX = (140 * 4, 20 * 4, 166 * 4, 46 * 4)   # around the Language row's left arrow (GBA x 150), in the 4x shot


def main(tree):
    tree = Path(tree).resolve()
    exe = tree / "build_native/medabots.exe"
    tmp = Path(tempfile.mkdtemp(prefix="mb_arrow_"))
    try:
        from PIL import Image
        keys = []
        for line in (tree.parent / "wide_test/kboot.txt").read_text().split("\n"):
            w = line.split()
            if len(w) == 2 and w[0].isdigit():
                keys.append((int(w[0]), int(w[1], 16)))
        (tmp / "k.txt").write_text("".join(f"{a} {b:x}\n" for a, b in sorted(keys + MENU)))
        (tmp / "o.ini").write_text("hd_text = 0\nbuttons = auto\n")
        ims = []
        for f in SHOTS:
            shutil.copy(tree.parent / "wide_test/t.sav", tmp / "t.sav")
            r = subprocess.run([str(exe), "--hidden", "--mute", "--save", str(tmp / "t.sav"), "--mods",
                                str(tmp / "nm"), "--options", str(tmp / "o.ini"), "--lang", "en-US", "--keys",
                                str(tmp / "k.txt"), "--frames", str(f + 2), "--shot-every", str(f), str(tmp / f"s{f}"),
                                "--shot-hd", str(tmp / "h.bmp")], cwd=exe.parent, capture_output=True, text=True,
                               timeout=600)
            hd = tmp / f"s{f}_{f:05d}_hd.bmp"
            if r.returncode or not hd.exists():
                return f"exit {r.returncode}, no HD shot at {f}"
            ims.append(Image.open(hd).convert("RGB"))
        if ims[0].size != (960, 640):
            return f"HD shot {ims[0].size}, not the 4x window"
        a, b = (im.crop(BOX).load() for im in ims)
        w, h = BOX[2] - BOX[0], BOX[3] - BOX[1]
        diff = [(x, y) for y in range(h) for x in range(w) if a[x, y] != b[x, y]]
        if len(diff) < 16:
            return f"no arrow blinking around the Language row ({len(diff)} pixels differ)"
        # one shot has the arrow, the other the bar under it (the game's pixels): both must be whole blocks
        blocks = {((x + BOX[0]) // 4, (y + BOX[1]) // 4) for x, y in diff}
        mixed = 0
        for bx, by in blocks:
            for shot in (a, b):
                cols = {shot[bx * 4 - BOX[0] + i, by * 4 - BOX[1] + j] for i in range(4) for j in range(4)
                        if 0 <= bx * 4 - BOX[0] + i < w and 0 <= by * 4 - BOX[1] + j < h}
                mixed += len(cols) > 1
        if mixed:
            return f"the arrow is not the game's pixels: {mixed} of its {len(blocks)} 4x4 blocks hold several colours"
        print(f"ok: the value arrow in the game's pixels ({len(blocks)} blocks) with the game's text")
        return None
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    err = main(sys.argv[1])
    print("FAIL: " + err if err else "PASS")
    sys.exit(1 if err else 0)
