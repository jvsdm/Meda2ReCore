"""A field effect in widescreen sits where it does on the GBA's screen, over the same spot of the map.

Usage: py -3.12 tools/native/tests/test_wide_effect.py <tree>   (wide_test/t.sav and kboot.txt next to it).
The lab guard's kick (script 200, area 24, as test_field_effect.py): the effect's sprites (Ikki thrown, the star)
are entries below the field's 47, placed by scene_3d.c from the GBA's screen (the effect's origin is its map spot
less the camera). Area 24 is narrower than the wide frame, so the frame is slid to centre it (port_wide_shift): the
map and the field's sprites move with it, and the effect must too. Checked: a --shot of the plain run at frame AT is
found inside the wide run's shot at one horizontal offset, the effect included (pixels that differ there: none past
a few from the scaling)."""
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

AT = 3725


def bmp(path):
    b = path.read_bytes()
    off, w, h, bpp = struct.unpack_from("<I", b, 10)[0], *struct.unpack_from("<ii", b, 18), struct.unpack_from("<H", b, 28)[0]
    step = bpp // 8
    row = (w * step + 3) & ~3
    px = []
    for y in range(abs(h)):
        r = b[off + (abs(h) - 1 - y if h > 0 else y) * row:][:w * step]
        px.append([tuple(r[x * step:x * step + 3]) for x in range(w)])
    return w, abs(h), px


def run(exe, tmp, wide, shot):
    keys = []
    for line in (exe.parents[2] / "wide_test/kboot.txt").read_text().split("\n"):
        w = line.split()
        if len(w) == 2 and w[0].isdigit():
            keys.append(f"{w[0]} {w[1]}")
    keys += [f"{f} {1 if (f // 20) % 2 == 0 else 0:x}" for f in range(3700, AT + 20, 20)]
    (tmp / "k.txt").write_text("\n".join(keys) + "\n")
    shutil.copy(exe.parents[2] / "wide_test/t.sav", tmp / "t.sav")
    args = [str(exe), "--hidden", "--mute", "--save", str(tmp / "t.sav"), "--mods", str(tmp / "no_mods"),
            "--keys", str(tmp / "k.txt"), "--frames", str(AT), "--goto", "24,5,4@3400", "--run-script", "200@3600",
            "--scale", "1", "--shot", str(shot)]
    if wide:
        args.append("--wide")
    return subprocess.run(args, cwd=exe.parent, capture_output=True, text=True, timeout=600)


def main(tree):
    tree = Path(tree).resolve()
    exe = tree / "build_native/medabots.exe"
    tmp = Path(tempfile.mkdtemp(prefix="mb_wfx_"))
    try:
        (tmp / "no_mods").mkdir()
        for wide, name in ((0, "plain.bmp"), (1, "wide.bmp")):
            r = run(exe, tmp, wide, tmp / name)
            if r.returncode or not (tmp / name).exists():
                return f"exit {r.returncode}, no shot ({name})\n{r.stderr[-400:]}"
        pw, ph, p = bmp(tmp / "plain.bmp")
        ww, wh, w = bmp(tmp / "wide.bmp")
        if ph != wh or ww <= pw:
            return f"shots {pw}x{ph} and {ww}x{wh}: not a plain and a wide frame"
        best = None
        for d in range(ww - pw + 1):
            diff = sum(1 for y in range(0, ph, 2) for x in range(0, pw, 2) if p[y][x] != w[y][x + d])
            if best is None or diff < best[0]:
                best = (diff, d)
        diff, d = best
        full = [(x, y) for y in range(ph) for x in range(pw) if p[y][x] != w[y][x + d]]
        if len(full) > 8:
            xs = [x for x, _ in full]
            ys = [y for _, y in full]
            return (f"the plain frame is not inside the wide one: {len(full)} pixels differ at offset {d}, "
                    f"x {min(xs)}-{max(xs)}, y {min(ys)}-{max(ys)}")
        print(f"ok: the kick's effect in widescreen where it is on the plain screen (offset {d})")
        return None
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    err = main(sys.argv[1])
    print("FAIL: " + err if err else "PASS")
    sys.exit(1 if err else 0)
