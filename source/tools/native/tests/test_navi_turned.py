"""A big piece of a Navi's bot is whole when a pose turns it: the GBA draws a turned sprite inside its own box and cuts the
corners off (the 64x64 shoulder of TYRRELLBEETLE); the port draws it in a box of twice the size (sprite_engine.c). A mod bot
on those molds, only that shoulder drawn, a full square: turned, it is wider than its box. Needs the Navi pack.
Usage: test_navi_turned.py <tree> [exe]"""
import json
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np
from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
import test_navi_hold as hold  # noqa: E402
from test_mod_art import check  # noqa: E402
from test_mod_rig import make  # noqa: E402

hold.BASE = "navi/tyrrellbeetle"
FRAMES = 3000
INK = (248, 0, 248)


def main(tree):
    tree = Path(tree).resolve()
    exe = next(e for e in (tree / "build_native/medabots.exe", tree / "build_native/medabots_ja_fontes.exe")
               if e.exists()) if len(sys.argv) < 3 else Path(sys.argv[2]).resolve()
    tmp = Path(tempfile.mkdtemp(prefix="mb_turn_"))
    try:
        pieces = hold.molds(exe, tree, tmp)
        name = next(n for n, p in pieces.items() if n.startswith("right_arm") and p[:2] == (64, 64))
        m = make(tmp, {}, art=False, extra={"parts": hold.PARTS})
        f = m / "bots/test_bot.json"
        j = json.loads(f.read_text(encoding="utf-8"))
        del j["rig"]
        j["base"] = "Tyrrellbeetle"
        j["palette"] = ["#000000", "#%02X%02X%02X" % INK] + ["#101010"] * 14
        f.write_text(json.dumps(j), encoding="utf-8")
        art = m / "bots/test_bot/art"
        art.mkdir(parents=True, exist_ok=True)
        for n, (w, h, _, _) in pieces.items():
            Image.new("RGBA", (w, h), (*INK, 255) if n == name else (0, 0, 0, 0)).save(art / f"{n}.png")
        rc, txt = check(exe, m)
        if rc:
            return f"refused: {txt[-300:]!r}"
        keys, opt, shots = tmp / "k.txt", tmp / "o.ini", tmp / "s"
        keys.write_text("".join(f"{f} 40\n{f + 6} 0\n{f + 20} 1\n{f + 24} 0\n" for f in range(900, FRAMES, 60)))
        opt.write_text("hd_text = 0\nwidescreen = 0\n")
        shots.mkdir()
        subprocess.run([str(exe), "--hidden", "--mute", "--options", str(opt), "--save", str(tmp / "t.sav"),
                        "--mods", str(m.parent), "--playtest", "mod:ok_basic:p@0,12,25", "--encounter", "900",
                        "--keys", str(keys), "--frames", str(FRAMES), "--shot-every", "6", str(shots / "f")],
                       cwd=exe.parent, capture_output=True, timeout=300)
        wide = []
        for f in shots.glob("*.bmp"):
            a = np.asarray(Image.open(f).convert("RGB")).astype(int) & 0xF8
            q = (a == INK).all(2)
            edge = np.flatnonzero(np.diff(np.r_[0, q.any(0), 0]))  # the runs of columns with it: one bot each, if apart
            for x0, x1 in edge.reshape(-1, 2):
                if 3000 < q[:, x0:x1].sum() < 4600 and x0 > 0 and x1 < q.shape[1]:
                    wide.append(int(x1 - x0))
        if len(wide) < 5:
            return f"the shoulder seen {len(wide)} times"
        if max(wide) <= 66:
            return f"cut to its box: {max(wide)} px wide at most, in {len(wide)} pictures"
        print(f"up to {max(wide)} px wide, in {len(wide)} pictures")
        return None
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    e = main(sys.argv[1])
    print(f"FAIL: {e}" if e else "PASS")
    sys.exit(bool(e))
