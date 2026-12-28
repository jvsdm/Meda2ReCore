"""--playtest RULESET@AREA,X,Y (the Medabots Studio's Play): from boot to a new game of the ruleset on that tile.

Usage: py -3.12 tools/native/tests/test_playtest.py <tree>
A mod with a ruleset that has a "start" (its team-less map start, a name) and a map of its own: the run presses START
through the title by itself, starts the new game at the area and tile given (not the start's), with the start's name,
no name entry and no scene, and saves in the --slots folder given (a playtest never touches the player's slots).
Also the 2CORE ruleset (no mod start): the same place. A bad argument stops with exit 2, a ruleset no mod on has
(the mod off or broken) with exit 3."""
import json
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

FRAMES = 700


def run(exe, tmp, mods, arg):
    slots = tmp / ("slots_" + re.sub(r"\W", "_", arg))
    slots.mkdir()
    return subprocess.run([str(exe), "--hidden", "--mute", "--slots", str(slots) + "/", "--mods", str(mods),
                           "--playtest", arg, "--frames", str(FRAMES)], cwd=exe.parent, capture_output=True,
                          text=True, timeout=600)


def main(tree):
    tree = Path(tree).resolve()
    exe = tree / "build_native/medabots.exe"
    tmp = Path(tempfile.mkdtemp(prefix="mb_play_"))
    try:
        mods = tmp / "mods"
        mod = mods / "pt_mod"
        mod.mkdir(parents=True)
        (mod / "manifest.json").write_text(json.dumps({
            "id": "pt_mod", "name": "Playtest", "version": "1.0", "api": 2,
            "rulesets": [{"key": "pt", "base": "none", "name": {"en-US": "PT"}, "description": {"en-US": "Playtest"},
                          "start": {"map": {"area": 2, "x": 3, "y": 3}, "player_name": "Tester"}}]}),
            encoding="utf-8")

        r = run(exe, tmp, mods, "mod:pt_mod:pt@24,5,4")
        if r.returncode:
            return f"mod ruleset: exit {r.returncode}\n{r.stderr[-400:]}"
        if "port: playtest mod:pt_mod:pt" not in r.stderr:
            return f"the title was not passed:\n{r.stderr[-400:]}"
        m = re.search(r"port: start mod:pt_mod:pt area (\d+) tile (\d+),(\d+) .*, name ([0-9a-f ]+), scene (-?\d+)", r.stderr)
        if not m or (m[1], m[2], m[3], m[5]) != ("24", "5", "4", "-1"):
            return f"not started at area 24 tile 5,4 without a scene:\n{r.stderr[-400:]}"
        if len(m[4].split()) != 6:                                  # "Tester": the start's name, not the name entry
            return f"the start's name was not set: {m[4]}"
        if "name entry first" in r.stderr:
            return "the name entry opened"

        r = run(exe, tmp, mods, "2core@24,5,4")
        if r.returncode or not re.search(r"port: start 2core area 24 tile 5,4", r.stderr):
            return f"2core ruleset: exit {r.returncode}\n{r.stderr[-400:]}"
        # no name given: a name all the same (a text that prints it never ended without one, and the game hung)
        m = re.search(r"port: start 2core .*, name([0-9a-f ]*), scene", r.stderr)
        if not m or m[1].split() != ["09", "25", "25", "23"]:
            return f"2core ruleset: started without a name: {m and m[1]}"

        r = subprocess.run([str(exe), "--hidden", "--mute", "--playtest", "pt_mod@70000,1,1", "--frames", "5"],
                           cwd=exe.parent, capture_output=True, text=True, timeout=120)
        if r.returncode != 2 or "--playtest RULESET@AREA,X,Y" not in r.stderr:
            return f"a bad --playtest did not stop: exit {r.returncode}"
        r = subprocess.run([str(exe), "--hidden", "--mute", "--mods", str(mods), "--playtest", "mod:pt_mod:nope@24,5,4",
                            "--frames", "5"], cwd=exe.parent, capture_output=True, text=True, timeout=120)
        if r.returncode != 3 or "no ruleset mod:pt_mod:nope" not in r.stderr:
            return f"a ruleset the mods do not have did not stop: exit {r.returncode}"
        print("playtest: a mod ruleset and 2core start on the tile given, the start's name, no name entry, no scene")
        return None
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    err = main(sys.argv[1])
    if err:
        print("FAIL:", err)
        sys.exit(1)
    print("ok")
