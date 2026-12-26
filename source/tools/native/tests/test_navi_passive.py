"""The Navi's [Equip] effects on a normal part are passive (EXP_NAVI_EFFECTS): Booster, Scope, Detect, GravCtrl.

The Navi's own action text (navi_kabuto_en.gba 0x930D8): Booster "[Equip] Melee after moving / power rises", Scope
"[Equip] Shot without moving / raises success", GravCtrl "[Equip] Fixes the move AP", Detect "[Equip] Success and
power up". Outside the Medachange form such a part is never chosen and works while it is intact; a Drive with one of
them stays an action. The team plays itself (--auto-battle); the code writes "port: navi: ..." lines.

Usage: py -3.12 tools/native/tests/test_navi_passive.py <tree> [exe] [case ...]"""
import json
import re
import subprocess
import sys
import tempfile
from pathlib import Path

AT, FRAMES = 800, 10000
RIFLE = {"technique": 2, "speciality": 2, "success": 60, "power": 30}
PARTS = ("head", "right_arm", "left_arm", "legs")


WAVE = {"technique": 17, "speciality": 0, "success": 99, "power": 5}


def foe(arm=None):
    parts = {k: {"stats": {"armor": 200}} for k in PARTS}
    for k in ("head", "right_arm", "left_arm"):
        parts[k]["stats"].update(arm or RIFLE)
    parts["legs"]["stats"]["evasion"] = 0   # the team's low-success attacks still hit
    return {"base": 1, "names": {"en-US": {"bot": "Foe", "head": "Foe H", "right_arm": "Foe R", "left_arm": "Foe L",
                                           "legs": "Foe G"}}, "parts": parts}


def make_mod(root, team_bot, foe_arm=None):
    mod = root / "navi_mod"
    (mod / "bots").mkdir(parents=True)
    (mod / "battles").mkdir()
    (mod / "manifest.json").write_text(json.dumps({
        "id": "navi_mod", "name": "Navi", "version": "1.0", "api": 1,
        "rulesets": [{"key": "np", "base": "navi", "bots": [team_bot], "name": {"en-US": "NP"},
                      "description": {"en-US": "NP"},
                      "start": {"map": {"area": 2, "x": 3, "y": 3}, "player_name": "Tester",
                                "team": [{"bot": team_bot, "medal": 1}]}}]}), encoding="utf-8")
    (mod / "bots/foe.json").write_text(json.dumps(foe(foe_arm)), encoding="utf-8")
    (mod / "battles/005.json").write_text(json.dumps({"opponents": [{"bot": "foe", "level": 5}]}), encoding="utf-8")
    return mod


def battle(exe, tmp, mod):
    slots = tmp / "slots"
    slots.mkdir(parents=True, exist_ok=True)
    keys = tmp / "k.txt"
    keys.write_text("".join(f"{f} 1\n{f + 6} 0\n" for f in list(range(1100, FRAMES - 200, 60))))
    return subprocess.run([str(exe), "--hidden", "--mute", "--slots", str(slots) + "/", "--mods", str(mod.parent),
                           "--playtest", "mod:navi_mod:np@2,3,3", "--battle", f"5@{AT}", "--keys", str(keys),
                           "--frames", str(FRAMES), "--auto-battle"],
                          cwd=exe.parent, capture_output=True, text=True, encoding="utf-8", errors="replace",
                          timeout=900)


def navi_lines(exe, tmp, team_bot, foe_arm=None):
    r = battle(exe, tmp, make_mod(tmp / "mods", team_bot, foe_arm))
    if r.returncode or "battle 5" not in r.stderr:
        raise AssertionError(f"battle with {team_bot}: exit {r.returncode}\n{r.stderr[-600:]}")
    return re.findall(r"port: navi: (.*)", r.stderr)


def no_action(lines, effect, part):
    """The passive part never acts: no "effect E by bot 0 part P" line."""
    return [x for x in lines if x.startswith(f"effect {effect} by bot 0 part {part}")]


def case_detect(exe, tmp):
    """Hophop's right arm (Detect, success 24, power 11): the head's Bug gets both, the arm never acts."""
    lines = navi_lines(exe, tmp / "detect", "navi/hophop")
    if not any(x == "detect: +24 success on bot 0" for x in lines):
        return f"detect: no success bonus ({lines[:8]})"
    if not any(x == "detect: +11 damage on bot 0" for x in lines):
        return f"detect: no damage bonus ({lines[:8]})"
    if no_action(lines, 6, 1):
        return f"detect: the right arm acted ({no_action(lines, 6, 1)[:2]})"
    print(f"  detect: {len(lines)} lines, e.g. {lines[:3]}")
    return None


def case_scope(exe, tmp):
    """Ptolemy's head (Scope, success 36): its Rifle and Chain Gun get it."""
    lines = navi_lines(exe, tmp / "scope", "navi/ptolemy")
    hits = [x for x in lines if x.startswith("scope:")]
    if not any(x == "scope: +36 success on bot 0" for x in hits):
        return f"scope: no success bonus ({lines[:8]})"
    if no_action(lines, 4, 0):
        return f"scope: the head acted ({no_action(lines, 4, 0)[:2]})"
    print(f"  scope: {len(hits)} shots, e.g. {hits[:2]}")
    return None


def case_booster(exe, tmp):
    """Cameo Stag's head (Booster, power 24, no Medachange form): its melee Thunder / Freeze get it."""
    lines = navi_lines(exe, tmp / "booster", "navi/cameo_stag")
    hits = [x for x in lines if x.startswith("booster:")]
    if not any(x == "booster: +24 damage on bot 0" for x in hits):
        return f"booster: no damage bonus ({lines[:8]})"
    if no_action(lines, 3, 0):
        return f"booster: the head acted ({no_action(lines, 3, 0)[:2]})"
    print(f"  booster: {len(hits)} melee hits, e.g. {hits[:2]}")
    return None


def case_gravity(exe, tmp):
    """Hophop's left arm (GravCtrl): the bot's move delay ignores terrain, broken legs and slowing statuses; the
    opponent's Wave slows it, and the delay it would add is ignored."""
    lines = navi_lines(exe, tmp / "gravity", "navi/hophop", WAVE)
    fixed = [int(x.rsplit(" ", 1)[1].rstrip(")")) for x in lines if x.startswith("gravity: move delay fixed on bot 0")]
    if not any(fixed):
        return f"gravity: the Wave's delay was not ignored ({lines[:8]})"
    if no_action(lines, 7, 2):
        return f"gravity: the left arm acted ({no_action(lines, 7, 2)[:2]})"
    print(f"  gravity: e.g. {[x for x in lines if x.startswith('gravity')][:2]}")
    return None


CASES = {"detect": case_detect, "scope": case_scope, "booster": case_booster, "gravity": case_gravity}


def main():
    tree = Path(sys.argv[1]).resolve()
    exe = Path(sys.argv[2]).resolve() if len(sys.argv) > 2 and sys.argv[2].endswith(".exe") else \
        tree / "build_native" / "medabots.exe"
    names = [a for a in sys.argv[2:] if not a.endswith(".exe")] or list(CASES)
    bad = 0
    with tempfile.TemporaryDirectory() as td:
        for n in names:
            try:
                err = CASES[n](exe, Path(td) / n)
            except AssertionError as e:
                err = str(e)
            print(f"{n}: {'FAIL ' + err if err else 'ok'}")
            bad += bool(err)
    print("FAIL" if bad else "PASS")
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
