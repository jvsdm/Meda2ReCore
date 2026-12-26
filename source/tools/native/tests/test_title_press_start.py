"""The translation's PRESS START (telas/TitleScreen/press_start.png, 112 x 16) replaces the title's sprite with Text: GBA.

Usage: py -3.12 tools/native/tests/test_title_press_start.py <tree>   (wide_test/t.sav next to <tree>).
START at 2100: the title screen, PRESS START shown at 2260 (sprite 2, frame 0x212: OBJ tiles 254-281 at x 64, y 107).
Checked in pt-BR: every opaque pixel of the art is on screen in its colour; en-US keeps the game's own (its letters
are not the art's)."""
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

AT = 2260
X0, Y0 = 64, 107
ART = Path(__file__).resolve().parents[4] / "Medabots-Translation/translation/pt-BR/ui_referencia/telas/TitleScreen/press_start.png"


def main(tree):
    from PIL import Image
    tree = Path(tree).resolve()
    exe = tree / "build_native/medabots.exe"
    tmp = Path(tempfile.mkdtemp(prefix="mb_pressstart_"))
    try:
        art = Image.open(ART).convert("RGBA")
        a = art.load()
        (tmp / "k.txt").write_text("2100 8\n2106 0\n")
        (tmp / "o.ini").write_text("hd_text = 0\n")
        miss = {}
        for lang in ("pt-BR", "en-US"):
            shutil.copy(tree.parent / "wide_test/t.sav", tmp / "t.sav")
            r = subprocess.run([str(exe), "--hidden", "--mute", "--save", str(tmp / "t.sav"), "--mods", str(tmp / "nm"),
                                "--options", str(tmp / "o.ini"), "--lang", lang, "--keys", str(tmp / "k.txt"),
                                "--frames", str(AT + 2), "--shot-every", str(AT), str(tmp / lang), "--shot-hd",
                                str(tmp / "h.bmp")], cwd=exe.parent, capture_output=True, text=True, timeout=600)
            p = tmp / f"{lang}_{AT:05d}.bmp"
            if r.returncode or not p.exists():
                return f"{lang}: no shot"
            s = Image.open(p).convert("RGB").load()
            miss[lang] = sum(1 for y in range(16) for x in range(112) if a[x, y][3] >= 128 and
                             max(abs(s[X0 + x, Y0 + y][k] - a[x, y][k]) for k in range(3)) > 10)
        if miss["pt-BR"]:
            return f"pt-BR: {miss['pt-BR']} of the art's pixels not on screen"
        if not miss["en-US"]:
            return "en-US shows the pt-BR art too"
        print("ok: pt-BR's PRESS START art on the title, en-US the game's own")
        return None
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    err = main(sys.argv[1])
    print(f"FAIL: {err}" if err else "PASS")
    sys.exit(1 if err else 0)
