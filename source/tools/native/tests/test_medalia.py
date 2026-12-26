"""Medalia (EXP_MEDALIA, docs/superpowers/specs/2026-12-22-medalia-design.md): a mod's ruleset turns it on; a Medalia in
a Medal's slot counts in battle as the higher of the two, both grow with use. The team plays itself (--auto-battle);
the code writes "port: medalia: ..." lines.

Usage: py -3.12 tools/native/tests/test_medalia.py <tree> [exe] [case ...]"""
import json
import re
import subprocess
import sys
import tempfile
from pathlib import Path

AT, FRAMES = 800, 10000
RIFLE = {"technique": 2, "speciality": 2, "success": 40, "power": 20}   # a Shoot part (skill type 2)
PARTS = ("head", "right_arm", "left_arm", "legs")
SHOOT = 2


def bot(name, arm, armor=200):
    parts = {k: {"stats": {"armor": armor}} for k in PARTS}
    for k in ("head", "right_arm", "left_arm"):
        parts[k]["stats"].update(arm)
    parts["legs"]["stats"]["evasion"] = 0
    return {"base": 1, "names": {"en-US": {"bot": name, "head": name + " H", "right_arm": name + " R",
                                           "left_arm": name + " L", "legs": name + " G"}}, "parts": parts}


def make_mod(root, medalia=True, medalias=None, battle=None, foe_armor=200, lua=None):
    mod = root / "md_mod"
    (mod / "bots").mkdir(parents=True)
    (mod / "battles").mkdir()
    rs = {"key": "md", "base": "2core", "bots": ["binario/metalbeetle"], "name": {"en-US": "MD"}, "description": {"en-US": "MD"},
          "start": {"map": {"area": 2, "x": 3, "y": 3}, "player_name": "Tester",
                    "team": [{"bot": "gunner", "medal": 1}]}}
    if medalia:
        rs["medalia"] = True
    if medalias is not None:
        rs["start"]["medalias"] = medalias
    if lua:
        rs["start"]["scene"] = 205
        (mod / "main.lua").write_text(lua, encoding="utf-8")
    (mod / "manifest.json").write_text(json.dumps({"id": "md_mod", "name": "MD", "version": "1.0",
                                                   "api": 2 if lua else 1, "rulesets": [rs]}), encoding="utf-8")
    (mod / "bots/gunner.json").write_text(json.dumps(bot("Gunner", RIFLE)), encoding="utf-8")
    (mod / "bots/foe.json").write_text(json.dumps(bot("Foe", RIFLE, foe_armor)), encoding="utf-8")
    b = {"opponents": [{"bot": "foe", "level": 5}]}
    b.update(battle or {})
    (mod / "battles/005.json").write_text(json.dumps(b), encoding="utf-8")
    return mod


def run(exe, tmp, mod, extra=()):
    slots = tmp / "slots"
    slots.mkdir(parents=True, exist_ok=True)
    keys = tmp / "k.txt"
    keys.write_text("".join(f"{f} 1\n{f + 6} 0\n" for f in range(1100, FRAMES - 200, 60)))
    return subprocess.run([str(exe), "--hidden", "--mute", "--slots", str(slots) + "/", "--mods", str(mod.parent),
                           "--playtest", "mod:md_mod:md@2,3,3", "--battle", f"5@{AT}", "--keys", str(keys),
                           "--frames", str(FRAMES),
                           "--auto-battle", *extra],
                          cwd=exe.parent, capture_output=True, text=True, encoding="utf-8", errors="replace",
                          timeout=900)


def lines(exe, tmp, extra=(), **kw):
    r = run(exe, tmp, make_mod(tmp / "mods", **kw), extra)
    if r.returncode or "battle 5" not in r.stderr:
        raise AssertionError(f"exit {r.returncode}\n{r.stderr[-800:]}")
    return re.findall(r"port: medalia: (.*)", r.stderr), r.stderr


def case_success(exe, tmp):
    """Shoot 80 in the Kabuto's slot: the team's Shoot success reads 80, not the Medal's own."""
    ls, _ = lines(exe, tmp, medalias=[{"type": "shoot", "level": 80, "medal": "kabuto"}])
    hits = [x for x in ls if x.startswith(f"success bot 0 type {SHOOT} ")]
    if not hits:
        return f"no success line ({ls[:6]})"
    own, med = map(int, re.search(r"own (\d+) medalia (\d+)", hits[0]).groups())
    if med != 80 or own >= 80:
        return f"expected own < 80, medalia 80: {hits[0]}"
    if any(x.startswith("success bot 3") or x.startswith("success bot 4") for x in ls):
        return "an opponent read a Medalia"
    print(f"  success: {hits[0]}")
    return None


def case_grow(exe, tmp):
    """Each Shoot use gives the Medalia experience; it is the higher one, so the Medal's own gets double."""
    ls, _ = lines(exe, tmp, medalias=[{"type": "shoot", "level": 40, "medal": "kabuto"}])
    grow = [x for x in ls if x.startswith("grow ")]
    if not grow:
        return f"no grow line ({ls[:6]})"
    if not any("own double" in x for x in grow):
        return f"the Medal's own skill did not get double: {grow[:3]}"
    print(f"  grow: {grow[:2]}")
    return None


def case_off(exe, tmp):
    """A ruleset without "medalia": no Medalia line at all."""
    ls, _ = lines(exe, tmp, medalia=False)
    return f"Medalia lines with it off: {ls[:4]}" if ls else None


