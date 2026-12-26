"""The Medarot 3 actions, techniques 60-70 (EXP_M3_ACTIONS; spec ../Medabots/specs/motor/changes/003-acoes-m3.md).

Usage: py -3.12 tools/native/tests/test_m3_actions.py <tree> [exe] [case ...]
A mod with two bots: the player's ("tester") and the opponent of battle 5 ("foe"), their parts' techniques set per
case. Each turn the player picks an arm (Right on the pad is the left arm); the code writes "port: m3: ..." lines that the cases check."""
import json
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

AT, FRAMES = 800, 7000
PARTS = ("head", "right_arm", "left_arm", "legs")


def bot(name, arms, armor=200, extra=None):
    """arms: {part: {stat: value}} merged over armor; legs keep the base's."""
    parts = {k: {"stats": {"armor": armor}} for k in PARTS}
    for k, v in arms.items():
        parts[k]["stats"].update(v)
    j = {"base": 1, "names": {"en-US": {"bot": name, "head": name + " H", "right_arm": name + " R",
                                        "left_arm": name + " L", "legs": name + " G"}}, "parts": parts}
    j.update(extra or {})
    return j


def make_mod(root, tester, foe):
    mod = root / "m3_mod"
    (mod / "bots").mkdir(parents=True)
    (mod / "battles").mkdir()
    (mod / "manifest.json").write_text(json.dumps({
        "id": "m3_mod", "name": "M3", "version": "1.0", "api": 1,
        "rulesets": [{"key": "m3", "base": "navi", "bots": ["navi/arcbeetle"], "name": {"en-US": "M3"}, "description": {"en-US": "M3"},
                      "start": {"map": {"area": 2, "x": 3, "y": 3}, "player_name": "Tester",
                                "team": [{"bot": "tester", "medal": 1}]}}]}), encoding="utf-8")
    (mod / "bots/tester.json").write_text(json.dumps(tester), encoding="utf-8")
    (mod / "bots/foe.json").write_text(json.dumps(foe), encoding="utf-8")
    (mod / "battles/005.json").write_text(json.dumps({"opponents": [{"bot": "foe", "level": 5}]}), encoding="utf-8")
    return mod


def mod_check(exe, mod):
    r = subprocess.run([str(exe), "--hidden", "--mute", "--mod-check", str(mod)], cwd=exe.parent,
                       capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=120)
    return r.returncode, r.stdout + r.stderr


def battle(exe, tmp, mod, frames=FRAMES, extra=()):
    slots = tmp / "slots"
    slots.mkdir(parents=True, exist_ok=True)
    keys = tmp / "k.txt"
    # A through the opening; then each turn Medaparts > A > right (the right arm) > A, and A for the messages
    turns = [(t + d, k) for t in range(1400, frames - 400, 400) for d, k in ((0, 1), (120, 0x10), (170, 1),
                                                                            (260, 1), (330, 1))]
    keys.write_text("".join(f"{f} {k:x}\n{f + 6} 0\n" for f, k in ((1100, 1), (1150, 1), *turns)))
    r = subprocess.run([str(exe), "--hidden", "--mute", "--slots", str(slots) + "/", "--mods", str(mod.parent),
                        "--playtest", "mod:m3_mod:m3@2,3,3", "--battle", f"5@{AT}", "--keys", str(keys),
                        "--frames", str(frames), *extra],
                       cwd=exe.parent, capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=900)
    return r


def m3_lines(r):
    return re.findall(r"port: m3: (.*)", r.stderr)


RIFLE = {"technique": 2, "speciality": 2, "success": 60, "power": 30}


def case_base(exe, tmp):
    """Technique 60 passes the mod check and plays; 71 is refused."""
    t = tmp / "base"
    mod = make_mod(t / "mods", bot("Tester", {"right_arm": {"technique": 60, "speciality": 4}}),
                   bot("Foe", {k: RIFLE for k in ("head", "right_arm", "left_arm")}))
    code, out = mod_check(exe, mod)
    if code:
        return f"technique 60 refused: {out[-400:]}"
    bad = make_mod(t / "bad", bot("Tester", {"right_arm": {"technique": 71}}), bot("Foe", {}))
    code, out = mod_check(exe, bad)
    if code == 0 or "right_arm.technique 71 out of range 0-70" not in out:
        return f"technique 71 should be refused (0-70): {out[-400:]}"
    r = battle(exe, t, mod, frames=3600)
    if r.returncode or "battle 5" not in r.stderr:
        return f"battle with technique 60: exit {r.returncode}\n{r.stderr[-600:]}"
    return None


