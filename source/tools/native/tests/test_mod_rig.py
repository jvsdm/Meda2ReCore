"""A mod bot with a skeleton of its own (docs/MODS.md, rig): pictures of any size and any colours, hanging where the bot's
file says. Checked: the head, a picture of 720 colours and 40x36 px, stands on the Medaparts screen colour by colour; in a
Robattle with the bot on both sides the left one shows the head's picture and the right one its side2; each forearm stays
on its elbow through every move, on both sides, with joints the base does not have; a start's "parts" gives the mod's own
bot. Refused by --mod-check: a piece the base does not have, a joint that is no pair, an unknown key, a depth out of range,
pivots besides the rig, a rig with no pictures, a picture past 128 px, a start part that is no bot.
Usage: test_mod_rig.py <tree> [exe]"""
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
from test_mod_palette import FIX  # noqa: E402
from test_mod_pivots import apart  # noqa: E402

FRAMES = 4800
W, H = 40, 36
HEAD = np.zeros((H, W, 4), np.uint8)  # red 0-31 and green 0-31 at 5 bits, blue 0: no other thing of the screens
HEAD[..., 0] = (np.arange(W) % 20 + 12) * 8
HEAD[..., 1] = (np.arange(H)[:, None] // 2) * 8
HEAD[..., 2] = (np.arange(W) // 20 * 8)
HEAD[..., 3] = 255
SIDE2 = (248, 0, 128)
RIG = {
    "head_1": {"pivot": [20, 34], "joint": [0, -8], "depth": 30, "side2": {"pivot": [20, 34]}},
    "right_arm_0": {"pivot": [10, 3], "joint": [-16, 0]}, "right_arm_1": {"pivot": [4, 4], "joint": [-3, 21], "depth": -30},
    "left_arm_0": {"pivot": [3, 3], "joint": [16, 0]}, "left_arm_1": {"pivot": [4, 4], "joint": [5, 19], "depth": -30},
}


def draw(art, wrong_size=False):
    art.mkdir(parents=True)
    Image.fromarray(HEAD).save(art / "head_1.png")
    im = Image.new("RGBA", (W, H), (*SIDE2, 255))
    im.save(art / "head_1_side2.png")
    for arm in ("right_arm", "left_arm"):  # cyan where the elbow is, magenta on the forearm's turning point
        px, py = RIG[arm + "_0"]["pivot"]
        jx, jy = RIG[arm + "_1"]["joint"]
        im = Image.new("RGBA", (24, 32))
        im.paste((0, 255, 255, 255), (px + jx - 3, py + jy - 3, px + jx + 4, py + jy + 4))
        im.save(art / f"{arm}_0.png")
        im = Image.new("RGBA", (9, 9))
        im.paste((255, 0, 255, 255), (3, 3, 6, 6))
        im.save(art / f"{arm}_1.png")
    if wrong_size:
        Image.new("RGBA", (130, 8), (255, 0, 0, 255)).save(art / "head_0.png")


def make(at, rig, art=True, extra=None, parts=("test_bot", "test_bot/head"), wrong_size=False):
    m = at / "ok_basic"
    shutil.copytree(FIX / "ok_basic", m)
    man = json.loads((m / "manifest.json").read_text(encoding="utf-8"))
    man["rulesets"] = [{"key": "p", "base": "2core", "name": {"en-US": "RIG"}, "description": {"en-US": "RIG"},
                        "bots": ["binario/headscissors"],
                        "start": {"map": {"area": 0, "x": 12, "y": 25, "dir": "south"}, "player_name": "Ikki",
                                  "team": [{"bot": "test_bot", "medal": "kuwagata"}], "parts": list(parts)}}]
    (m / "manifest.json").write_text(json.dumps(man), encoding="utf-8")
    f = m / "bots/test_bot.json"
    j = json.loads(f.read_text(encoding="utf-8"))
    j["base"] = "Rokusho"
    j.pop("shop", None)
    j["encounters"] = [{"area": 0, "chance": 100, "level": 8}]
    j["rig"] = rig
    j["palette"] = ["#000000"] + ["#%02X%02X%02X" % (v, v, v) for v in range(16, 256, 16)]  # the mini: no mark's colour
    j.update(extra or {})
    f.write_text(json.dumps(j), encoding="utf-8")
    if art:
        draw(m / "bots/test_bot/art", wrong_size)
    return m


def five(a):
    return (a.astype(int) >> 3) @ [1, 32, 1024]


def main(tree):
    tree = Path(tree).resolve()
    exe = next(e for e in (tree / "build_native/medabots.exe", tree / "build_native/medabots_ja_fontes.exe")
               if e.exists()) if len(sys.argv) < 3 else Path(sys.argv[2]).resolve()
    tmp = Path(tempfile.mkdtemp(prefix="mb_rig_"))
    try:
        bad = (("piece", {"rig": {"head_7": {}}}, "rig.head_7: the base's head has"),
               ("pair", {"rig": {"head_1": {"joint": 3}}}, "rig.head_1.joint must be [right, down]"),
               ("key", {"rig": {"head_1": {"joints": [1, 1]}}}, "rig.head_1.joints: a piece has pivot, joint, depth"),
               ("depth", {"rig": {"head_1": {"depth": 99}}}, "rig.head_1.depth must be a whole number from -40 to 40"),
               ("both", {"rig": RIG, "extra": {"pivots": {"head_1": [1, 1]}}}, "a bot with a rig has its pivots there"),
               ("bare", {"rig": RIG, "art": False}, "a bot with a rig needs its pictures"),
               ("big", {"rig": RIG, "wrong_size": True}, "head_0.png: at most 128x128, is 130x8"),
               ("parts", {"rig": RIG, "parts": ["nobody"]}, 'start.parts[0]: "nobody" is not a bot'))
        for name, kw, want in bad:
            rc, txt = check(exe, make(tmp / name, **kw))
            if not rc or want not in txt:
                return f"{name}: rc {rc}, {txt[-300:]!r} (want {want!r})"
        m = make(tmp / "ok", RIG)
        rc, txt = check(exe, m)
        if rc or "parts 2" not in txt:
            return f"refused: {txt[-300:]!r}"
        keys, opt, shots = tmp / "k.txt", tmp / "o.ini", tmp / "s"
        keys.write_text("".join(f"{f} 40\n{f + 6} 0\n{f + 20} 1\n{f + 24} 0\n" for f in range(900, FRAMES, 60)))
        opt.write_text("hd_text = 0\nwidescreen = 0\n")
        shots.mkdir()
        p = subprocess.run([str(exe), "--hidden", "--mute", "--options", str(opt), "--save", str(tmp / "a.sav"), "--mods",
                            str(m.parent), "--playtest", "mod:ok_basic:p@0,12,25", "--encounter", "900", "--keys", str(keys),
                            "--frames", str(FRAMES), "--shot-every", "20", str(shots / "f")], cwd=exe.parent,
                           capture_output=True, text=True, errors="replace", timeout=300)
        if p.returncode:
            return f"exit {p.returncode}: {p.stderr[-300:]!r}"
        if "has no slot" in p.stderr:
            return f"start.parts: {p.stderr[-300:]!r}"
        files = sorted(shots.glob("*.bmp"))
        pics = {f: np.asarray(Image.open(f).convert("RGB")) for f in files}
        want, good = five(HEAD[..., :3]), 0
        for f in files:  # the Medaparts screen
            if not 1200 <= int(f.stem.split("_")[-1]) <= 1300:
                continue
            a = five(pics[f])
            good = max([good, *(float((a[y:y + H, x:x + W] == want).mean()) for y, x in np.argwhere(a == want[0, 0])
                                if y + H <= 160 and x + W <= 240)])
        if good < 1:
            return f"the standing head: {good:.3f} of its pixels have their colour"
        left = right = 0
        for f in files[66:]:  # the close-ups: each side its picture
            a = five(pics[f])
            two = a == five(np.array(SIDE2))
            one = np.isin(a, want.ravel()) & (pics[f][..., 1] < 80) & (pics[f][..., 2] < 16)
            left += one[:, :120].sum() > 200
            right += two[:, 120:].sum() > 700
        if not left or not right:
            return f"close-ups: the picture on the left in {left}, side2 on the right in {right}"
        got = [(side, d, f.name) for f in files for side, d in apart(f)]
        for side in (0, 1):
            here = [g for g in got if g[0] == side]
            far = [g for g in here if g[1] > 5]
            if len(here) < 10 or far:
                return f"elbows, side {side + 1}: {len(far)} of {len(here)} forearms off, e.g. {far[:3]}"
        print(f"standing head exact ({W}x{H}, {len(np.unique(want))} colours); left {left}, right {right} close-ups; "
              f"{len(got)} forearms on their elbows; {len(bad)} refused")
        return None
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    err = main(sys.argv[1])
    print("FAIL: " + err if err else "PASS")
    sys.exit(1 if err else 0)