def case_unequipped(exe, tmp):
    """A Medalia held but in no slot: the success reads the Medal's own (no success line)."""
    ls, _ = lines(exe, tmp, medalias=[{"type": "shoot", "level": 80}])
    hits = [x for x in ls if x.startswith("success bot 0")]
    return f"a success line without a slot: {hits[:2]}" if hits else None


def case_prize(exe, tmp):
    """A battle with "medalia": {"type": "heal", "level": 5}: won, the Medalia is given."""
    ls, err = lines(exe, tmp, battle={"medalia": {"type": "heal", "level": 5}}, foe_armor=5)
    if not any(x.startswith("given 1 type 5 level 5") for x in ls):
        return f"no prize given ({ls[:4]}; won: {'afterbattle' in err})"
    return None


def case_lua(exe, tmp):
    """s:give_medalia in a scene: given, and its result is true."""
    lua = ('return function(mod)\n  mod.scenes:replace(205, function(s)\n'
           '    if s:give_medalia("aim", 7) then s:give_medalia(4, 3) end\n  end)\nend\n')
    ls, _ = lines(exe, tmp, ("--run-script", "205@500"), lua=lua)   # --playtest skips the start's scene
    if not any(x.startswith("given 1 type 3 level 7") for x in ls):
        return f"the scene gave nothing ({ls[:4]})"
    if not any(x.startswith("given 2 type 4 level 3") for x in ls):
        return f"give_medalia did not return true ({ls[:4]})"
    return None


def check(exe, tmp, rs_extra, battle=None):
    mod = make_mod(tmp / "mods", medalia=False, battle=battle)
    m = json.loads((mod / "manifest.json").read_text(encoding="utf-8"))
    for k, v in rs_extra.items():
        if k == "start.medalias":
            m["rulesets"][0]["start"]["medalias"] = v
        else:
            m["rulesets"][0][k] = v
    (mod / "manifest.json").write_text(json.dumps(m), encoding="utf-8")
    r = subprocess.run([str(exe), "--hidden", "--mute", "--frames", "1", "--mod-check", str(mod)],
                       cwd=exe.parent, capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=120)
    return (r.stdout + r.stderr).strip()


def case_checks(exe, tmp):
    """--mod-check refuses a bad type, a bad level, and Medalia keys without "medalia": true."""
    want = [
        ({"medalia": True, "start.medalias": [{"type": "punch"}]},
         'start.medalias[0]: "type" must be one of strike, berserk, shoot, aim, defend, heal, support, interrupt'),
        ({"medalia": True, "start.medalias": [{"type": "heal", "level": 81}]}, 'start.medalias[0]: "level" must be 0-80'),
        ({"start.medalias": [{"type": "heal"}]}, 'start.medalias needs "medalia": true'),
        ({"medalia": "yes"}, "medalia must be true or false"),
    ]
    for i, (extra, text) in enumerate(want):
        out = check(exe, tmp / f"c{i}", extra)
        if text not in out:
            return f"case {i}: expected {text!r}, got {out[-300:]!r}"
    out = check(exe, tmp / "cb", {}, battle={"medalia": {"type": "heal"}})
    if 'battles/005.json: "medalia" needs a ruleset with "medalia": true' not in out:
        return f"battle prize without Medalia: {out[-300:]!r}"
    out = check(exe, tmp / "cl", {"medalia": True}, battle={"medalia": {"type": "heal", "level": 99}})
    if 'medalia: "level" must be 0-80' not in out:
        return f"battle prize level: {out[-300:]!r}"
    return None


def case_page(exe, tmp):
    """The Medal's 5th page: L from the Ability page opens it; slot 2 gets the Heal Medalia (list row 2), then
    slot 3 the Shoot one, which moves there from slot 1."""
    mod = make_mod(tmp / "mods", medalias=[{"type": "shoot", "level": 31, "medal": 1}, {"type": "heal", "level": 8}])
    slots, keys = tmp / "slots", tmp / "k.txt"
    slots.mkdir(parents=True)
    # key masks in hex: A 1, B 2, Down 80, L 200
    press = [(1000, "1"), (1150, "200"), (1350, "80"), (1450, "1"), (1550, "80"), (1650, "80"), (1750, "1"),
             (1850, "80"), (1950, "1"), (2050, "80"), (2150, "1")]
    keys.write_text("".join(f"{f} {m}\n{f + 6} 0\n" for f, m in press))
    r = subprocess.run([str(exe), "--hidden", "--mute", "--slots", str(slots) + "/", "--mods", str(mod.parent),
                        "--playtest", "mod:md_mod:md@2,3,3", "--screen", "0,4@900", "--keys", str(keys),
                        "--frames", "2300"], cwd=exe.parent, capture_output=True, text=True, encoding="utf-8",
                       errors="replace", timeout=600)
    got = re.findall(r"port: medalia: (page .*|medal \d+ slot .*)", r.stderr)
    want = ["page medal 0 held 2", "medal 0 slot 1 gets 2", "medal 0 slot 2 gets 1"]
    if got != want:
        return f"{got} (wanted {want})\n{r.stderr[-600:]}"
    return None


CASES = {"page": case_page, "success": case_success, "grow": case_grow, "off": case_off, "unequipped": case_unequipped,
         "prize": case_prize, "lua": case_lua, "checks": case_checks}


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
