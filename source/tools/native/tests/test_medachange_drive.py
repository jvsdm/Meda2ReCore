"""Medachange paid by the Drive (EXP_MEDACHANGE_DRIVE, docs/superpowers/specs/2026-12-29-medachange-drive-mf-design.md):
a mod's ruleset with "medachange": "drive". The player's Medabot goes through the real menus with keys (MF cross,
Medachange, a Drive); --battle-set puts the gauge, an armour or Force Bind where the case needs it. The code writes
"port: navi: medachange ..." and "port: navi: drive ..." lines.

Usage: py -3.12 tools/native/tests/test_medachange_drive.py <tree> [exe] [case ...]"""
import json
import re
import shutil
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

AT = 800
SHOT = {"technique": 2, "type": 2, "success": 60, "power": 20, "effect": 0}
PARTS = ("head", "right_arm", "left_arm", "legs")
A, B, RIGHT, LEFT, UP, DOWN = 1, 2, 0x10, 0x20, 0x40, 0x80
MENU = 1400        # the first command ring is open by then


def bot(name, form=None, armor=200):
    parts = {k: {"stats": {"armor": armor}} for k in PARTS}
    for k in PARTS[:3]:
        parts[k]["stats"].update(technique=2, speciality=2, success=60, power=10)
    parts["legs"]["stats"]["evasion"] = 0
    j = {"base": 1, "names": {"en-US": {"bot": name, "head": name + " H", "right_arm": name + " R",
                                        "left_arm": name + " L", "legs": name + " G"}}, "parts": parts}
    if form:
        j["medachange"] = form
    return j


def drives(a=0, b=40, c=60, **kw):
    return {"form": 1, "drives": {k: {**SHOT, "mf": v, **kw} for k, v in (("a", a), ("b", b), ("c", c))}}


def make_mod(root, rule="drive", form=None, foe=None, bots=True, ally="ally"):
    mod = root / "mods" / "mf_mod"
    (mod / "bots").mkdir(parents=True)
    (mod / "battles").mkdir()
    rs = {"key": "mf", "base": "navi", "name": {"en-US": "MF"}, "description": {"en-US": "MF"},
          "start": {"map": {"area": 2, "x": 3, "y": 3}, "player_name": "Tester", "team": [{"bot": ally, "medal": 1}]}}
    if bots:
        rs["bots"] = ["navi/arcbeetle"]
    if rule is not None:
        rs["medachange"] = rule
    (mod / "manifest.json").write_text(json.dumps({"id": "mf_mod", "name": "MF", "version": "1.0", "api": 1,
                                                   "rulesets": [rs]}), encoding="utf-8")
    (mod / "bots/ally.json").write_text(json.dumps(bot("Ally", form or drives())), encoding="utf-8")
    (mod / "bots/foe.json").write_text(json.dumps(bot("Foe", foe)), encoding="utf-8")
    (mod / "battles/005.json").write_text(json.dumps({"opponents": [{"bot": "foe", "level": 5}]}), encoding="utf-8")
    return mod


def mc(t, part):
    """Ring > MF > Medachange (or Change back) > a part's place in the cross, from frame t."""
    return [(t, RIGHT), (t + 40, A), (t + 130, A), (t + 210, part), (t + 230, A)]


def parts(t, part):
    return [(t, A), (t + 100, part), (t + 120, A)]


def play(exe, tmp, mod, keys, sets=(), frames=4000, extra=(), log=None):
    slots = tmp / "slots"
    slots.mkdir(parents=True, exist_ok=True)
    k = tmp / "k.txt"
    k.write_text("".join(f"{f} {v:x}\n{f + 6} 0\n" for f, v in sorted([(1100, A), (1150, A), *keys])))
    r = subprocess.run([str(exe), "--hidden", "--mute", "--slots", str(slots) + "/", "--mods", str(mod.parent),
                        "--playtest", "mod:mf_mod:mf@2,3,3", "--battle", f"5@{AT}", "--keys", str(k), "--frames",
                        str(frames), *[x for s in sets for x in ("--battle-set", s)], *extra],
                       cwd=exe.parent, capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=900)
    if r.returncode or "battle 5" not in r.stderr:
        raise AssertionError(f"exit {r.returncode}\n{r.stderr[-800:]}")
    if log is not None:
        log.append(r.stderr)
    return re.findall(r"port: navi: ((?:medachange|drive) .*)", r.stderr)


def messages(t0, t1, step=60):
    return [(t, A) for t in range(t0, t1, step)]


def check(exe, mod):
    r = subprocess.run([str(exe), "--mod-check", str(mod)], cwd=exe.parent, capture_output=True, text=True,
                       encoding="utf-8", errors="replace", timeout=300)
    return r.returncode, r.stdout + r.stderr


