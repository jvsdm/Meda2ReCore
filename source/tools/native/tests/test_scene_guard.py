"""SCENE OFF (Robattle without close-ups): a Medabot that jumps in front of another one (Defence, Full Block, Half Block)
goes back to its own lane, on both sides, also when the hit breaks its part. The field's damage number and break ring took
the sprites its place was kept in: it ran along the top of the screen and could not be aimed at (reported in Expanded 0.5).
Usage: test_scene_guard.py <tree> [exe]"""
import json
import re
import shutil
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

SHIELDS = {p: {"stats": {"technique": t, "speciality": 4, "armor": a, "success": 60, "power": 40}}  # the arms break
           for p, t, a in (("head", 0x1C, 250), ("right_arm", 0x1B, 40), ("left_arm", 0x1D, 40))}
SHIELDS["legs"] = {"stats": {"armor": 250}}
SWORDS = {p: {"stats": {"technique": 0, "speciality": 0, "armor": 250, "success": 90, "power": 45}}
          for p in ("head", "right_arm", "left_arm")}
FRAMES = 9000


def bot(base, name, parts):
    return {"base": base, "names": {"en-US": {"bot": name, "head": "H", "right_arm": "R", "left_arm": "L", "legs": "G"}},
            "parts": parts}


def fight(exe, tmp, tag, mine, theirs):
    """[(guard's record, from, back at)] of a Robattle"""
    m = tmp / f"mods_{tag}" / "sg"
    (m / "bots").mkdir(parents=True)
    (m / "battles").mkdir()
    (m / "bots/shield.json").write_text(json.dumps(bot(7, "SHIELD", SHIELDS)))
    (m / "bots/sword.json").write_text(json.dumps(bot(1, "SWORD", SWORDS)))
    (m / "manifest.json").write_text(json.dumps({
        "id": "sg", "name": "Guard", "version": "1.0", "api": 1,
        "rulesets": [{"key": "sg", "base": "none", "name": {"en-US": "SG"}, "description": {"en-US": "Guard"},
                      "start": {"map": {"area": 2, "x": 3, "y": 3}, "player_name": "Tester",
                                "team": [{"bot": b, "medal": i + 1} for i, b in enumerate(mine)]}}]}))
    (m / "battles/250.json").write_text(json.dumps({"message": 4, "opponents": [{"bot": b, "level": 20} for b in theirs]}))
    keys = tmp / f"{tag}.txt"
    keys.write_text("".join(f"{f} 1\n{f + 4} 0\n" for f in range(900, FRAMES, 30)))
    slots = tmp / f"slots_{tag}"
    slots.mkdir()
    r = subprocess.run([str(exe), "--hidden", "--mute", "--slots", f"{slots}/", "--mods", str(m.parent), "--playtest",
                        "mod:sg:sg@2,3,3", "--battle", "250@800", "--auto-battle", "--scene-off", "--keys", str(keys),
                        "--frames", str(FRAMES)], cwd=exe.parent, capture_output=True, text=True, errors="replace", timeout=300)
    if r.returncode:
        raise RuntimeError(f"exit {r.returncode}: {(r.stdout + r.stderr)[-400:]}")
    return [(int(a), (int(b), int(c)), (int(d), int(e))) for a, b, c, d, e in
            re.findall(r"guard (\d) from (-?\d+),(-?\d+) back at (-?\d+),(-?\d+)", r.stderr)]


def main(tree):
    tree = Path(tree).resolve()
    exe = next(e for e in (tree / "build_native/medabots.exe", tree / "build_native/medabots_ja_fontes.exe")
               if e.exists()) if len(sys.argv) < 3 else Path(sys.argv[2]).resolve()
    tmp = Path(tempfile.mkdtemp(prefix="mb_guard_"))
    try:
        teams = (["sword", "shield", "shield"], ["shield", "sword", "shield"])
        with ThreadPoolExecutor(2) as ex:
            seen = sum(ex.map(lambda k: fight(exe, tmp, k, teams[k], teams[k]), (0, 1)), [])
        for side in (0, 1):
            if sum(g // 3 == side for g, *_ in seen) < 2:
                return f"too few guards on side {side + 1}: {seen}"
        bad = [s for s in seen if s[1] != s[2]]
        if bad:
            return f"{len(bad)} of {len(seen)} guards not back in their place (record, from, back at): {bad[:6]}"
        print(f"{len(seen)} guards, all back in their place")
        return None
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    err = main(sys.argv[1])
    print("FAIL: " + err if err else "PASS")
    sys.exit(1 if err else 0)
