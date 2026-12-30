"""A mod bot's own turning points (docs/MODS.md, pivots): moving a piece's pivot leaves the standing Medabot of the
Medaparts screen as it was and changes the pictures of its moves in a Robattle, the bot being on both sides; a piece
the base does not have, a number out of range and a list that is not [right, down] are refused by --mod-check. Also: the
start's team takes a mod bot's Medal by name; and a mod bot's own forearms stay on their elbows on both sides (Rokusho has
a forearm drawn for the other side alone): a mark at the elbow of the upper arm and one on the forearm's turning point
are together in every picture of the Robattle. Usage: test_mod_pivots.py <tree>"""
import json
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

import cv2
import numpy as np
from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
from test_mod_art import check  # noqa: E402
from test_mod_palette import FIX  # noqa: E402

# Rokusho's arms: piece, size, the mark's place (the elbow: the forearm's pivot; on the upper arm, its pivot + the
# forearm's joint), half its size, colour
ELBOWS = (("right_arm_0", 17, 27, 3, (0, 255, 255)), ("left_arm_0", 10, 25, 3, (0, 255, 255)),
          ("right_arm_1", 17, 4, 1, (255, 0, 255)), ("left_arm_1", 7, 4, 1, (255, 0, 255)))
EMPTY = {"head_0": 16, "head_1": 32, "legs_0": 16, "legs_1": 16, "legs_2": 32, "legs_3": 16, "legs_4": 32}
PIVOTS = {"head_1": [0, 6], "right_arm_1": [3, -5], "left_arm_1": [-4, 6], "legs_2": [2, 5]}
FRAMES = 6000


def marks(m):
    """The mod's bot drawn as four marks at its elbows and nothing else."""
    art = m / "bots/test_bot/art"
    art.mkdir(parents=True)
    for name, size in EMPTY.items():
        Image.new("RGBA", (size, size)).save(art / f"{name}.png")
    for name, x, y, r, colour in ELBOWS:
        im = Image.new("RGBA", (32, 32))
        im.paste((*colour, 255), (x - r, y - r, x + r + 1, y + r + 1))
        im.save(art / f"{name}.png")
    f = m / "bots/test_bot.json"
    j = json.loads(f.read_text(encoding="utf-8"))
    j["palette"][2] = "#00FFFF"
    f.write_text(json.dumps(j), encoding="utf-8")


def apart(shot):
    """[(side, px)] of each forearm mark of a picture: how far the nearest elbow mark is (99 none)"""
    a = np.asarray(Image.open(shot).convert("RGB")).astype(int)
    pink = ((a[..., 0] > 240) & (a[..., 1] < 8) & (a[..., 2] > 240)).astype(np.uint8)
    cyan = ((a[..., 0] < 8) & (a[..., 1] > 240) & (a[..., 2] > 240)).astype(np.uint8)
    n, _, stat, at = cv2.connectedComponentsWithStats(pink)
    yy, xx = np.nonzero(cyan)
    return [(int(at[i][0] >= 120), float(np.hypot(yy - at[i][1], xx - at[i][0]).min()) if len(yy) else 99.0)
            for i in range(1, n) if stat[i][4] >= 6]


