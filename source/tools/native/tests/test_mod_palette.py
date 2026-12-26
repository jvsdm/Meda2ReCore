"""Mods, Task 7: a mod bot drawn with its own palette.

Usage: py -3.12 tools/native/tests/test_mod_palette.py <tree>   (a tree built with --mod-slots; wide_test/t.sav next
to it). ok_basic's bot (slot NUM_GAME_MEDABOTS, base Noctobat) has palette colour 1 = #FF00FF, a colour no bot uses.
Its head is given (--give-part), the Medaparts list is opened from the field menu and Left goes to the last page, where
the list's art is that head. The screen (--shot, 240x160) must hold #FF00FF pixels in the art's box, and none in a run
without the mod (the same keys: the list's last page then shows the game's last bot)."""
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import test_save_convert as T  # noqa: E402  (flags)
from test_slots_hidden import OPEN  # noqa: E402  (keys: Continue, field menu, MEDAWATCH, MEDAPARTS)

FIX = Path(__file__).resolve().parent / "mods"
KEYS = OPEN + [(5000, 0x20), (5006, 0)]
FRAMES = 5250
ART = (20, 20, 100, 100)  # x0, y0, x1, y1: the list's Medabot art (left, under the title)


def bmp_pixels(path):
    b = path.read_bytes()
    off = struct.unpack_from("<I", b, 10)[0]
    w, h = struct.unpack_from("<ii", b, 18)
    bpp = struct.unpack_from("<H", b, 28)[0]
    step, rows, flip = bpp // 8, abs(h), h > 0
    stride = (w * step + 3) & ~3
    def px(x, y):
        r = (rows - 1 - y) if flip else y
        i = off + r * stride + x * step
        return b[i + 2], b[i + 1], b[i]  # BGR(A) -> RGB
    return w, rows, px


def magenta(path):
    w, h, px = bmp_pixels(path)
    x0, y0, x1, y1 = ART
    return sum(1 for y in range(y0, min(y1, h)) for x in range(x0, min(x1, w))
               if (lambda c: c[0] >= 240 and c[1] <= 8 and c[2] >= 240)(px(x, y)))


def main(tree):
    tree = Path(tree).resolve()
    first = int(T.flags(tree)["NUM_GAME_MEDABOTS"])
    exe = tree / "build_native/medabots.exe"
    tmp = Path(tempfile.mkdtemp(prefix="mb_pal_"))
    try:
        mods = tmp / "mods"
        shutil.copytree(FIX / "ok_basic", mods / "ok_basic")
        (tmp / "empty").mkdir()
        kf = tmp / "k.txt"
        kf.write_text("".join(f"{a} {b:x}\n" for a, b in KEYS))
        got = {}
        for tag, md in (("mod", mods), ("none", tmp / "empty")):
            sav, shot = tmp / f"{tag}.sav", tmp / f"{tag}.bmp"
            shutil.copy(tree.parent / "wide_test/t.sav", sav)
            r = subprocess.run([str(exe), "--hidden", "--mute", "--save", str(sav), "--ruleset", "custom", "--mods", str(md), "--keys",
                                str(kf), "--give-part", f"{first}@3000", "--frames", str(FRAMES), "--shot", str(shot)],
                               cwd=exe.parent, capture_output=True, text=True, timeout=600)
            if r.returncode or not shot.exists():
                return f"run {tag}: exit {r.returncode}, no shot"
            got[tag] = magenta(shot)
        if got["none"]:
            return f"{got['none']} #FF00FF pixels without the mod (the check colour is not unique)"
        if not got["mod"]:
            return "no #FF00FF pixel in the list's art: the mod bot is drawn with its family palette"
        print(f"{got['mod']} pixels of the mod's colour 1 in the art")
        return None
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    err = main(sys.argv[1])
    print("FAIL: " + err if err else "PASS")
    sys.exit(1 if err else 0)
