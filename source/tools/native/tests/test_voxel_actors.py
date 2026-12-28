"""Field view 3D: the people past the GBA's screen are there, whole.

Usage: py -3.12 tools/native/tests/test_voxel_actors.py <tree> [exe name]
Riverview City with the player at tile (9, 18): the top of the GBA's picture cuts the teacher at the school's gate at the
neck, the tilted view shows all of the gate. Checked: the 3D picture has all of his navy hair and outline, the 2D one of
the same place about half (else the place no longer tests anything)."""
import subprocess
import sys
import tempfile
from pathlib import Path

NAVY = (0, 0, 49)
WHOLE = 1200  # pixels of it on a 1440 x 640 picture: 1517 whole, 736 cut


def count(img, colour):
    return sum(n for n, c in img.getcolors(1 << 24) if c == colour)


def main(tree, exe_name="medabots_ja_fontes.exe"):
    from PIL import Image
    exe = Path(tree).resolve() / "build_native" / exe_name
    got = {}
    with tempfile.TemporaryDirectory(prefix="mb_voxactors_") as tmp:
        for view in (0, 1):
            ini, shot = Path(tmp) / f"o{view}.ini", Path(tmp) / f"s{view}.bmp"
            ini.write_text(f"hd_text = 1\nwidescreen = 1\nfield_3d = {view}\n")
            r = subprocess.run([str(exe), "--hidden", "--mute", "--options", str(ini), "--playtest", "2core@0,9,18",
                                "--save", str(Path(tmp) / "s.sav"), "--frames", "700", "--shot-hd", str(shot)],
                               cwd=exe.parent, capture_output=True, text=True, timeout=600)
            if r.returncode or not shot.exists():
                return f"field_3d = {view}: exit {r.returncode} {r.stderr[-300:]}"
            with Image.open(shot) as im:
                im = im.convert("RGB")
                top = im.crop((im.width // 2, 0, im.width * 5 // 8, im.height // 4))  # the gate, in 3D
                got[view] = count(top, NAVY)
    print("2D:", got[0], " 3D:", got[1])
    if got[1] < WHOLE:
        return f"the teacher at the gate is not whole in 3D: {got[1]}"
    if got[0] >= WHOLE:
        return f"he is whole on the 2D picture too: {got[0]}"
    return None


if __name__ == "__main__":
    err = main(*sys.argv[1:])
    print("FAIL: " + err if err else "PASS: the teacher past the GBA's screen stands in the 3D view")
    sys.exit(1 if err else 0)
