"""A mod bot's Medachange (docs/MODS.md, medachange): form 1 of the game with the legs' type and Drive A's technique
of the mod. --mods-dump shows, for the bot's slot in a CUSTOM game, the form, the legs and Drives the battle uses (the
form's, field by field under the mod's) and that its legs may change; --mod-check refuses form 0 and 54, a field that
is not one and a Drive that is not a, b or c. Usage: test_mod_medachange.py <tree>"""
import json
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from test_mod_palette import FIX  # noqa: E402

FORM1_LEGS = [101, 12, 27, 73, 24, 23]                      # gNaviFormLegs[0]
FORM1_DRIVE_A = [29, 4, 50, 53, 0, 255, 0, 0, 0, 12, 81]    # gNaviDrives[0][0]


def check(exe, mod):
    r = subprocess.run([str(exe), "--mod-check", str(mod)], cwd=exe.parent, capture_output=True, text=True,
                       encoding="utf-8", errors="replace", timeout=300)
    return r.returncode, r.stdout + r.stderr


def main(tree):
    tree = Path(tree).resolve()
    exe = tree / "build_native/medabots.exe"
    tmp = Path(tempfile.mkdtemp(prefix="mb_mc_"))
    try:
        def mod(name, mc):
            m = tmp / name / "ok_basic"
            shutil.copytree(FIX / "ok_basic", m)
            p = m / "bots/test_bot.json"
            j = json.loads(p.read_text(encoding="utf-8"))
            j["medachange"] = mc
            p.write_text(json.dumps(j), encoding="utf-8")
            return m

        for name, mc, want in (("f0", {"form": 0}, "medachange.form 0 out of range 1-53"), ("f54", {"form": 54}, "medachange.form 54 out of range 1-53"),
                               ("field", {"form": 1, "legs": {"speed": 3}}, "medachange.legs.speed"),
                               ("drive", {"form": 1, "drives": {"d": {"power": 3}}}, "medachange.drives.d")):
            rc, txt = check(exe, mod(name, mc))
            if not rc or want not in txt:
                return f"{name}: rc {rc}, {txt[-300:]!r} (want {want!r})"
        m = mod("ok", {"form": 1, "legs": {"leg_type": 104}, "drives": {"a": {"technique": 2}}})
        rc, txt = check(exe, m)
        if rc or "medachange: form 1" not in txt:
            return f"--mod-check of form 1: rc {rc}, {txt[-300:]!r}"
        sav, dump = tmp / "t.sav", tmp / "mods.txt"
        shutil.copy(tree.parent / "wide_test/t.sav", sav)
        r = subprocess.run([str(exe), "--hidden", "--mute", "--save", str(sav), "--ruleset", "custom", "--mods",
                            str(m.parent), "--frames", "2400", "--mods-dump", str(dump)], cwd=exe.parent,
                           capture_output=True, text=True, timeout=600)
        txt = dump.read_text() if dump.exists() else ""
        got = re.search(r"medachange form (\d+) can (\d) legs ([\d,]+) drives ([\d,]+)", txt)
        if not got:
            return f"no medachange line in --mods-dump: {txt!r} {r.stderr[-300:]!r}"
        form, can = int(got[1]), int(got[2])
        legs = [int(v) for v in got[3].split(",")]
        drives = [int(v) for v in got[4].split(",")]
        want_legs = [104] + FORM1_LEGS[1:]
        want_a = [2] + FORM1_DRIVE_A[1:]
        if form != 1 or not can or legs != want_legs or drives[:11] != want_a:
            return f"form {form} can {can} legs {legs} (want {want_legs}) drive A {drives[:11]} (want {want_a})"
        print(f"form 1 under the mod's: legs {legs}, Drive A {drives[:11]}; 4 wrong ones refused")
        return None
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    err = main(sys.argv[1])
    print("FAIL: " + err if err else "PASS")
    sys.exit(1 if err else 0)