def case_check(exe, tmp):
    """The switch and the field: what --mod-check takes and refuses."""
    for name, kw, want in (("rule", {"rule": "free"}, 'medachange must be "gauge" or "drive"'),
                           ("mf81", {"form": drives(81)}, "medachange.drives.a.mf 81 out of range 0-80"),
                           ("mf-1", {"form": drives(-1)}, "medachange.drives.a.mf -1 out of range 0-80")):
        rc, txt = check(exe, make_mod(tmp / name, **kw))
        if not rc or want not in txt:
            return f"{name}: rc {rc}, {txt[-300:]!r} (want {want!r})"
    for name, kw in (("drive", {}), ("gauge", {"rule": "gauge"}), ("nobots", {"bots": False})):
        rc, txt = check(exe, make_mod(tmp / name, **kw))
        if rc:
            return f"{name}: rc {rc}, {txt[-300:]!r}"
    return None


def case_costs(exe, tmp):
    """A Drive without "mf" costs what the game's form's does (form 37, San-Ninja in the design's table)."""
    form = drives()
    del form["drives"]["b"]["mf"]
    mod = make_mod(tmp / "m", form={"form": 1})
    j = json.loads((mod / "bots/ally.json").read_text(encoding="utf-8"))
    dump, got = tmp / "d.txt", {}
    table = design_costs()
    for f in (1, 16, 20, 33, 53):
        j["medachange"] = {"form": f, "drives": {"c": {"mf": 13}}}
        (mod / "bots/ally.json").write_text(json.dumps(j), encoding="utf-8")
        play(exe, tmp, mod, [], frames=AT + 40, extra=("--mods-dump", str(dump)))
        m = re.search(rf"medachange form {f} can .* mf (\d+),(\d+),(\d+)", dump.read_text())
        if not m:
            return f"form {f}: no mf in --mods-dump: {dump.read_text()[:300]!r}"
        got[f] = tuple(map(int, m.groups()))
        if got[f] != (*table[f][:2], 13):
            return f"form {f}: {got[f]}, the design says {table[f]}"
    print(f"  costs: {got}")
    return None


def design_costs():
    doc = Path(__file__).resolve().parents[3] / "docs/superpowers/specs/2026-12-29-medachange-drive-mf-design.md"
    out = {}
    for m in re.finditer(r"^\| (\d+) \| [^|]+ \| ([^|]+) \| ([^|]+) \| ([^|]+) \|$", doc.read_text(encoding="utf-8"), re.M):
        out[int(m[1])] = [0 if "passive" in c else int(re.search(r": \**(\d+)", c)[1]) for c in m.groups()[1:]]
    assert len(out) == 53
    return out


def expect(got, want):
    """want: patterns in order; "!x" = no line at all matches x."""
    i = 0
    for w in want:
        if w[0] == "!":
            hit = [g for g in got if re.search(w[1:], g)]
            if hit:
                return f"unexpected {hit[0]!r} in {got}"
            continue
        while i < len(got) and not re.search(w, got[i]):
            i += 1
        if i == len(got):
            return f"no {w!r} (in order) in {got}"
        i += 1
    print("  " + "; ".join(got[:5]))
    return None


def case_free(exe, tmp):
    """Gauge 0: a free Drive transforms and acts in the same action."""
    got = play(exe, tmp, make_mod(tmp), mc(MENU, UP) + messages(1800, 3900), ["0 mf 0@1350"])
    return expect(got, [r"^medachange bot 0 on, action 1", r"^drive bot 0 action 1 technique 2 cost 0 "])


def case_cost(exe, tmp):
    """Drive B costs 40: with 39 the menu refuses it (error sound), with 40 it goes and takes 40."""
    keys = mc(MENU, LEFT) + messages(1800, 3900)
    got = play(exe, tmp / "a", make_mod(tmp / "a"), mc(MENU, LEFT), ["0 mf 39@1350"], frames=2600)
    e = expect(got, [r"^medachange bot 0 refused in the menu, action 2: gauge 39 of 40", "!on, action"])
    if e:
        return e
    got = play(exe, tmp / "b", make_mod(tmp / "b"), keys, ["0 mf 40@1350"])
    return expect(got, [r"^medachange bot 0 on, action 2", r"^drive bot 0 action 2 technique 2 cost 40 gauge \d+ -> \d+"])


def case_drained(exe, tmp):
    """The gauge goes away before the turn: the action fails and the Medabot does not transform."""
    got = play(exe, tmp, make_mod(tmp), mc(MENU, LEFT) + messages(1800, 3900),
               ["0 mf 40@1350", *[f"0 mf 5@{f}" for f in range(1700, 3900, 20)]])
    return expect(got, [r"^medachange bot 0 fails, action 2: gauge 5 of 40", "!on, action 2"])


def case_bind(exe, tmp):
    """Force Bind on: the MF cross has Charge MF, not Medachange."""
    got = play(exe, tmp, make_mod(tmp), [(MENU, RIGHT), (MENU + 40, A), (MENU + 130, A)] + messages(1800, 3900),
               ["0 mf 40@1350", "0 bind 1@1350"])
    return expect(got, ["!medachange bot 0"])


