"""Text: GBA / HD changes the options screen at once, as the language does (its title art and words too).

Usage: py -3.12 tools/native/tests/test_opt_hd_toggle.py <tree>   (wide_test/t.sav and kboot.txt next to <tree>).
The field menu's OPTIONS, R (the SCREEN tab, Text selected). Toggled: started in one mode, RIGHT on Text; fresh:
started in the other mode. HD shots, both directions. Checked: the title band (OPTIONS, SCREEN, L / R: GBA rows
0-16) of the toggled run is the fresh run's of the mode it switched to."""
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
import test_opt_help_gba as h  # noqa: E402

R, RIGHT = 0x100, 0x10
AT = 4700
BAND = (0, 0, 240 * 4, 17 * 4)


def shot(exe, tree, tmp, hd, toggle, boot):
    keys = boot + h.MENU + [(4450, R), (4456, 0)] + ([(4550, RIGHT), (4556, 0)] if toggle else [])
    (tmp / "o.ini").write_text(f"hd_text = {hd}\nbuttons = auto\n")
    shutil.copy(tree.parent / "wide_test/t.sav", tmp / "t.sav")
    (tmp / "k.txt").write_text("".join(f"{a} {b:x}\n" for a, b in sorted(keys)))
    tag = f"s{hd}{int(toggle)}"
    r = subprocess.run([str(exe), "--hidden", "--mute", "--save", str(tmp / "t.sav"), "--mods", str(tmp / "nm"),
                        "--options", str(tmp / "o.ini"), "--lang", "en-US", "--keys", str(tmp / "k.txt"),
                        "--frames", str(AT + 2), "--shot-every", str(AT), str(tmp / tag), "--shot-hd",
                        str(tmp / "h.bmp")], cwd=exe.parent, capture_output=True, text=True, timeout=600)
    p = tmp / f"{tag}_{AT:05d}_hd.bmp"
    return p if not r.returncode and p.exists() else None


def main(tree):
    from PIL import Image, ImageChops
    tree = Path(tree).resolve()
    exe = tree / "build_native/medabots.exe"
    tmp = Path(tempfile.mkdtemp(prefix="mb_hdtoggle_"))
    try:
        boot = []
        for line in (tree.parent / "wide_test/kboot.txt").read_text().split("\n"):
            w = line.split()
            if len(w) == 2 and w[0].isdigit():
                boot.append((int(w[0]), int(w[1], 16)))
        for start in (0, 1):
            t, f = shot(exe, tree, tmp, start, True, boot), shot(exe, tree, tmp, 1 - start, False, boot)
            if not t or not f:
                return f"no shot (start {start})"
            a = Image.open(t).convert("RGB").crop(BAND)
            b = Image.open(f).convert("RGB").crop(BAND)
            d = ImageChops.difference(a, b).convert("L").point(lambda v: 255 if v > 24 else 0)
            n = sum(1 for v in d.tobytes() if v)
            if n > 200:
                return (f"{'GBA -> HD' if start == 0 else 'HD -> GBA'}: the title band is not the other mode's "
                        f"({n} pixels differ)")
        print("ok: GBA -> HD and HD -> GBA change the title at once")
        return None
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    err = main(sys.argv[1])
    print(f"FAIL: {err}" if err else "PASS")
    sys.exit(1 if err else 0)
