"""Mods, final review: a team Medabot wearing a part of a mod that is now absent.

Usage: py -3.12 tools/native/tests/test_mod_worn.py <tree>   (a tree built with --mod-slots; wide_test/t.sav)
t.sav as the port converts it, its first team Medabot wearing the head of ok_basic's bot (slot NUM_GAME_MEDABOTS,
one owned, in use), saved in game with ok_basic on (the game writes the slot map). Then without ok_basic: the slot
still holds a working bot (its base's: present) and the worn head stays in the inventory (1 owned, 1 in use), not
hidden as an absent mod's other parts are. ok_basic back: the slot is ok_basic's bot again."""
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import test_save_convert as T  # noqa: E402  (flags, symbols, ram, MEDABOTS)
from test_mod_slots import BOOT, SAVE, SAVE_END, run  # noqa: E402

sys.path.insert(0, str(T.MEDABOTS / "tools"))
import save_convert as SC  # noqa: E402

FIX = HERE / "mods"


def main(tree):
    tree = Path(tree).resolve()
    game = int(T.flags(tree)["NUM_GAME_MEDABOTS"])
    exe = tree / "build_native/medabots.exe"
    inv = T.symbols(tree)["gMedapartInventory"]
    tmp = Path(tempfile.mkdtemp(prefix="mb_worn_"))
    try:
        on, off = tmp / "on", tmp / "off"
        shutil.copytree(FIX / "ok_basic", on / "ok_basic")
        off.mkdir()
        save = tmp / "s.sav"
        r = subprocess.run([str(exe), "--hidden", "--mute", "--frames", "1", "--save-convert",
                            str(tree.parent / "wide_test/t.sav"), str(save)], cwd=exe.parent, timeout=120)
        if r.returncode or not save.exists():
            return f"--save-convert: exit {r.returncode}"
        b = bytearray(save.read_bytes())
        slot = next(s for s in range(9) if b[SC.TEAM + 16 * s])
        struct.pack_into("<H", b, SC.TEAM + 16 * slot + 4, game)  # its head
        b[SC.INV_A + 2 * game], b[SC.INV_A + 2 * game + 1] = 1, 1
        struct.pack_into("<H", b, SC.CHECKSUM, SC.checksum(b, game, True))
        save.write_bytes(bytes(b))
        d1, _ = run(exe, tmp, "on", save, on, SAVE_END, BOOT + SAVE)
        if d1.get(game, ("",))[:2] != ("ok_basic", "test_bot") or save.stat().st_size != 0x10000 + 0x9000:
            return f"with ok_basic: slots {d1}"
        d2, dump = run(exe, tmp, "off", save, off, 3000, BOOT)
        row = d2.get(game)
        if not row or row[:2] != ("ok_basic", "test_bot"):
            return f"without ok_basic the map lost its slot: {d2}"
        if not row[3]:
            return f"without ok_basic slot {game} is empty: the team Medabot wears a blank head"
        got = list(T.ram(dump)(inv + 2 * game, 2))
        if got != [1, 1]:
            return f"without ok_basic the worn head's inventory is {got}, expected [1, 1]"
        d3, _ = run(exe, tmp, "back", save, on, 10)
        if d3.get(game, ())[4:] != ("TESTBAT",):
            return f"ok_basic back: slot {game} is {d3.get(game)}"
        print(f"absent mod, worn head: slot {game} keeps its base's bot and the part; the mod back, its bot again")
        return None
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    err = main(sys.argv[1])
    print("FAIL: " + err if err else "PASS")
    sys.exit(1 if err else 0)
