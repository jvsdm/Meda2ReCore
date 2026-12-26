"""An added pack's row on the MODS tab (options from the title screen) turns it on / off; no ROM is asked for.

Usage: py -3.12 tools/native/tests/test_pack_toggle.py <tree>   (the dev build: portable, its data folder build_native).
No saves: the title menu is NEW GAME / OPTIONS. START twice, DOWN, A (the options), L (the last tab: MODS, the
Shingata row first), A. In the dev build the packs are in the image (added), so A turns Shingata off: the data
folder gets packs/shingata.off; a second run turns it on again (the file gone). A file picker would stop the run
(no frames left: no shot). Checked: the file after each run, and both runs reached their last frame."""
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

DOWN, A, L = 0x80, 1, 0x200
KEYS = [(2100, 8), (2500, 8), (2600, DOWN), (2700, A), (3000, L), (3300, A)]
AT = 3500


def main(tree):
    tree = Path(tree).resolve()
    exe = tree / "build_native/medabots.exe"
    off = tree / "build_native/packs/shingata.off"
    if not list((tree / "build_native/packs").glob("shingata.*.rcp")):
        return "no build_native/packs (no Shingata recipe)"
    tmp = Path(tempfile.mkdtemp(prefix="mb_packtoggle_"))
    had = off.exists()
    try:
        off.unlink(missing_ok=True)
        (tmp / "sl").mkdir()
        (tmp / "k.txt").write_text("".join(f"{a} {k:x}\n{a + 6} 0\n" for a, k in KEYS))
        (tmp / "o.ini").write_text("hd_text = 1\n")
        for n, want in ((1, True), (2, False)):
            r = subprocess.run([str(exe), "--hidden", "--mute", "--options", str(tmp / "o.ini"), "--slots",
                                str(tmp / "sl") + "/", "--mods", str(tmp / "nm"), "--lang", "en-US", "--keys",
                                str(tmp / "k.txt"), "--frames", str(AT + 2), "--shot-every", str(AT),
                                str(tmp / f"s{n}")], cwd=exe.parent, capture_output=True, text=True, timeout=300)
            if r.returncode or not (tmp / f"s{n}_{AT:05d}.bmp").exists():
                return f"run {n}: exit {r.returncode}, did not reach frame {AT} (a file picker?)"
            if off.exists() != want:
                return f"run {n}: packs/shingata.off {'missing' if want else 'still there'}"
        print("ok: A on the added Shingata pack turns it off, then on (packs/shingata.off), no ROM asked for")
        return None
    finally:
        off.unlink(missing_ok=True)
        if had:
            off.write_bytes(b"")
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    err = main(sys.argv[1])
    print("FAIL: " + err if err else "PASS")
    sys.exit(1 if err else 0)
