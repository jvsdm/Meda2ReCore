"""Mods, Task 3: empty bot slots are hidden. With no mod, the Medaparts list ends at the page of the game's last bot.

Usage: py -3.12 tools/native/tests/test_slots_hidden.py <tree>   (a tree built with --mod-slots; wide_test/t.sav next
to it). Opens the list from the field menu (MEDAWATCH, MEDAPARTS), then three runs: on page 1, after Right (page 2),
after Left (wraps to the last page). The page byte of gGameWork is the one that went 0 -> 1 with Right; after Left it
must hold the game's last page, (NUM_GAME_MEDABOTS - 1) / 4."""
import re
import shutil
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import test_save_convert as T  # noqa: E402  (run, ram, symbols, flags)

OPEN = [(2100, 8), (2106, 0), (2500, 8), (2506, 0), (2600, 1), (2606, 0),   # Continue
        (3700, 2), (3706, 0), (4100, 1), (4106, 0),                         # field menu, MEDAWATCH
        (4400, 0x80), (4406, 0), (4430, 0x80), (4436, 0), (4460, 1), (4466, 0)]  # MEDAPARTS
PRESS = 5000


def main(tree):
    tree = Path(tree).resolve()
    f = T.flags(tree)
    game = int(f.get("NUM_GAME_MEDABOTS", f["NUM_MEDABOTS"]))
    exe = tree / "build_native/medabots.exe"
    gw = T.symbols(tree)["gGameWork"]
    tmp = Path(tempfile.mkdtemp(prefix="mb_hide_"))
    try:
        got = {}
        for name, key in (("p0", None), ("right", 0x10), ("left", 0x20)):
            keys = OPEN + ([(PRESS, key), (PRESS + 6, 0)] if key else [])
            kf = tmp / f"{name}.txt"
            kf.write_text("".join(f"{a} {b:x}\n" for a, b in keys))
            sav = tmp / f"{name}.sav"
            shutil.copy(tree.parent / "wide_test/t.sav", sav)
            T.FRAMES = PRESS + 200
            if T.run(exe, sav, tmp / f"{name}.dmp", kf, ["--mods", str(tmp / "no_mods")]):  # not the exe's mods/
                return f"run {name} failed"
            got[name] = T.ram(tmp / f"{name}.dmp")(gw, 0x400)
        offs = [i for i in range(0x400) if got["p0"][i] == 0 and got["right"][i] == 1]
        if not offs:
            return "no page byte went 0 -> 1 with Right (list not open?)"
        last = (game - 1) // 4
        vals = sorted({got["left"][o] for o in offs})
        if (last & 0xFF) not in vals:
            return f"after Left the page is {vals} (low byte), expected the game's last page {last} ({last & 0xFF})"
        print(f"last page after Left: {last + 1} of the game's {game} bots")
        return None
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    err = main(sys.argv[1])
    print("FAIL: " + err if err else "PASS")
    sys.exit(1 if err else 0)