def stance_battle(exe, tmp, tech, power=20, success=10):
    arm = {"technique": tech, "speciality": 6, "power": power, "success": success}
    mod = make_mod(tmp / f"mods{tech}", bot("Tester", {"right_arm": arm, "left_arm": arm}),
                   bot("Foe", {k: RIFLE for k in ("head", "right_arm", "left_arm")}))
    return m3_lines(battle(exe, tmp / f"b{tech}", mod))


def case_stances(exe, tmp):
    """Reflect, Damage Reduction and Perfect Disable: the player arms the stance, the opponent's Rifle hits it."""
    for tech, word in ((60, "reflect"), (61, "damage reduction"), (62, "perfect disable")):
        lines = stance_battle(exe, tmp, tech)
        mine = [x for x in lines if x.startswith(word)]
        if not any(" on bot 0" in x and "failed" not in x for x in mine):
            return f"{word}: no stance worked on the player ({lines[:6]})"
        if tech == 61:
            dmg = [int(x.rsplit(" ", 1)[1]) for x in mine if "failed" not in x]
            if any(d > 30 + 10 for d in dmg):   # the Rifle's power 30 less the part's 20, a little random on top
                return f"damage reduction: damage not reduced {dmg}"
        print(f"  {word}: {len(mine)} lines, e.g. {mine[:2]}")
    # the chance: success 0 -> 50%, over enough hits some fail
    lines = stance_battle(exe, tmp / "s0", 60, success=0)
    if not any("failed" in x for x in lines):
        print(f"  reflect, success 0: no failure seen in {len(lines)} hits (50% each)")
    return None


def player_uses(exe, tmp, tech, power=40, success=20, frames=FRAMES):
    """The player's arms have technique tech; the opponent shoots Rifles."""
    arm = {"technique": tech, "speciality": 2, "power": power, "success": success}
    mod = make_mod(tmp / f"mods{tech}", bot("Tester", {"right_arm": arm, "left_arm": arm}),
                   bot("Foe", {k: RIFLE for k in ("head", "right_arm", "left_arm")}))
    return m3_lines(battle(exe, tmp / f"b{tech}", mod, frames))


def case_countdown(exe, tmp):
    """Countdown on the opponent: it runs out, and the opponent shuts down at its next action."""
    lines = player_uses(exe, tmp, 63, success=200, frames=10000)
    on = [x for x in lines if x.startswith("countdown on bot ")]
    if not on:
        return f"no countdown inflicted ({lines[:6]})"
    rec = on[0].rsplit(" ", 1)[1]
    if f"countdown over on bot {rec}" not in lines or f"bot {rec} shuts down" not in lines:
        return f"countdown on bot {rec} did not run out and shut it down ({lines[:8]})"
    print(f"  {lines[:4]}")
    return None


def case_homesick(exe, tmp):
    """Homesick (power 255, 24% a tick): the opponent turns back from its orders."""
    lines = player_uses(exe, tmp, 64, power=255, success=200, frames=10000)
    if not any(x.startswith("homesick on bot ") for x in lines):
        return f"no homesick inflicted ({lines[:6]})"
    if not any(x.startswith("homesick: bot ") and x.endswith("turns back") for x in lines):
        return f"homesick never turned the opponent back ({lines[:8]})"
    print(f"  {lines[:4]}")
    return None


def case_buff_clear(exe, tmp):
    """Buff Clear on the opponent."""
    lines = player_uses(exe, tmp, 67, success=200, frames=10000)
    if not any(x.startswith("buff clear on bot ") for x in lines):
        return f"no buff clear ({lines[:6]})"
    print(f"  {lines[:3]}")
    return None