def case_bind_late(exe, tmp):
    """Force Bind used between the choice and the turn: no transformation, nothing paid."""
    got = play(exe, tmp, make_mod(tmp), mc(MENU, LEFT) + messages(1800, 3900), ["0 mf 40@1350", "0 bind 1@1750"])
    return expect(got, [r"^medachange bot 0 fails, action 2: Force Bind", "!on, action 2", "!^drive bot 0"])


def case_broken(exe, tmp):
    """A part broken between the choice and the turn: it charges MF instead."""
    got = play(exe, tmp, make_mod(tmp), mc(MENU, UP) + messages(1800, 3900), ["0 mf 0@1350", "0 left 0@1750"])
    return expect(got, [r"^medachange bot 0 fails, action 1: a part is broken, charges MF", "!on, action 1"])


def in_form(exe, tmp, second, sets=lambda t: ()):
    """One transformation with Drive A; second(t) are the keys at the next command ring (frame t: from a first run)."""
    keys = mc(MENU, UP) + messages(1800, 5000)
    mod = make_mod(tmp)
    log = []
    play(exe, tmp, mod, keys, ["0 mf 0@1350"], 5000, log=log)
    rings = [int(f) for f in re.findall(r"frame (\d+): command ring of battle bot 0", log[0]) if int(f) > 1800]
    if not rings:
        raise AssertionError(f"no second command ring: {log[0][-600:]}")
    t = rings[0] + 10
    keys = [k for k in keys if k[0] < t - 10] + second(t) + messages(t + 300, t + 1700)
    return play(exe, tmp, mod, keys, ["0 mf 0@1350", *sets(t)], t + 1800)


def case_inform(exe, tmp):
    """In the form a Drive with a cost still asks for it; Force Bind stops no Drive."""
    got = in_form(exe, tmp, lambda t: parts(t, RIGHT), lambda t: [f"0 bind 1@{t}", f"0 mf 70@{t}"])
    return expect(got, [r"bot 0 on, action 1", r"^drive bot 0 action 3 technique 2 cost 60 gauge \d+ -> \d+", "!bot 0 off"])


def case_back(exe, tmp):
    """Change back: the normal part acts in the same action and has no cost, with Force Bind too."""
    got = in_form(exe, tmp, lambda t: mc(t, RIGHT), lambda t: [f"0 bind 1@{t}"])
    return expect(got, [r"bot 0 on, action 1", r"^medachange bot 0 off, action 3", "!cost [1-9]", "!refused"])


def case_back_broken(exe, tmp):
    """Changing back with 1 HP left of 800: the arms would come back broken, and the menu refuses them."""
    got = in_form(exe, tmp, lambda t: mc(t, RIGHT), lambda t: [f"0 pool 1@{t}"])
    return expect(got, [r"^medachange bot 0 refused in the menu, action 3: gauge \d+ of 0", "!bot 0 off"])


def case_reopen(exe, tmp):
    """B from the Drives' cross is back at the MF cross, B again at the ring, and Medaparts then has the normal parts."""
    t = MENU
    keys = [(t, RIGHT), (t + 40, A), (t + 130, A), (t + 210, B), (t + 290, B), (t + 350, LEFT), (t + 390, A),
            (t + 480, UP), (t + 500, A)]
    got = play(exe, tmp, make_mod(tmp), keys + messages(t + 620, 3900), ["0 mf 0@1350"])
    return f"nothing was changed, yet: {got}" if got else None


def case_off(exe, tmp):
    """"medachange": "gauge", or no word of it: today's rule. A gauge of 40 has no Medachange, and no line of this one."""
    for name, rule in (("gauge", "gauge"), ("none", None)):
        got = play(exe, tmp / name, make_mod(tmp / name, rule), mc(MENU, UP) + messages(1800, 3900), ["0 mf 40@1350"])
        if got:
            return f"{name}: {got}"
    return None


def case_ai(exe, tmp):
    """The opponent transforms for a Drive it can pay, never for one it can't."""
    ks = messages(MENU, 11900, 50)
    got = play(exe, tmp / "a", make_mod(tmp / "a", foe=drives(0, 80, 80)), ks,
               [f"3 mf 30@{f}" for f in range(900, 11900, 50)], frames=12000)
    e = expect(got, [r"^medachange bot 3 on, action 1", r"^drive bot 3 action 1 technique 2 cost 0 ",
                     "!bot 3 (on, )?action [23]", "!bot 3 fails"])
    if e:
        return e
    got = play(exe, tmp / "b", make_mod(tmp / "b", foe=drives(40, 40, 40)), ks,
               [f"3 mf 30@{f}" for f in range(900, 11900, 50)], frames=12000)
    return expect(got, ["!bot 3"])


CASES = {n[5:]: f for n, f in list(globals().items()) if n.startswith("case_")}


def main(argv):
    tree = Path(argv[0]).resolve()
    rest = argv[1:]
    exe = tree / "build_native/medabots.exe"
    if rest and rest[0] not in CASES:
        exe = Path(rest.pop(0)).resolve()
    tmp = Path(tempfile.mkdtemp(prefix="mb_mf_"))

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
