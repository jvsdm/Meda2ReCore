"""Mods, Task 9: the options' MODS tab and "mods = ..." in options.ini.

Usage: py -3.12 tools/native/tests/test_mods_screen.py <tree> [shots_dir]   (wide_test/t.sav and kboot.txt next to
<tree>: Continue to the field). Mods folder: ok_basic, bad_json, ok_two; options file (--options): "mods = ok_basic".
The field menu's OPTIONS, L (the last tab: MODS), down past the packs' rows (if the build has packs), down twice (ok_two: listed after ok_basic, then by folder), Right
(on), up (bad_json, the shot), B (out: the options saved). The file must then say "mods = ok_basic,ok_two" (the
order kept, the new one after) and bad_json stays off. With shots_dir, the HD shot of the MODS tab on bad_json's row
is kept there for each language (en-US, pt-BR, es), to be looked at."""
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

FIX = Path(__file__).resolve().parent / "mods"
L_BUTTON, B, UP, DOWN, RIGHT, A = 0x200, 2, 0x40, 0x80, 0x10, 1
MENU = [(3700, B), (3706, 0)] + [k for f in (4100, 4130, 4160, 4190) for k in ((f, DOWN), (f + 6, 0))] + \
       [(4300, A), (4306, 0)]
TAB = [(4600, L_BUTTON), (4606, 0), (4700, DOWN), (4706, 0), (4730, DOWN), (4736, 0), (4800, RIGHT), (4806, 0),
       (4900, UP), (4906, 0)]
SHOT_AT, OUT_AT, FRAMES = 5000, 5100, 5300


def boot_keys(tree):
    out = []
    for line in (tree.parent / "wide_test/kboot.txt").read_text().split("\n"):
        w = line.split()
        if len(w) == 2 and w[0].isdigit():
            out.append((int(w[0]), int(w[1], 16)))
    return out


def main(tree, shots=None):
    tree = Path(tree).resolve()
    exe = tree / "build_native/medabots.exe"
    tmp = Path(tempfile.mkdtemp(prefix="mb_modtab_"))
    try:
        mods = tmp / "mods"
        for name in ("ok_basic", "bad_json", "ok_two"):
            shutil.copytree(FIX / name, mods / name)
        # the packs' rows (platform/pc/port_packs.c: one per pack the build has a recipe for) come first on the tab
        packs = len({r.name.split(".")[0] for r in (tree / "build_native/packs").glob("*.rcp")})
        down = [k for n in range(packs) for k in ((4640 + 20 * n, DOWN), (4646 + 20 * n, 0))]
        keys = boot_keys(tree) + MENU + TAB + down + [(OUT_AT, B), (OUT_AT + 6, 0)]
        kf = tmp / "k.txt"
        kf.write_text("".join(f"{a} {b:x}\n" for a, b in sorted(keys)))
        for lang in ("en-US", "pt-BR", "es"):
            opt, sav, shot = tmp / f"{lang}.ini", tmp / f"{lang}.sav", tmp / f"{lang}.bmp"
            opt.write_text("hd_text = 1\nmods = ok_basic,gone_mod\n")  # gone_mod: listed, its folder taken out
            shutil.copy(tree.parent / "wide_test/t.sav", sav)
            r = subprocess.run([str(exe), "--hidden", "--mute", "--save", str(sav), "--mods", str(mods), "--options",
                                str(opt), "--lang", lang, "--keys", str(kf), "--frames", str(FRAMES), "--shot-every",
                                str(SHOT_AT), str(tmp / f"s_{lang}"), "--shot-hd", str(shot)],
                               cwd=exe.parent, capture_output=True, text=True, timeout=600)
            if r.returncode:
                return f"{lang}: exit {r.returncode}"
            lines = [l.strip() for l in opt.read_text().splitlines()]
            if "mods = ok_basic,gone_mod,ok_two" not in lines:
                return f"{lang}: options file has {[l for l in lines if l.startswith('mods')] or 'no mods line'}"
            if shots:
                hd = tmp / f"s_{lang}_{SHOT_AT:05d}_hd.bmp"
                if hd.exists():
                    Path(shots).mkdir(parents=True, exist_ok=True)
                    shutil.copy(hd, Path(shots) / f"mods_tab_{lang}.bmp")
        print("mods = ok_basic,gone_mod,ok_two after turning ok_two on, the absent gone_mod kept (en-US, pt-BR, es)")
        return None
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    err = main(sys.argv[1], sys.argv[2] if len(sys.argv) > 2 else None)
    print("FAIL: " + err if err else "PASS")
    sys.exit(1 if err else 0)
