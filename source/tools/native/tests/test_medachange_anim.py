"""The Medachange seen in the attack's scene (platform/pc/port_form_anim.c,
docs/superpowers/specs/2026-12-30-medachange-animacao-design.md), under "medachange": "drive". It writes
"port: navi: form bot N on|off, move K, at F" as the look is swapped and "port: navi: form event W A at F" for the commands
of the move's script (0 begins, 1 pose, 2 dash, 3 camera, 4 home, 5 leap).

The move of the action that changes must run as the next one does: a NAPALM once left 15 frames early and flew under its
target.

Usage: py -3.12 tools/native/tests/test_medachange_anim.py <tree> [exe] [case ...]"""
import re
import shutil
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import test_medachange_drive as D

NAPALM = dict(technique=7, type=3)
SWORD = dict(technique=0, type=1)
KINDS = {100: 2, 101: 3, 102: 0, 103: 4, 104: 1, 105: 1, 106: 4}  # leg type: movement
GAUGE = [f"0 mf 80@{f}" for f in range(1350, 6000, 150)]


def acts(log):
    """The scenes with a form's lines: [(on/off or None, movement, [(event, frames from the first)])]"""
    out = []
    for m in re.finditer(r"port: navi: form (?:event (\d+ \d+)|bot \d (on|off), move (\d+),) at (\d+)", log):
        if m[1] == "0 0":
            out.append([None, None, []])
        elif out and m[2]:
            out[-1][:2] = m[2], int(m[3])
        elif out:
            out[-1][2].append((m[1], int(m[4])))
    return [(a, b, [(e, f - ev[0][1]) for e, f in ev]) for a, b, ev in out if ev]


def two_turns(exe, tmp, form, second=None, **kw):
    """Changes with Drive A, then second(frame of the next command ring), by default Drive A again."""
    second = second or (lambda t: D.parts(t, D.UP))
    keys, log = D.mc(D.MENU, D.UP) + D.messages(1800, 6000), []
    mod = D.make_mod(tmp, form=form, **kw)
    D.play(exe, tmp, mod, keys, GAUGE, 6000, log=log)
    rings = [int(f) for f in re.findall(r"frame (\d+): command ring of battle bot 0", log[0]) if int(f) > 2100]
    if not rings:
        raise AssertionError(f"no second command ring: {log[0][-600:]}")
    t = rings[0] + 10
    keys = [k for k in keys if k[0] < t - 20] + second(t) + D.messages(t + 300, t + 2200)
    D.play(exe, tmp, mod, keys, GAUGE, t + 2200, log=log)
    return log[1]


def same_move(log):
    a = acts(log)
    i = next((k for k, x in enumerate(a) if x[0] == "on"), None)
    if i is None:
        return f"no change seen: {a}"
    first = a[i][2]
    later = [x[2] for x in a[i + 1:] if x[0] is None and x[2][0][0] == first[0][0]]
    if not later:
        return f"the move was not seen again: {a}"
    # the last interval (home) depends on hit, miss or dodge: up to it they are the same
    if first[:-1] != later[0][:-1]:
        return f"the move runs otherwise after the change: {first}, then {later[0]}"
    print(f"  {first}")
    return None


def case_napalm(exe, tmp):
    return same_move(two_turns(exe, tmp, D.drives(0, 0, 0, **NAPALM)))


def case_sword(exe, tmp):
    return same_move(two_turns(exe, tmp, D.drives(0, 0, 0, **SWORD)))


def case_foe(exe, tmp):
    log = []
    D.play(exe, tmp, D.make_mod(tmp, foe=D.drives(0, 80, 80, **NAPALM)), D.messages(D.MENU, 14000, 50),
           [f"3 mf 30@{f}" for f in range(900, 14000, 50)], frames=14000, log=log)
    return same_move(log[0])


def case_legs(exe, tmp):
    """The movement is the leg type's, the mod's own if it gives one."""
    def one(t):
        log = []
        form = {**D.drives(), "legs": {"leg_type": t}}
        D.play(exe, tmp / str(t), D.make_mod(tmp / str(t), form=form), D.mc(D.MENU, D.UP) + D.messages(1800, 2700),
               GAUGE[:1], 2700, log=log)
        return [x[:2] for x in acts(log[0]) if x[0]]
    for t, k in KINDS.items():
        got = one(t)
        if got != [("on", k)]:
            return f"leg type {t}: {got}, want movement {k}"
    return None


def case_back(exe, tmp):
    """Change back: seen too, before the part's move."""
    a = [x for x in acts(two_turns(exe, tmp, D.drives(), lambda t: D.mc(t, D.RIGHT))) if x[0]]
    if [x[0] for x in a] != ["on", "off"]:
        return f"{a}"
    return None if a[1][2][1][1] == a[0][2][1][1] else f"the same shot, other times: {a}"


def case_scene_off(exe, tmp):
    """Close-ups off: no scene, no change to see, and the battle goes on."""
    log = []
    got = D.play(exe, tmp, D.make_mod(tmp), D.mc(D.MENU, D.UP) + D.messages(1800, 5000), GAUGE, 5000, ("--scene-off",), log)
    if "form bot" in log[0]:
        return "a change was shown"
    if not [f for f in re.findall(r"frame (\d+): command ring of battle bot 0", log[0]) if int(f) > 1800]:
        return "no second turn"
    return D.expect(got, [r"^medachange bot 0 on, action 1", r"^drive bot 0 action 1 "])


def case_gauge(exe, tmp):
    """The game's own rule: the Medachange is an action of its own, as it was."""
    log = []
    keys = [(D.MENU, D.RIGHT), (D.MENU + 40, D.A), (D.MENU + 130, D.A)] + D.messages(1700, 6000)
    D.play(exe, tmp, D.make_mod(tmp, "gauge"), keys, GAUGE, 6000, log=log)
    return "lines of the animation" if "navi: form" in log[0] else None


CASES = {n[5:]: f for n, f in list(globals().items()) if n.startswith("case_")}


def main(argv):
    exe = Path(argv[0]).resolve() / "build_native/medabots.exe"
    rest = argv[1:]
    if rest and rest[0] not in CASES:
        exe = Path(rest.pop(0)).resolve()
    tmp = Path(tempfile.mkdtemp(prefix="mb_fa_"))

    def one(n):
        try:
            return n, CASES[n](exe, tmp / n)
        except AssertionError as e:
            return n, str(e)
    try:
        with ThreadPoolExecutor(3) as ex:
            res = list(ex.map(one, rest or CASES))
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
    for n, e in res:
        print(f"{n}: {'FAIL ' + e if e else 'ok'}")
    return any(e for _, e in res)


if __name__ == "__main__":
    bad = main(sys.argv[1:])
    print("FAIL" if bad else "PASS")
    sys.exit(1 if bad else 0)
