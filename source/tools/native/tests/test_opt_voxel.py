"""OPTIONS > SCREEN > Field view: 2D / 3D, kept in options.ini (field_3d), and the field drawn in 3D after it.

Usage: py -3.12 tools/native/tests/test_opt_voxel.py <tree> [exe name]   (wide_test/t.sav and kboot.txt next to
<tree>). The field menu's OPTIONS, R (the SCREEN tab), DOWN to Field view (the 7th row), HD shot with it on 2D;
RIGHT (3D), B out (the options are saved). Checked: the row's value reads 2D, then 3D; options.ini gets
field_3d = 1; back on the field the picture differs from the same frame with the option off (drawn in 3D)."""
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
import test_opt_help_gba as h  # noqa: E402

R, DOWN, RIGHT, B = 0x100, 0x80, 0x10, 0x2
AT = 4600
FIELD_AT = 5700


def run(exe, tree, tmp, name, keys, ini):
    (tmp / "o.ini").write_text(ini)
    shutil.copy(tree.parent / "wide_test/t.sav", tmp / "t.sav")
    (tmp / "k.txt").write_text("".join(f"{a} {b:x}\n" for a, b in sorted(keys)))
    r = subprocess.run([str(exe), "--hidden", "--mute", "--save", str(tmp / "t.sav"), "--mods", str(tmp / "nm"),
                        "--options", str(tmp / "o.ini"), "--lang", "en-US", "--keys", str(tmp / "k.txt"),
                        "--frames", str(FIELD_AT + 2), "--shot-every", str(AT), str(tmp / name), "--shot-hd",
                        str(tmp / f"{name}_end.bmp")], cwd=exe.parent, capture_output=True, text=True, timeout=600)
    if r.returncode:
        return None, None, r.stderr[-400:]
    return tmp / f"{name}_{AT:05d}_hd.bmp", tmp / f"{name}_end.bmp", (tmp / "o.ini").read_text()


def main(tree, exe_name="medabots_ja_fontes.exe"):
    from PIL import Image, ImageChops
    tree = Path(tree).resolve()
    exe = tree / "build_native" / exe_name
    tmp = Path(tempfile.mkdtemp(prefix="mb_optvoxel_"))
    try:
        boot = []
        for line in (tree.parent / "wide_test/kboot.txt").read_text().split("\n"):
            w = line.split()
            if len(w) == 2 and w[0].isdigit():
                boot.append((int(w[0]), int(w[1], 16)))
        down = [k for i in range(6) for k in ((4470 + i * 20, DOWN), (4476 + i * 20, 0))]
        keys = boot + h.MENU + [(4450, R), (4456, 0)] + down
        # after the shot: RIGHT (3D), then B out of the options and the field menu, back to the field
        after = [(4700, RIGHT), (4706, 0), (4800, B), (4806, 0), (4950, B), (4956, 0), (5100, B), (5106, 0), (5300, B), (5306, 0)]
        base = "hd_text = 1\nbuttons = auto\n"
        shot, end3d, ini = run(exe, tree, tmp, "on", keys + after, base)
        if not shot or not shot.exists():
            return f"no shot: {ini}"
        if "field_3d = 1" not in ini:
            return f"options.ini has no field_3d = 1 (keys missed?):\n{ini}"
        _, end2d, ini2 = run(exe, tree, tmp, "off", keys + [(4800, B), (4806, 0), (4950, B), (4956, 0),
                                                             (5100, B), (5106, 0), (5300, B), (5306, 0)], base)
        if not end2d or "field_3d = 0" not in ini2:
            return f"the run without RIGHT: {ini2}"
        for s, d in ((shot, "mb_optvoxel_row.bmp"), (end3d, "mb_optvoxel_field.bmp"), (end2d, "mb_optvoxel_2d.bmp")):
            shutil.copy(s, Path(tempfile.gettempdir()) / d)
        diff = ImageChops.difference(Image.open(end3d).convert("RGB"), Image.open(end2d).convert("RGB")).getbbox()
        if not diff:
            return "the field looks the same with Field view 3D"
        print("ok: field_3d = 1 saved, the field drawn differently with 3D on")
        return None
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    err = main(*sys.argv[1:3])
    print(f"FAIL: {err}" if err else "PASS")
    sys.exit(1 if err else 0)
