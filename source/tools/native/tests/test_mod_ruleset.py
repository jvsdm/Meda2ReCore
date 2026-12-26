"""A mod's ruleset (docs/MODS.md, "rulesets"): mods_example/example_ruleset, 2CORE plus Metal Beetle and Head Scissors.

Usage: py -3.12 tools/native/tests/test_mod_ruleset.py <tree>   (../Medabots/data/encounters_new.json for the count).
No saves, the example mod in the mods folder (no options line: every mod on). START twice, A (NEW GAME), A (slot 01:
the RULES list, on the Expanded), then DOWN (CUSTOM, after the game's six), DOWN twice (the mod's ruleset, after
CUSTOM), DOWN three times (tests/mods/none_test's ruleset, "base": "none") or UP three times (2CORE), A (the game
starts). The exe logs the slot's ruleset and its added-bot groups (port_save.c port_slot_use). Checked:
the mod's run plays "mod:example_ruleset:example", with 2CORE's groups plus every Expanded group of
binario/metalbeetle and binario/headscissors; the CUSTOM run plays "custom", with 2CORE's groups;
the "none" run plays "mod:none_test:total" with no added group (a total conversion starts from 2CORE's tables, none of
the Expanded's groups)."""
import json
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
UP, DOWN, A = 0x40, 0x80, 1
BOOT = [(2100, 8), (2500, 8), (2600, A), (2900, A)]
RUNS = {"example": BOOT + [(3000, DOWN), (3030, DOWN), (3100, A)],
        "custom": BOOT + [(3000, DOWN), (3100, A)],
        "none": BOOT + [(3000, DOWN), (3030, DOWN), (3060, DOWN), (3100, A)],
        "2core": BOOT + [(3000, UP), (3030, UP), (3060, UP), (3100, A)]}
FRAMES = 3400


def groups(log, want):
    for line in log.splitlines():
        if line.startswith("port: slot 1, ruleset ") and f"ruleset {want}:" in line:
            return int(line.rsplit(":", 1)[1].split()[0])
    return None


def main(tree):
    tree = Path(tree).resolve()
    exe = tree / "build_native/medabots.exe"
    plan = json.loads((tree.parents[2] / "data/encounters_new.json").read_text(encoding="utf-8"))
    added = sum(g["bot"] in ("binario/metalbeetle", "binario/headscissors") for g in plan["groups"])
    tmp = Path(tempfile.mkdtemp(prefix="mb_modrs_"))
    try:
        shutil.copytree(ROOT / "mods_example/example_ruleset", tmp / "mods/example_ruleset")
        shutil.copytree(Path(__file__).resolve().parent / "mods/none_test", tmp / "mods/none_test")
        (tmp / "o.ini").write_text("hd_text = 1\n")
        got = {}
        for name, keys in RUNS.items():
            sl = tmp / f"sl_{name}"
            sl.mkdir()
            (tmp / "k.txt").write_text("".join(f"{a} {k:x}\n{a + 6} 0\n" for a, k in keys))
            r = subprocess.run([str(exe), "--hidden", "--mute", "--options", str(tmp / "o.ini"), "--slots",
                                str(sl) + "/", "--mods", str(tmp / "mods"), "--lang", "en-US", "--keys",
                                str(tmp / "k.txt"), "--frames", str(FRAMES)], cwd=exe.parent, capture_output=True,
                               text=True, encoding="utf-8", errors="replace", timeout=300)
            want = {"example": "mod:example_ruleset:example", "none": "mod:none_test:total"}.get(name, name)
            got[name] = groups(r.stderr, want)
            if got[name] is None:
                return f"{name}: the game did not start with ruleset {want} (exit {r.returncode})"
        if not added:
            return "encounters_new.json has no Metal Beetle / Head Scissors group"
        if got["example"] != got["2core"] + added:
            return f"the mod's ruleset has {got['example']} groups, 2CORE {got['2core']} + {added} expected"
        if got["none"] != 0:
            return f"the base none ruleset has {got['none']} added groups, 0 expected"
        if got["custom"] != got["2core"]:
            return f"CUSTOM has {got['custom']} groups, 2CORE's {got['2core']} expected"
        print(f"ok: CUSTOM and the mod's ruleset are listed and played: 2CORE's {got['2core']} groups (+ {added})")
        return None
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    err = main(sys.argv[1])
    print("FAIL: " + err if err else "PASS")
    sys.exit(1 if err else 0)
