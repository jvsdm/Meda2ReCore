"""Packs absent, a save that has their parts (platform/pc/port_mods_apply.c packs_inv_hide): in a folder laid out as
the release with Rokusho (USA) only (no pack imported), t.sav as the port converts it, its first team Medabot wearing
the head of Navi bot 182 (one owned, in use) and two heads of Navi bot 200 in the inventory (not worn).

Continue to the field: bot 182 stands in as a game bot (present, its head kept: 1 owned, 1 in use), bot 200 is absent
and its heads hidden (0 in RAM). Save in the game: the file keeps both (182: 1/1, 200: 2/0), nothing lost.

Usage: py -3.12 tools/native/tests/test_pack_worn.py <tree>"""
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import test_save_convert as T  # noqa: E402
from test_mod_slots import BOOT, SAVE, SAVE_END  # noqa: E402
from test_packs import ROKUSHO, package  # noqa: E402

sys.path.insert(0, str(T.MEDABOTS / "tools"))
import save_convert as SC  # noqa: E402

WORN, KEPT = 182, 200


def main(tree):
    tree = Path(tree).resolve()
    if not list((tree / "build_native/packs").glob("*.rcp")):
        return "no build_native/packs: the build did not split the packs"
    game = int(T.flags(tree)["NUM_GAME_MEDABOTS"])
    inv = T.symbols(tree)["gMedapartInventory"]
    tmp = Path(tempfile.mkdtemp(prefix="mb_packworn_"))
    try:
        exe = package(tree, tmp / "p")
        save = tmp / "s.sav"
        r = subprocess.run([str(tree / "build_native/medabots.exe"), "--hidden", "--mute", "--frames", "1",
                            "--save-convert", str(tree.parent / "wide_test/t.sav"), str(save)],
                           cwd=tree / "build_native", timeout=120)
        if r.returncode or not save.exists():
            return f"--save-convert: exit {r.returncode}"
        b = bytearray(save.read_bytes())
        slot = next(s for s in range(9) if b[SC.TEAM + 16 * s])
        struct.pack_into("<H", b, SC.TEAM + 16 * slot + 4, WORN)  # its head
        b[SC.INV_A + 2 * WORN], b[SC.INV_A + 2 * WORN + 1] = 1, 1
        b[SC.INV_A + 2 * KEPT], b[SC.INV_A + 2 * KEPT + 1] = 2, 0
        struct.pack_into("<H", b, SC.CHECKSUM, SC.checksum(b, game, True))
        save.write_bytes(bytes(b))
        script = tmp / "fr.txt"
        script.write_text(f"drop {ROKUSHO}\nplay\n", encoding="utf-8")
        kf = tmp / "k.txt"
        kf.write_text("".join(f"{a} {k:x}\n" for a, k in BOOT + SAVE))
        dump, bots = tmp / "d.dmp", tmp / "b.txt"
        r = subprocess.run([str(exe), "--hidden", "--mute", "--save", str(save), "--options", str(tmp / "o.ini"),
                            "--first-run-script", str(script), "--keys", str(kf), "--frames", str(SAVE_END),
                            "--dump", str(dump), "--bots-dump", str(bots)], cwd=exe.parent, capture_output=True,
                           text=True, timeout=600)
        if r.returncode:
            return f"exit {r.returncode}: {r.stderr[-300:]}"
        if f"bot {WORN} (its pack is absent) worn by the team: stands in" not in r.stderr:
            return f"bot {WORN} did not stand in: {r.stderr[-300:]}"
        absent = {int(x) for x in bots.read_text().split()}
        if WORN in absent or KEPT not in absent:
            return f"absent ids: {WORN} in {WORN in absent}, {KEPT} in {KEPT in absent}"
        ram = T.ram(dump)
        if list(ram(inv + 2 * WORN, 2)) != [1, 1] or list(ram(inv + 2 * KEPT, 2)) != [0, 0]:
            return f"RAM inventory: {WORN} {list(ram(inv + 2 * WORN, 2))}, {KEPT} {list(ram(inv + 2 * KEPT, 2))}"
        saved = save.read_bytes()
        if saved == bytes(b):
            return "the game did not save (the file is as it was written before the run)"
        got = (list(saved[SC.INV_A + 2 * WORN:SC.INV_A + 2 * WORN + 2]),
               list(saved[SC.INV_A + 2 * KEPT:SC.INV_A + 2 * KEPT + 2]))
        if got != ([1, 1], [2, 0]):
            return f"saved inventory {got}, expected ([1, 1], [2, 0])"
        print(f"no packs: worn Navi head {WORN} stands in and stays; Navi parts {KEPT} hidden, saved back whole")
        return None
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    err = main(sys.argv[1])
    print("FAIL: " + err if err else "PASS")
    sys.exit(1 if err else 0)
