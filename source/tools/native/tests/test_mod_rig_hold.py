"""A mod bot with a rig stays together (docs/MODS.md, rig). The game's poses push the shoulders and the body aside for the
wide pieces of its own bots; on another drawing they would float. Checked in every close-up of a Robattle, on both sides:
a shoulder is always as far from the middle of the body, and the body from the middle of the hip, as the rig says (they
turn on it, but do not slip); a thigh whose turning point is off its picture is never further from the hip than standing.
Usage: test_mod_rig_hold.py <tree> [exe]"""
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np
from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
from test_mod_art import check  # noqa: E402
from test_mod_rig import make  # noqa: E402

FRAMES = 4200
SLIP = 1.5  # px: the turned pictures are drawn on whole pixels
# every piece turns on its own middle: the distance between two middles does not depend on how they are turned
PIECES = {"head_0": ((7, 11), (248, 0, 248), [0, -12]), "right_arm_0": ((5, 5), (0, 248, 248), [-10, -14]),
          "left_arm_0": ((5, 5), (248, 248, 0), [10, -14]), "legs_0": ((7, 5), (248, 0, 0), [0, 2])}
RIG = {n: {"pivot": [w // 2, h // 2], "joint": j} for n, ((w, h), _, j) in PIECES.items()}
THIGH = (0, 0, 248)
RIG["legs_1"] = {"pivot": [2, -4], "joint": [6, 2]}  # 5x5, 4 px under its turning point: 4.1 px from the hip
PAIRS = (("right_arm_0", "head_0"), ("left_arm_0", "head_0"), ("head_0", "legs_0"))
# blows from near: the poses that swing the arms the most
PARTS = {"right_arm": {"stats": {"technique": 0, "speciality": 0, "armor": 60, "success": 42, "power": 32}},
         "left_arm": {"stats": {"technique": 1, "speciality": 1, "armor": 60, "success": 42, "power": 32}}}


def middle(a, name, side):
    """the middle of the piece on that half of the screen, None: not whole there"""
    (w, h), colour, _ = PIECES[name]
    q = np.argwhere((a == colour).all(2))
    q = q[(q[:, 1] >= 120) == side]
    if not w * h * .85 <= len(q) <= w * h * 1.2 or (q[:, 1] % 239 == 0).any() or (np.ptp(q, 0) > w + h).any():
        return None
    return q.mean(0)


def main(tree):
    tree = Path(tree).resolve()
    exe = next(e for e in (tree / "build_native/medabots.exe", tree / "build_native/medabots_ja_fontes.exe")
               if e.exists()) if len(sys.argv) < 3 else Path(sys.argv[2]).resolve()
    tmp = Path(tempfile.mkdtemp(prefix="mb_hold_"))
    try:
        m = make(tmp, RIG, art=False, extra={"parts": PARTS})
        art = m / "bots/test_bot/art"
        art.mkdir(parents=True)
        for name, (size, colour, _) in PIECES.items():
            Image.new("RGBA", size, (*colour, 255)).save(art / f"{name}.png")
        Image.new("RGBA", (5, 5), (*THIGH, 255)).save(art / "legs_1.png")
        rc, txt = check(exe, m)
        if rc:
            return f"refused: {txt[-300:]!r}"
        keys, opt, shots = tmp / "k.txt", tmp / "o.ini", tmp / "s"
        keys.write_text("".join(f"{f} 40\n{f + 6} 0\n{f + 20} 1\n{f + 24} 0\n" for f in range(900, FRAMES, 60)))
        opt.write_text("hd_text = 0\nwidescreen = 0\n")
        shots.mkdir()
        p = subprocess.run([str(exe), "--hidden", "--mute", "--options", str(opt), "--save", str(tmp / "a.sav"), "--mods",
                            str(m.parent), "--playtest", "mod:ok_basic:p@0,12,25", "--encounter", "900", "--keys", str(keys),
                            "--frames", str(FRAMES), "--shot-every", "3", str(shots / "f")], cwd=exe.parent,
                           capture_output=True, text=True, errors="replace", timeout=300)
        if p.returncode:
            return f"exit {p.returncode}: {p.stderr[-300:]!r}"
        far = []
        slips = {(c, side): [] for c, _ in PAIRS for side in (0, 1)}
        for f in sorted(shots.glob("*.bmp"), key=lambda f: int(f.stem.split("_")[-1])):
            a = np.asarray(Image.open(f).convert("RGB")).astype(int) & 0xF8
            if not (a[2:20, :, 2] > a[2:20, :, 0] + 20).mean() > .6:  # the sky of a close-up
                continue
            for side in (0, 1):
                hip, thigh = (np.argwhere((a == c).all(2)[:, 120 * side:120 * side + 120]) for c in (PIECES["legs_0"][1], THIGH))
                if len(hip) >= 32 and len(thigh) >= 21 and not (np.r_[hip, thigh][:, 1] % 119 == 0).any():
                    far.append((round(float(np.sqrt(((hip[:, None] - thigh[None]) ** 2).sum(2)).min()), 1), side + 1, f.name))
                at = {n: middle(a, n, side) for n in PIECES}
                for c, on in PAIRS:
                    if at[c] is None or at[on] is None:
                        continue
                    want = np.hypot(*np.subtract(PIECES[c][2], PIECES[on][2]))
                    slips[c, side].append((round(abs(float(np.hypot(*(at[c] - at[on]))) - want), 1), f.name))
        few = {k: len(v) for k, v in slips.items() if len(v) < 10}
        if few:
            return f"pieces seen too few times: {few} of { {k: len(v) for k, v in slips.items()} }"
        bad = {k: (sum(s > SLIP for s, _ in v), len(v), max(v)) for k, v in slips.items() if max(v)[0] > SLIP}
        if bad:
            return "out of their place (times, of, worst px): " + "; ".join(f"{c} side {s + 1} {v}" for (c, s), v in bad.items())
        if len(far) < 30:
            return f"thighs seen: {len(far)}"
        if max(far)[0] > 5.7:  # 4.1, and the turned pictures' whole pixels
            return f"{sum(d > 5.7 for d, *_ in far)} of {len(far)} thighs off the hip, up to {max(far)}"
        print(f"{len(far)} thighs at most {max(far)[0]} px from the hip")
        print(f"{sum(map(len, slips.values()))} pieces in their place, at most {max(max(v)[0] for v in slips.values())} px off")
        return None
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    err = main(sys.argv[1])
    print("FAIL: " + err if err else "PASS")
    sys.exit(1 if err else 0)
