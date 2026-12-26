"""Mods: a mod that does not fit in the save's slot map is refused whole, not half loaded.

Usage: py -3.12 tools/native/tests/test_mod_map_full.py <tree>   (a tree built with --big-save --mod-slots max)
big_mod: 600 bots whose keys are 31 characters (the map's lines are then ~74 bytes, and its 40 952 bytes hold ~550 of
them) and ok_basic, read after it. With a fresh save: no slot of big_mod in the map (none of its bots in the game),
the game says why (stderr "mod big_mod: ..."), and ok_basic still gets the first mod slot."""
import json
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import test_save_convert as T  # noqa: E402  (flags)

FIX = HERE / "mods"
BOTS = 600


def main(tree):
    tree = Path(tree).resolve()
    game = int(T.flags(tree)["NUM_GAME_MEDABOTS"])
    exe = tree / "build_native/medabots.exe"
    tmp = Path(tempfile.mkdtemp(prefix="mb_mapfull_"))
    try:
        mods = tmp / "mods"
        shutil.copytree(FIX / "ok_basic", mods / "ok_basic")
        big = mods / "big_mod"
        (big / "bots").mkdir(parents=True)
        (big / "manifest.json").write_text(json.dumps(
            {"id": "big_mod_with_a_rather_long_id_x", "name": "Big", "version": "1.0", "api": 1}), encoding="utf-8")
        one = json.loads((FIX / "ok_basic/bots").glob("*.json").__next__().read_text(encoding="utf-8"))
        for k in range(BOTS):
            (big / "bots" / f"bot_{k:04d}_with_a_long_key_name_x.json").write_text(json.dumps(one), encoding="utf-8")
        sav, md = tmp / "s.sav", tmp / "m.txt"
        shutil.copy(tree.parent / "wide_test/t.sav", sav)
        r = subprocess.run([str(exe), "--hidden", "--mute", "--save", str(sav), "--ruleset", "custom", "--mods", str(mods), "--frames", "10",
                            "--mods-dump", str(md)], cwd=exe.parent, capture_output=True, text=True, timeout=600)
        if r.returncode or not md.exists():
            return f"run: exit {r.returncode}\n{r.stderr[-400:]}"
        rows = [l.split(" ")[:3] for l in md.read_text(encoding="utf-8").splitlines()]
        n_big = sum(1 for _, mod, _ in rows if mod.startswith("big_mod"))
        if n_big:
            return f"big_mod is half loaded: {n_big} of its {BOTS} bots have a slot"
        if [str(game), "ok_basic", "test_bot"] not in rows:
            return f"ok_basic did not get slot {game}: {rows[:3]}"
        if "mod big_mod_with_a_rather_long_id_x:" not in r.stderr:
            return f"the game did not say why big_mod is off:\n{r.stderr[-400:]}"
        print(f"big_mod ({BOTS} bots) refused whole, ok_basic in slot {game}")
        return None
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    err = main(sys.argv[1])
    print("FAIL: " + err if err else "PASS")
    sys.exit(1 if err else 0)