def main(tree):
    tree = Path(tree).resolve()
    exe = next(e for e in (tree / "build_native/medabots.exe", tree / "build_native/medabots_ja_fontes.exe")
               if e.exists()) if len(sys.argv) < 3 else Path(sys.argv[2]).resolve()
    tmp = Path(tempfile.mkdtemp(prefix="mb_piv_"))
    try:
        def mod(name, pivots):
            m = tmp / name / "ok_basic"
            shutil.copytree(FIX / "ok_basic", m)
            man = json.loads((m / "manifest.json").read_text(encoding="utf-8"))
            man["rulesets"] = [{"key": "p", "base": "2core", "name": {"en-US": "PIVOTS"},
                                "description": {"en-US": "PIVOTS"}, "bots": ["binario/headscissors"],
                                "start": {"map": {"area": 0, "x": 12, "y": 25, "dir": "south"}, "player_name": "Ikki",
                                          "team": [{"bot": "test_bot", "medal": "kuwagata"}]}}]
            (m / "manifest.json").write_text(json.dumps(man), encoding="utf-8")
            f = m / "bots/test_bot.json"
            j = json.loads(f.read_text(encoding="utf-8"))
            j["base"] = "Rokusho"
            j.pop("shop", None)
            j["encounters"] = [{"area": 0, "chance": 100, "level": 8}]
            if pivots is not None:
                j["pivots"] = pivots
            f.write_text(json.dumps(j), encoding="utf-8")
            return m

        for name, piv, want in (("piece", {"head_7": [1, 1]}, "pivots.head_7: the base's head has"),
                                ("part", {"arm_0": [1, 1]}, "pivots.arm_0: the name is <part>_<n>"),
                                ("range", {"head_0": [40, 0]}, "pivots.head_0 must be [right, down]"),
                                ("list", {"head_0": 3}, "pivots.head_0 must be [right, down]")):
            rc, txt = check(exe, mod(name, piv))
            if not rc or want not in txt:
                return f"{name}: rc {rc}, {txt[-300:]!r} (want {want!r})"
        keys = tmp / "k.txt"
        keys.write_text("".join(f"{f} 40\n{f + 6} 0\n{f + 20} 1\n{f + 24} 0\n" for f in range(900, FRAMES, 60)))
        opt = tmp / "o.ini"
        opt.write_text("hd_text = 0\nwidescreen = 0\n")
        runs = {}
        for tag, piv in (("plain", None), ("pivots", PIVOTS), ("marks", None)):
            m = mod(tag, piv)
            if tag == "marks":
                marks(m)
            rc, txt = check(exe, m)
            if rc:
                return f"{tag} refused: {txt[-300:]!r}"
            (tmp / f"s_{tag}").mkdir()
            runs[tag] = subprocess.Popen(
                [str(exe), "--hidden", "--mute", "--options", str(opt), "--save", str(tmp / f"{tag}.sav"), "--mods",
                 str(m.parent), "--playtest", "mod:ok_basic:p@0,12,25", "--encounter", "900", "--keys", str(keys),
                 "--frames", str(FRAMES), "--shot-every", "20", str(tmp / f"s_{tag}/f")], cwd=exe.parent,
                stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        for tag, p in runs.items():
            if p.wait(600):
                return f"run {tag}: exit {p.returncode}"
        got = [(side, d, f.name) for f in (tmp / "s_marks").glob("*.bmp") for side, d in apart(f)]
        for side in (0, 1):
            here = [g for g in got if g[0] == side]
            far = [g for g in here if g[1] > 6]
            if len(here) < 20 or far:
                return f"elbows, side {side + 1}: {len(far)} of {len(here)} forearms off, e.g. {far[:3]}"
        shots = {t: {f.name.split("_")[-1]: f.read_bytes() for f in (tmp / f"s_{t}").glob("*.bmp")} for t in runs}
        same = {n for n in shots["plain"] if shots["plain"][n] == shots["pivots"].get(n)}
        still = [n for n in shots["plain"] if 1200 <= int(n[:-4]) <= 1300]
        if not still or not set(still) <= same:
            return f"the standing Medabot changed: {len(set(still) - same)} of {len(still)} pictures"
        moved = len(shots["plain"]) - len(same)
        if moved < 10:
            return f"the moves are the same: {moved} of {len(shots['plain'])} pictures differ"
        print(f"standing the same, {moved} of {len(shots['plain'])} pictures of the Robattle differ; {len(got)} forearms on "
              "their elbows; 4 refused")
        return None
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    err = main(sys.argv[1])
    print("FAIL: " + err if err else "PASS")
    sys.exit(1 if err else 0)
