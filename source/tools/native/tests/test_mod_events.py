"""Scripts in mods (docs/MODS.md, "Scripts"): tools/native/tests/mods/evt_test.

The fixture's events/0205.evt replaces the game's script 205 in its ruleset (EVT TEST), which its start runs as the
player can walk; the script shows the mod's numbered line 7 (bank=mod). The fixture has no _opcodes.json (the
command names are not ours to ship): the test copies the Medabots data/events one in at run time.

Usage: py -3.12 tools/native/tests/test_mod_events.py <tree>
No saves. START twice, A (NEW GAME), A (slot 01: the RULES list), DOWN (CUSTOM), DOWN (EVT TEST), A. Checked:
- --mod-check: "events: 1 scripts";
- in the mod's ruleset the engine reads the mod's script 205: 01 E0 00 07 06 (Show_Message_A, the first mod bank's
  numbered lines, key 7), and the line shows on the screen;
- the language shown picks the line: pt-BR shows another picture than en-US; es (no line 7) falls back to en-US's;
- 2CORE (UP x3) and --run-script 205: the game's own script 205, not the mod's;
- errors name the file and the line, and keep the mod off: an unknown command (events/0205.evt:2), a script past the
  game's last, no _opcodes.json, bank=mod with no lines."""
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
MEDABOTS = Path(os.environ.get("MEDABOTS_DIR", HERE.parents[3] / "Medabots"))
OPCODES = MEDABOTS / "data/events/_opcodes.json"
UP, DOWN, A = 0x40, 0x80, 1
BOOT = [(2100, 8), (2500, 8), (2600, A), (2900, A)]
MOD_RS = BOOT + [(3000, DOWN), (3030, DOWN), (3100, A)]
CORE_RS = BOOT + [(3000, UP), (3030, UP), (3060, UP), (3100, A)]
FRAMES = 4600


def fixture(tmp, name, edit=None):
    mods = tmp / f"mods_{name}"
    shutil.copytree(HERE / "mods/evt_test", mods / "evt_test")
    shutil.copy2(OPCODES, mods / "evt_test/events/_opcodes.json")
    if edit:
        edit(mods / "evt_test")
    return mods


def run(exe, tmp, name, keys, lang="en-US", extra=()):
    mods = fixture(tmp, name)
    sl = tmp / f"sl_{name}"
    sl.mkdir()
    ev = []
    for a, k in keys:
        ev += [(a, k), (a + 6, 0)]
    (tmp / "k.txt").write_text("".join(f"{a} {k:x}\n" for a, k in sorted(ev)))
    shot, slog = tmp / f"{name}.bmp", tmp / f"{name}_s.txt"
    r = subprocess.run([str(exe), "--hidden", "--mute", "--options", str(tmp / "o.ini"), "--slots", str(sl) + "/",
                        "--mods", str(mods), "--lang", lang, "--keys", str(tmp / "k.txt"), "--frames", str(FRAMES),
                        "--scale", "1", "--shot", str(shot), "--script-log", str(slog), *extra],
                       cwd=exe.parent, capture_output=True, text=True, encoding="utf-8", errors="replace",
                       timeout=300)
    return (r.stderr, shot.read_bytes() if shot.exists() else b"",
            slog.read_text(encoding="utf-8", errors="replace") if slog.exists() else "")


def script_bytes(slog, script):
    out = []
    for line in slog.splitlines():
        f = line.split()
        if len(f) == 3 and int(f[0], 16) == script:
            out.append(f[2].lower())
    return " ".join(out)


def check(exe, mods):
    r = subprocess.run([str(exe), "--hidden", "--mute", "--frames", "1", "--mod-check", str(mods / "evt_test")],
                       cwd=exe.parent, capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=120)
    return r.stdout


def main(tree):
    exe = Path(tree).resolve() / "build_native/medabots.exe"
    fails = []
    with tempfile.TemporaryDirectory() as t:
        tmp = Path(t)
        (tmp / "o.ini").write_text("widescreen = 0\n")
        out = check(exe, fixture(tmp, "check"))
        if "events: 1 scripts" not in out:
            fails.append(f"--mod-check: {out.strip()!r}")
        err, en, slog = run(exe, tmp, "en", MOD_RS)
        got = script_bytes(slog, 205)
        if got != "01 e0 00 07": # the line still on the screen: End not read yet
            fails.append(f"script 205 in EVT TEST read {got!r}, expected '01 e0 00 07'")
        if "port: scripts mod:evt_test:e: 1 of the mod's" not in err:
            fails.append("no 'port: scripts' line for the mod's ruleset")
        _, pt, _ = run(exe, tmp, "pt", MOD_RS, "pt-BR")
        _, es, _ = run(exe, tmp, "es", MOD_RS, "es")
        _, core, _ = run(exe, tmp, "core", CORE_RS, extra=["--run-script", "205@4000"])
        if not en or en == pt:
            fails.append("pt-BR's line 7 shows the same picture as en-US's (or no picture)")
        if es != en:
            fails.append("es (no line 7) does not show en-US's line")
        if en == core:
            fails.append("the mod's line shows in 2CORE too")
        _, _, slog = run(exe, tmp, "core2", CORE_RS, extra=["--run-script", "205@4000"])
        got = script_bytes(slog, 205)
        if not got or got.startswith("01 e0"):
            fails.append(f"2CORE's script 205 read {got!r}: the game's expected")
        broken = [
            ("unknown", lambda d: (d / "events/0205.evt").write_text("End\nFoo 1\n"),
             "error: events/0205.evt:2: unknown command Foo"),
            ("past", lambda d: (d / "events/9999.evt").write_text("End\n"),
             "error: events/9999.evt: script 9999 is past the game's last"),
            ("noops", lambda d: (d / "events/_opcodes.json").unlink(), "error: events/_opcodes.json: missing"),
            ("nolines", lambda d: shutil.rmtree(d / "lang"),
             "error: events/0205.evt:2: bank=mod: the mod has no lines"),
        ]
        for name, edit, want in broken:
            out = check(exe, fixture(tmp, name, edit)).strip()
            if not out.startswith(want):
                fails.append(f"{name}: {out!r}, expected {want!r}...")
    if fails:
        print("FAIL:\n  " + "\n  ".join(fails))
        return 1
    print("ok: the mod's script 205 in its ruleset, its numbered line by language; the game's elsewhere; errors")
    print("PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1] if len(sys.argv) > 1 else "."))
