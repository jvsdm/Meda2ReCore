"""The Navi's bots stay together in the game's poses (platform/pc/port_mod_rig.c), as a mod bot with a rig does: the poses
push the shoulders up to 25 px aside, for the wide shoulders of Medabots 2's own bots. A mod bot on WINDCLAP's molds, each
piece a small square on its turning point: in every close-up of a Robattle, on both sides, a shoulder is as far from the
body as the molds say, and the body from the hip. Needs the Navi pack.
Usage: test_navi_hold.py <tree> [exe]"""
import json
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

BASE = "navi/windclap"
FRAMES = 4200
SLIP = {"head_0": 2.1, "right_arm_0": 2.1, "left_arm_0": 2.1}  # px: the turned pictures are drawn on whole pixels, and the
# body and the hip, 4 px apart, only have room for squares of 3
COLOURS = {"head_0": (248, 0, 248), "right_arm_0": (0, 248, 248), "left_arm_0": (248, 248, 0), "legs_0": (248, 0, 0)}
PAIRS = (("right_arm_0", "head_0"), ("left_arm_0", "head_0"), ("head_0", "legs_0"))
HALF = {"head_0": 1, "right_arm_0": 2, "left_arm_0": 2, "legs_0": 1}  # squares of 3 or 5 px
PARTS = {"right_arm": {"stats": {"technique": 0, "speciality": 0, "armor": 60, "success": 42, "power": 32}},
         "left_arm": {"stats": {"technique": 1, "speciality": 1, "armor": 60, "success": 42, "power": 32}}}


def molds(exe, tree, tmp):
    """{piece: (width, height, turning point, joint)} of the base, right and down"""
    bot = json.loads((tree / "bot_ids.json").read_text())[BASE]
    subprocess.run([str(exe), "--hidden", "--mute", "--save", str(tmp / "d.sav"), "--rig-dump", ",".join([str(bot)] * 4),
                    str(tmp / "d.json")], cwd=exe.parent, capture_output=True, timeout=120)
    d, out = json.loads((tmp / "d.json").read_text()), {}
    for part, entries in zip(("head", "right_arm", "left_arm", "legs"), d["lists"]):
        for i, e in enumerate(entries):
            m = d["navi" if e["navi"] else "core"][str(e["node"])]
            out[f"{part}_{i}"] = (m["w"], m["h"], (m["ph"], m["pv"]), (m["jh"], m["jv"]))
    return out


def middle(a, name, side):
    """the middle of the square on that half of the screen, None: not whole there"""
    n = 2 * HALF[name] + 1
    q = np.argwhere((a == COLOURS[name]).all(2))
    q = q[(q[:, 1] >= 120) == side]
    if not n * n * .8 <= len(q) <= n * n * 1.3 or (q[:, 1] % 239 == 0).any() or (np.ptp(q, 0) > 2 * n).any():
        return None
    return q.mean(0)


def main(tree):
    tree = Path(tree).resolve()
    exe = next(e for e in (tree / "build_native/medabots.exe", tree / "build_native/medabots_ja_fontes.exe")
               if e.exists()) if len(sys.argv) < 3 else Path(sys.argv[2]).resolve()
    tmp = Path(tempfile.mkdtemp(prefix="mb_navi_"))
    try:
        pieces = molds(exe, tree, tmp)
        m = make(tmp, {}, art=False, extra={"parts": PARTS})
        f = m / "bots/test_bot.json"
        j = json.loads(f.read_text(encoding="utf-8"))
        del j["rig"]
        j["base"] = BASE.split("/")[1].capitalize()
        j["palette"] = ["#000000"] + ["#%02X%02X%02X" % c for c in COLOURS.values()] + ["#101010"] * 11
        f.write_text(json.dumps(j), encoding="utf-8")
        art = m / "bots/test_bot/art"
        art.mkdir(parents=True, exist_ok=True)
        for name, (w, h, (px, py), _) in pieces.items():
            im = Image.new("RGBA", (w, h))
            if name in COLOURS:
                r = HALF[name]
                im.paste((*COLOURS[name], 255), (px - r, py - r, px + r + 1, py + r + 1))
            im.save(art / f"{name}.png")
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
        slips = {(c, side): [] for c, _ in PAIRS for side in (0, 1)}
        for f in sorted(shots.glob("*.bmp"), key=lambda f: int(f.stem.split("_")[-1])):
            a = np.asarray(Image.open(f).convert("RGB")).astype(int) & 0xF8
            if not (a[2:20, :, 2] > a[2:20, :, 0] + 20).mean() > .6:  # the sky of a close-up
                continue
            for side in (0, 1):
                at = {n: middle(a, n, side) for n in COLOURS}
                for c, on in PAIRS:
                    if at[c] is None or at[on] is None:
                        continue
                    want = np.hypot(*np.subtract(pieces[c][3], pieces[on][3]))
                    slips[c, side].append((round(abs(float(np.hypot(*(at[c] - at[on]))) - want), 1), f.name))
        seen = {f"{c} side {s + 1}": len(v) for (c, s), v in slips.items()}
        if min(seen.values()) < 5:
            return f"pieces seen too few times: {seen}"
        bad = {k: (sum(s > SLIP[k[0]] for s, _ in v), len(v), max(v)) for k, v in slips.items() if max(v)[0] > SLIP[k[0]]}
        if bad:
            return "out of their place (times, of, worst px): " + "; ".join(f"{c} side {s + 1} {v}" for (c, s), v in bad.items())
        print(f"{sum(seen.values())} pieces in their place, at most {max(max(v)[0] for v in slips.values())} px off")
        return None
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    err = main(sys.argv[1])
    print("FAIL: " + err if err else "PASS")
    sys.exit(1 if err else 0)
