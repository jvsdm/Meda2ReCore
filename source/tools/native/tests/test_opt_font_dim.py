"""With Text: GBA the dialogue's font and size rows are grey (they only change the HD text) and do not change.

Usage: py -3.12 tools/native/tests/test_opt_font_dim.py <tree>   (wide_test/t.sav and kboot.txt next to <tree>).
The field menu's OPTIONS, R (the SCREEN tab: Text, Font, Size, Fullscreen, Image), HD shot; then RIGHT on Font and
on Size and back to the options file. Checked with Text: GBA: the Font and Size rows' words are lighter than the
Fullscreen row's (dim), and options.ini keeps text_font / text_size; with Text: HD they are as dark as it."""
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
import test_opt_help_gba as h  # noqa: E402

R, DOWN, RIGHT = 0x100, 0x80, 0x10
AT = 4600
ROW_Y = (30, 46, 62, 78, 94)   # the rows' middles, GBA pixels


def darkest(im, i):
    px = im.load()
    y0 = ROW_Y[i] * 4
    return min(sum(px[x, y]) for x in range(26 * 4, 120 * 4) for y in range(y0 - 20, y0 + 20))


def run(exe, tree, tmp, hd, keys):
    (tmp / "o.ini").write_text(f"hd_text = {hd}\nbuttons = auto\ntext_font = ROBOTO\ntext_size = 0\n")
    shutil.copy(tree.parent / "wide_test/t.sav", tmp / "t.sav")
    (tmp / "k.txt").write_text("".join(f"{a} {b:x}\n" for a, b in sorted(keys)))
    r = subprocess.run([str(exe), "--hidden", "--mute", "--save", str(tmp / "t.sav"), "--mods", str(tmp / "nm"),
                        "--options", str(tmp / "o.ini"), "--lang", "pt-BR", "--keys", str(tmp / "k.txt"),
                        "--frames", str(AT + 400), "--shot-every", str(AT), str(tmp / f"s{hd}"), "--shot-hd",
                        str(tmp / "h.bmp")], cwd=exe.parent, capture_output=True, text=True, timeout=600)
    p = tmp / f"s{hd}_{AT:05d}_hd.bmp"
    return (p if not r.returncode and p.exists() else None), (tmp / "o.ini").read_text()


def main(tree):
    from PIL import Image
    tree = Path(tree).resolve()
    exe = tree / "build_native/medabots.exe"
    tmp = Path(tempfile.mkdtemp(prefix="mb_fontdim_"))
    try:
        boot = []
        for line in (tree.parent / "wide_test/kboot.txt").read_text().split("\n"):
            w = line.split()
            if len(w) == 2 and w[0].isdigit():
                boot.append((int(w[0]), int(w[1], 16)))
        keys = boot + h.MENU + [(4450, R), (4456, 0)]
        # after the shot: Font (DOWN, RIGHT), Size (DOWN, RIGHT), then B out (the options are saved)
        after = [(4700, DOWN), (4706, 0), (4730, RIGHT), (4736, 0), (4760, DOWN), (4766, 0), (4790, RIGHT),
                 (4796, 0), (4850, 2), (4856, 0)]
        dark = {}
        for hd in (0, 1):
            p, ini = run(exe, tree, tmp, hd, keys + after)
            if not p:
                return f"hd_text {hd}: no shot"
            im = Image.open(p).convert("RGB")
            dark[hd] = [darkest(im, i) for i in (1, 2, 3)]
            if hd == 0 and ("text_font = ROBOTO\n" not in ini or "text_size = 0" not in ini):
                return f"Text: GBA, the grey rows still changed:\n{ini}"
            if hd == 1 and "text_font = ROBOTO\n" in ini and "text_size = 0" in ini:
                return f"Text: HD, Font and Size did not change (keys missed?):\n{ini}"
        f, s, full = dark[0]
        if not (f > full + 60 and s > full + 60):
            return f"Text: GBA, Font / Size not grey: darkest {f}, {s} against Fullscreen {full}"
        f, s, full = dark[1]
        if abs(f - full) > 60 or abs(s - full) > 60:
            return f"Text: HD, Font / Size grey: darkest {f}, {s} against Fullscreen {full}"
        print("ok: Font and Size grey and fixed with Text: GBA, as the other rows with Text: HD")
        return None
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    err = main(sys.argv[1])
    print(f"FAIL: {err}" if err else "PASS")
    sys.exit(1 if err else 0)
