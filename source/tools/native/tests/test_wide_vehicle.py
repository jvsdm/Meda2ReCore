"""The Vehicle window in widescreen: drawn wide like the START menu it opens from, and its icons gone after it closes.

Usage: py -3.12 tools/native/tests/test_wide_vehicle.py <tree>   (wide_test/veh.sav and kboot.txt next to it).
B opens the field menu, DOWN twice and A open Vehicle (mode 1 state 2), B twice back to the map. The window's
icons (sprite entries 0x20-0x23) slide out past the GBA's 240 as it closes and stay enabled there, unseen on the
GBA; the wide frame must not show them (a sprite below the field's 47 belongs to the menus' 240). Checked: with the
window open the wide sides show the map, not black, and the menu's pixels of the plain run (title, window, icons and
the cursor, sprite entry 0x7F) are found 120 px right in the wide one; after it closes, the frame's right 60 columns
equal the frame before the menu opened."""
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

KEYS = [(4000, 2), (4006, 0), (4300, 0x80), (4312, 0), (4500, 0x80), (4512, 0), (4700, 1), (4706, 0),
        (5200, 2), (5206, 0), (5500, 2), (5506, 0)]
BEFORE, OPEN, AFTER = 3950, 4800, 5850


def bmp(path):
    b = path.read_bytes()
    off, w, h, bpp = struct.unpack_from("<I", b, 10)[0], *struct.unpack_from("<ii", b, 18), struct.unpack_from("<H", b, 28)[0]
    step = bpp // 8
    row = (w * step + 3) & ~3
    return w, abs(h), [[tuple(b[off + (abs(h) - 1 - y if h > 0 else y) * row + x * step:][:3]) for x in range(w)]
                       for y in range(abs(h))]


def main(tree):
    tree = Path(tree).resolve()
    exe = tree / "build_native/medabots.exe"
    wt = exe.parents[2] / "wide_test"
    tmp = Path(tempfile.mkdtemp(prefix="mb_wveh_"))
    try:
        (tmp / "nm").mkdir()
        (tmp / "s").mkdir()
        keys = [ln for ln in (wt / "kboot.txt").read_text().split("\n") if len(ln.split()) == 2]
        keys += [f"{f} {k:x}" for f, k in KEYS]
        (tmp / "k.txt").write_text("\n".join(keys) + "\n")
        (tmp / "p").mkdir()
        for wide, d in ((1, "s"), (0, "p")):
            shutil.copy(wt / "veh.sav", tmp / "v.sav")
            r = subprocess.run([str(exe), "--hidden", "--mute", "--save", str(tmp / "v.sav"), "--mods",
                                str(tmp / "nm"), "--keys", str(tmp / "k.txt"), "--frames", str(AFTER + 1), "--scale",
                                "1", "--shot-every", "50", str(tmp / d / "f")] + (["--wide"] if wide else []),
                               cwd=exe.parent, capture_output=True, text=True, timeout=600)
            shots = [tmp / d / f"f_{f:05d}.bmp" for f in (BEFORE, OPEN, AFTER)]
            if r.returncode or not all(p.exists() for p in shots):
                return f"exit {r.returncode}, shots missing ({'wide' if wide else 'plain'})\n{r.stderr[-400:]}"
        w, h, before = bmp(tmp / f"s/f_{BEFORE:05d}.bmp")
        _, _, opened = bmp(tmp / f"s/f_{OPEN:05d}.bmp")
        _, _, after = bmp(tmp / f"s/f_{AFTER:05d}.bmp")
        pw, _, p_before = bmp(tmp / f"p/f_{BEFORE:05d}.bmp")
        _, _, p_open = bmp(tmp / f"p/f_{OPEN:05d}.bmp")
        if w != 360 or pw != 240:
            return f"shots {w} and {pw} wide: not a wide and a plain frame"
        black = sum(1 for y in range(h) for x in range(60) if opened[y][x] == (0, 0, 0))
        if black > 60 * h // 2:
            return f"the Vehicle window is drawn 240 wide: {black} of {60 * h} pixels of the left side black"
        # the menu's pixels on the plain screen (what the open window changed) sit 120 px right in the wide frame
        # (the GBA's 240 at 60, the menus a further 60 at the right edge): the title, the window, its icons, the cursor
        menu = [(x, y) for y in range(h) for x in range(pw) if p_open[y][x] != p_before[y][x]]
        off = [(x, y) for x, y in menu if x + 120 < w and opened[y][x + 120] != p_open[y][x]]
        if len(off) > 8:
            xs = [x for x, _ in off]
            ys = [y for _, y in off]
            return (f"the Vehicle menu is not drawn whole at the right edge: {len(off)} of its {len(menu)} pixels "
                    f"differ, plain x {min(xs)}-{max(xs)}, y {min(ys)}-{max(ys)}")
        diff = [(x, y) for y in range(h) for x in range(300, 360) if before[y][x] != after[y][x]]
        if diff:
            ys = [y for _, y in diff]
            return f"after the window closed the right side differs: {len(diff)} pixels, y {min(ys)}-{max(ys)}"
        print("ok: the Vehicle window wide, nothing of it left on the sides")
        return None
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    err = main(sys.argv[1])
    print("FAIL: " + err if err else "PASS")
    sys.exit(1 if err else 0)