def against(exe, tmp, tech, foe_parts, frames=10000, success=200, auto=False):
    """auto: the AI plays the team (--auto-battle), with tech on all three parts."""
    arm = {"technique": tech, "speciality": 2, "power": 40, "success": success}
    parts = {k: arm for k in (("head", "right_arm", "left_arm") if auto else ("right_arm", "left_arm"))}
    mod = make_mod(tmp / f"mods{tech}", bot("Tester", parts), bot("Foe", foe_parts))
    return m3_lines(battle(exe, tmp / f"b{tech}", mod, frames, ("--auto-battle",) if auto else ()))


SCOUT = {"technique": 36, "speciality": 4, "success": 60, "power": 40}
CONCEAL = {"technique": 37, "speciality": 4, "success": 60, "power": 40}


def case_clears(exe, tmp):
    """Scan Clear / Conceal Clear: the opponent Scouts and Conceals; the player's clear takes the bonus to 0."""
    for tech, word in ((65, "scan clear"), (66, "conceal clear")):
        lines = against(exe, tmp, tech, {"head": SCOUT, "right_arm": CONCEAL, "left_arm": SCOUT if tech == 65 else CONCEAL})
        mine = [x for x in lines if x.startswith(word)]
        if not mine:
            return f"{word}: never used ({lines[:6]})"
        if not any(" -> 0" in x and not x.endswith(" 0 -> 0") for x in mine):
            return f"{word}: never cleared a bonus ({mine[:6]})"
        print(f"  {word}: {mine[:3]}")
    return None


CNTR = {"technique": 54, "speciality": 6, "success": 60, "power": 40}


def case_stance_break(exe, tmp):
    """Stance Disable: an opponent in its CntrAttk stance has that part broken; one that only shoots: failed."""
    lines = against(exe, tmp, 68, {"head": RIFLE, "right_arm": CNTR, "left_arm": CNTR}, frames=12000,
                    auto=True)
    if not any(x.startswith("stance break on bot 3 part ") for x in lines):
        return f"stance break never broke a guarding part ({lines[:8]})"
    print(f"  guarding: {lines[:3]}")
    lines = against(exe, tmp / "b", 68, {k: RIFLE for k in ("head", "right_arm", "left_arm")}, frames=6000,
                    auto=True)
    if not lines or any(not x.startswith("stance break failed") for x in lines):
        return f"stance break on an attacker: {lines[:6]}"
    print(f"  attacking: {lines[:2]}")
    return None


SPEED = {0, 1, 2, 3, 6, 36, 11, 38}                    # Sword Hammer Rifle ChainGun Missile Scout ShotTrap BoostChrg
AILMENT = {13, 14, 15, 16, 17, 18, 19, 20, 63, 64}     # Bug Virus Thunder Freeze Wave Hold Fire Melt Countdown Homesick


def case_changes(exe, tmp):
    """SpdChange / AilChange: the parts the team's Changes turn into have a technique of the set."""
    for tech, word, allowed in ((69, "speed", SPEED), (70, "ailment", AILMENT)):
        got = []
        for run in range(3):
            lines = against(exe, tmp / f"r{run}", tech, {k: RIFLE for k in ("head", "right_arm", "left_arm")},
                            frames=8000, auto=True)
            got += [int(x.rsplit(" ", 1)[1]) for x in lines if x.startswith(f"change {tech - 69}: ")]
        if not got:
            return f"{word} change: no change made"
        if any(g not in allowed for g in got):
            return f"{word} change: techniques {got} outside {sorted(allowed)}"
        print(f"  {word}: {len(got)} changes, techniques {got}")
    return None


CASES = {"base": case_base, "changes": case_changes, "stance_break": case_stance_break, "clears": case_clears, "stances": case_stances, "countdown": case_countdown, "homesick": case_homesick,
         "buff_clear": case_buff_clear}


def main(argv):
    tree = Path(argv[0]).resolve()
    exe = Path(argv[1]).resolve() if len(argv) > 1 and argv[1].endswith(".exe") else tree / "build_native/medabots.exe"
    names = [a for a in argv[1:] if not a.endswith(".exe")] or list(CASES)
    tmp = Path(tempfile.mkdtemp(prefix="mb_m3_"))
    try:
        for n in names:
            err = CASES[n](exe, tmp)
            if err:
                return f"{n}: {err}"
            print(f"{n}: ok")
        return None
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    err = main(sys.argv[1:])
    print("FAIL: " + err if err else "PASS")
    sys.exit(1 if err else 0)
