"""Field view 3D (--voxel) on maps of several kinds: the standing pieces (buildings, furniture, people) are drawn.

Usage: py -3.12 tools/native/tests/test_voxel_maps.py <tree> [exe name]
Each map is played (--playtest) with --voxel; the port says on stderr when SDL refuses the standing pieces' draw
call (one texel coordinate outside 0..1 is enough for SDL to drop the whole call, and then only the floor and the
shadows show). Checked: no map makes it say so."""
import subprocess
import sys
import tempfile
from pathlib import Path

# town, school corridor, classroom, toilets, Ikki's house (both floors), Medalab entrance and Aki's room, market
AREAS = (0, 2, 3, 7, 16, 17, 23, 25, 30)
REFUSED = "the standing pieces were refused"


def main(tree, exe_name="medabots_ja_fontes.exe"):
    tree = Path(tree).resolve()
    exe = tree / "build_native" / exe_name
    with tempfile.TemporaryDirectory(prefix="mb_voxmaps_") as tmp:
        ini = Path(tmp) / "o.ini"
        ini.write_text("hd_text = 1\nwidescreen = 1\n")
        bad = []
        for a in AREAS:
            r = subprocess.run([str(exe), "--hidden", "--mute", "--options", str(ini), "--voxel",
                                "--playtest", f"2core@{a},8,8", "--frames", "1300"],
                               cwd=exe.parent, capture_output=True, text=True, timeout=600)
            if r.returncode:
                bad.append(f"area {a}: exit {r.returncode} {r.stderr[-200:]}")
            elif REFUSED in r.stderr:
                bad.append(f"area {a}: {[l for l in r.stderr.splitlines() if REFUSED in l][0]}")
    return "\n".join(bad) or None


if __name__ == "__main__":
    err = main(*sys.argv[1:])
    print("FAIL\n" + err if err else f"PASS: {len(AREAS)} maps, the standing pieces drawn on each")
    sys.exit(1 if err else 0)
