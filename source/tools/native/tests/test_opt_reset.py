"""A soft reset (A + B + SELECT + START) on the options screen leaves none of its words on the screens after it.

Usage: py -3.12 tools/native/tests/test_opt_reset.py <tree>   (wide_test/t.sav and kboot.txt next to <tree>).
The field menu's OPTIONS (Text: GBA), soft reset at 4700; the same with the menu closed (B twice) before the reset.
HD shots 300 frames after: the game after the reset, in both runs the same. Checked: the two shots match (the
options' words are drawn on neither)."""
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
import test_opt_help_gba as h  # noqa: E402

RESET = 0xF
AT = 5200


def shot(exe, tree, tmp, keys, tag):
    (tmp / "o.ini").write_text("hd_text = 0\nbuttons = auto\n")
    shutil.copy(tree.parent / "wide_test/t.sav", tmp / "t.sav")
    (tmp / "k.txt").write_text("".join(f"{a} {b:x}\n" for a, b in sorted(keys)))
    r = subprocess.run([str(exe), "--hidden", "--mute", "--save", str(tmp / "t.sav"), "--mods", str(tmp / "nm"),
                        "--options", str(tmp / "o.ini"), "--lang", "pt-BR", "--keys", str(tmp / "k.txt"),
                        "--frames", str(AT + 2), "--shot-every", str(AT), str(tmp / tag), "--shot-hd",
                        str(tmp / "h.bmp")], cwd=exe.parent, capture_output=True, text=True, timeout=600)
    p = tmp / f"{tag}_{AT:05d}_hd.bmp"
    return p if not r.returncode and p.exists() else None


def main(tree):
    from PIL import Image, ImageChops
    tree = Path(tree).resolve()
    exe = tree / "build_native/medabots.exe"
    tmp = Path(tempfile.mkdtemp(prefix="mb_optreset_"))
    try:
        boot = []
        for line in (tree.parent / "wide_test/kboot.txt").read_text().split("\n"):
            w = line.split()
            if len(w) == 2 and w[0].isdigit():
                boot.append((int(w[0]), int(w[1], 16)))
        reset = [(4700, RESET), (4720, 0)]
        opened = shot(exe, tree, tmp, boot + h.MENU + reset, "a")
        closed = shot(exe, tree, tmp, boot + [k for k in h.MENU if k[0] < 4300] + [(4400, 2), (4406, 0)] + reset, "b")
        if not opened or not closed:
            return "no shot"
        d = ImageChops.difference(Image.open(opened).convert("RGB"), Image.open(closed).convert("RGB"))
        n = sum(1 for v in d.convert("L").point(lambda v: 255 if v > 24 else 0).tobytes() if v)
        if n > 500:
            return f"after a reset on the options screen, {n} pixels differ from a reset elsewhere (its words left)"
        print("ok: nothing of the options screen after a reset")
        return None
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    err = main(sys.argv[1])
    print(f"FAIL: {err}" if err else "PASS")
    sys.exit(1 if err else 0)
