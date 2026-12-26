"""The AI takes the Medachange (src/battle/battle_bots.c ai_takes_medachange): an opponent whose gauge is full transforms,
by the player's own way (Charge MF of the MF cross), and stays in its form.

Usage: py -3.12 tools/native/tests/test_ai_medachange.py <tree>
Battle 5 against a mod's bot with a medachange: --medachange 3@F keeps the opponent's gauge full until it transforms, and
the log says when a battle bot takes its form or leaves it. A bot with no medachange never does, nor a lone one whose
form only guards, nor one of the game's Navi bots this early in the story (opponents have no Medaforce before Medabot
Island either)."""
import json
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

AT, MC_AT, FRAMES = 800, 1400, 9000
NAVI_BOT = "navi/arcbeetle_dash"  # one of the game's bots with a form


def make_mod(root, opponent, medachange):
    mod = root / "ai_mod"
    (mod / "bots").mkdir(parents=True)
    (mod / "battles").mkdir()
    (mod / "manifest.json").write_text(json.dumps({
        "id": "ai_mod", "name": "AI", "version": "1.0", "api": 1,
        "rulesets": [{"key": "ai", "base": "navi", "bots": ["navi/arcbeetle"],
                      "name": {"en-US": "AI"}, "description": {"en-US": "AI"},
                      "start": {"map": {"area": 2, "x": 3, "y": 3}, "player_name": "Tester",
                                "team": [{"bot": "starfinch", "medal": 1}]}}]}), encoding="utf-8")
    bot = {"base": 1, "names": {"en-US": {"bot": "Starfinch", "head": "Star Head", "right_arm": "Star Arm",
                                          "left_arm": "Star Arm", "legs": "Star Legs"}},
           "parts": {k: {"stats": {"armor": 250}} for k in ("head", "right_arm", "left_arm", "legs")}}
    if medachange:
        bot["medachange"] = {"form": 1}  # its own Drives: a guard for teammates and two traps
        if medachange == "attack":
            bot["medachange"]["drives"] = {k: {"technique": 2, "type": 2, "success": 60, "power": 30, "effect": 0}
                                           for k in "abc"}
        elif medachange == "guard":
            bot["medachange"]["drives"] = {k: {"technique": 29} for k in "abc"}  # Half Block: needs a teammate
    (mod / "bots/starfinch.json").write_text(json.dumps(bot), encoding="utf-8")
    (mod / "battles/005.json").write_text(json.dumps({"opponents": [{"bot": opponent, "level": 5}]}),
                                          encoding="utf-8")
    return mod


def battle(exe, tmp, mods_dir, extra=()):
    slots = tmp / "slots"
    slots.mkdir()
    keys = tmp / "k.txt"
    # A through the opening; then each turn Medaparts > A > right (the right arm) > A, and A for the messages
    turns = [(t + d, k) for t in range(1400, FRAMES - 400, 400) for d, k in ((0, 1), (120, 0x10), (170, 1),
                                                                            (260, 1), (330, 1))]
    keys.write_text("".join(f"{f} {k:x}\n{f + 6} 0\n" for f, k in ((1100, 1), (1150, 1), *turns)))
    r = subprocess.run([str(exe), "--hidden", "--mute", "--slots", str(slots) + "/", "--mods", str(mods_dir),
                        "--playtest", "mod:ai_mod:ai@2,3,3", "--battle", f"5@{AT}", "--medachange", f"3@{MC_AT}",
                        "--keys", str(keys), "--frames", str(FRAMES), *extra],
                       cwd=exe.parent, capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=600)
    return r, re.findall(r"frame (\d+): battle bot (\d) (takes|leaves) its form", r.stderr)


def main(tree):
    exe = Path(tree).resolve() / "build_native/medabots.exe"
    tmp = Path(tempfile.mkdtemp(prefix="mb_aimc_"))
    try:
        for name, opponent, medachange in (("own", "starfinch", "attack"), ("none", "starfinch", None), ("guard", "starfinch", "guard"),
                                           ("early", NAVI_BOT, "attack")):
            t = tmp / name
            r, forms = battle(exe, t, make_mod(t / "mods", opponent, medachange).parent)
            if name == "early" and not re.search(r"form [1-9]\d*, mod form 0, can 1", r.stderr):
                return f"early: {NAVI_BOT} should be able to take its form: {r.stderr[-600:]}"
            forms = [(f, w) for f, b, w in forms if b == "3"]  # the opponent's
            if r.returncode or "Medachange asked for battle bot 3" not in r.stderr:
                return f"{name}: exit {r.returncode}\n{r.stderr[-600:]}"
            if name == "own" and [w for _, w in forms[:1]] != ["takes"]:
                return f"the opponent should take its form: {forms}"
            if name != "own" and forms:
                return f"{name}: the opponent should not take a form: {forms}"
            if forms:
                print(f"the opponent takes its form at frame {forms[0][0]}")
        return None
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    err = main(sys.argv[1])
    print("FAIL: " + err if err else "PASS")
    sys.exit(1 if err else 0)
