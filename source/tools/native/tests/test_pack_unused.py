"""In a game whose ruleset does not use a pack, the MODS tab's row of that pack is grey (no ROM to pick there).

Usage: py -3.12 tools/native/tests/test_pack_unused.py <tree>   (wide_test/t.sav next to <tree>).
Slot 01: t.sav with ruleset kabuto, then the same with expanded. CONTINUE, slot 01, the field menu's OPTIONS, L (the
MODS tab: the packs' rows first, Shingata selected), HD shot. KABUTO uses no pack: the Shingata row's words are drawn
dim and its description says why; the Expanded uses both packs: the row as before. Checked: the row's label area and
the message box differ between the two runs, and the kabuto run's label is lighter (dim)."""
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

B, DOWN, A, L = 2, 0x80, 1, 0x200
KEYS = [(2100, 8), (2106, 0), (2500, 8), (2506, 0), (2600, A), (2606, 0), (2900, A), (2906, 0), (3500, B), (3506, 0)] + \
       [k for f in (3900, 3930, 3960, 3990) for k in ((f, DOWN), (f + 6, 0))] + [(4100, A), (4106, 0), (4400, L),
                                                                                  (4406, 0)]
AT = 4600
LABEL = (26 * 4, 24 * 4, 120 * 4, 36 * 4)   # the first row's words, in the 4x shot
MSG = (14 * 4, 116 * 4, 226 * 4, 152 * 4)


def main(tree):
    from PIL import Image
    tree = Path(tree).resolve()
    exe = tree / "build_native/medabots.exe"
    tmp = Path(tempfile.mkdtemp(prefix="mb_packunused_"))
    try:
        if not list((tree / "build_native/packs").glob("*.rcp")):
            return "no build_native/packs"
        conv = tmp / "t.sav"
        subprocess.run([str(exe), "--hidden", "--mute", "--frames", "1", "--save-convert",
                        str(tree.parent / "wide_test/t.sav"), str(conv)], cwd=exe.parent, timeout=120)
        if not conv.exists():
            return "--save-convert failed"
        (tmp / "k.txt").write_text("".join(f"{a} {b:x}\n" for a, b in KEYS))
        (tmp / "o.ini").write_text("hd_text = 1\n")
        shots = {}
        for rs in ("kabuto", "expanded"):
            sl = tmp / f"sl_{rs}"
            sl.mkdir()
            shutil.copy(conv, sl / "slot01.sav")
            (sl / "slot01.ini").write_text(f"ruleset = {rs}\n")
            r = subprocess.run([str(exe), "--hidden", "--mute", "--options", str(tmp / "o.ini"), "--slots",
                                str(sl) + "/", "--mods", str(tmp / "nm"), "--lang", "en-US", "--keys",
                                str(tmp / "k.txt"), "--frames", str(AT + 2), "--shot-every", str(AT),
                                str(tmp / f"s_{rs}"), "--shot-hd", str(tmp / "h.bmp")], cwd=exe.parent,
                               capture_output=True, text=True, timeout=600)
            p = tmp / f"s_{rs}_{AT:05d}_hd.bmp"
            if r.returncode or not p.exists():
                return f"{rs}: exit {r.returncode}, no shot"
            shots[rs] = Image.open(p).convert("RGB")

        def diff(box):
            a, b = shots["kabuto"].crop(box).load(), shots["expanded"].crop(box).load()
            return sum(a[x, y] != b[x, y] for x in range(box[2] - box[0]) for y in range(box[3] - box[1]))

        def darkest(rs):
            im = shots[rs].crop(LABEL)
            px = im.load()
            return min(sum(px[x, y]) for x in range(im.size[0]) for y in range(im.size[1]))

        if diff(LABEL) < 50:
            return f"the Shingata row looks the same under KABUTO and the Expanded ({diff(LABEL)} pixels differ)"
        if darkest("kabuto") <= darkest("expanded"):
            return "the Shingata row under KABUTO is not dim"
        if diff(MSG) < 50:
            return "the description is the same under KABUTO (it should say the ruleset does not use the pack)"
        print("ok: under KABUTO the Shingata pack's row is grey with its reason; under the Expanded as before")
        return None
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    err = main(sys.argv[1])
    print("FAIL: " + err if err else "PASS")
    sys.exit(1 if err else 0)
