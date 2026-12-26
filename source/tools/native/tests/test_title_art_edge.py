"""A title menu word wider than its tiles keeps its row's colours past them (pt-BR's NOVO JOGO: 67 px on 64).

Usage: py -3.12 tools/native/tests/test_title_art_edge.py <tree>   (wide_test/t.sav next to <tree>).
Text: GBA, START twice and DOWN: the title menu, NEW GAME selected; HD shot. The translation's telas/TitleMenu/bg0.png
draws NOVO JOGO on rows 32-47, x 88-154: the cell at x 152-159 is empty in the game's map. Checked in pt-BR: every
pixel there the art draws shows the art's colour family (no green: the OPTIONS row's palette), and es as before."""
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

KEYS = [(2100, 8), (2106, 0), (2500, 8), (2506, 0), (2560, 0x80), (2566, 0)]
AT = 2650
ART = Path(__file__).resolve().parents[4] / "Medabots-Translation/translation/{}/ui_referencia/telas/TitleMenu/bg0.png"


def green(c):
    return c[1] > c[0] + 60 and c[1] > c[2] + 60


def main(tree):
    from PIL import Image
    tree = Path(tree).resolve()
    exe = tree / "build_native/medabots.exe"
    tmp = Path(tempfile.mkdtemp(prefix="mb_titleedge_"))
    try:
        (tmp / "k.txt").write_text("".join(f"{a} {b:x}\n" for a, b in KEYS))
        (tmp / "o.ini").write_text("hd_text = 0\n")
        for lang in ("pt-BR", "es"):
            shutil.copy(tree.parent / "wide_test/t.sav", tmp / "t.sav")
            r = subprocess.run([str(exe), "--hidden", "--mute", "--save", str(tmp / "t.sav"), "--mods", str(tmp / "nm"),
                                "--options", str(tmp / "o.ini"), "--lang", lang, "--keys", str(tmp / "k.txt"),
                                "--frames", str(AT + 2), "--shot-every", str(AT), str(tmp / lang), "--shot-hd",
                                str(tmp / "h.bmp")], cwd=exe.parent, capture_output=True, text=True, timeout=600)
            p = tmp / f"{lang}_{AT:05d}_hd.bmp"
            if r.returncode or not p.exists():
                return f"{lang}: no shot"
            shot = Image.open(p).convert("RGB").load()
            art = Image.open(str(ART).format(lang)).convert("RGBA").load()
            bad = [(x, y) for y in range(32, 48) for x in range(144, 176)
                   if art[x, y][3] >= 128 and not green(art[x, y]) and green(shot[x * 4 + 1, y * 4 + 1])]
            if bad:
                return f"{lang}: the word's pixels past its tiles in another palette (green) at {bad[:6]}"
        print("ok: NOVO JOGO's last columns and PARTIDA NUEVA in their row's colours")
        return None
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    err = main(sys.argv[1])
    print(f"FAIL: {err}" if err else "PASS")
    sys.exit(1 if err else 0)
