"""Packs absent, a NEW GAME after the title loaded a save with their parts (platform/pc/port_mods_apply.c
packs_forget): nothing of that save's packs comes along.

A release-like folder (Rokusho only, no pack). Slot 01: t.sav as the port converts it, its team wearing Navi head 182
and two Navi heads 200 in the inventory. The title loads slot 01 behind its menu (182 stands in as a game bot); NEW
GAME, slot 02, the ruleset row the list opens on (A): in the new game bot 182 is absent again (no stand-in carried)
and no head 200 is in the inventory.

Usage: py -3.12 tools/native/tests/test_pack_newgame.py <tree>"""
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import test_save_convert as T  # noqa: E402
from test_packs import ROKUSHO, package  # noqa: E402

sys.path.insert(0, str(T.MEDABOTS / "tools"))
import save_convert as SC  # noqa: E402

WORN, KEPT = 182, 200
# title: START, START, down (NEW GAME), A; slot 02 (the first empty), A; the ruleset the list opens on, A
KEYS = [(2100, 8), (2500, 8), (2600, 0x80), (2700, 1), (3000, 1), (3300, 1)]
FRAMES = 4200


def main(tree):
    tree = Path(tree).resolve()
    if not list((tree / "build_native/packs").glob("*.rcp")):
        return "no build_native/packs: the build did not split the packs"
    game = int(T.flags(tree)["NUM_GAME_MEDABOTS"])
    inv = T.symbols(tree)["gMedapartInventory"]
    tmp = Path(tempfile.mkdtemp(prefix="mb_packng_"))
    try:
        exe = package(tree, tmp / "p")
        slots = tmp / "slots"
        slots.mkdir()
        src = slots / "slot01.sav"
        r = subprocess.run([str(tree / "build_native/medabots.exe"), "--hidden", "--mute", "--frames", "1",
                            "--save-convert", str(tree.parent / "wide_test/t.sav"), str(src)],
                           cwd=tree / "build_native", timeout=120)
        if r.returncode or not src.exists():
            return f"--save-convert: exit {r.returncode}"
        b = bytearray(src.read_bytes())
        slot = next(s for s in range(9) if b[SC.TEAM + 16 * s])
        struct.pack_into("<H", b, SC.TEAM + 16 * slot + 4, WORN)
        b[SC.INV_A + 2 * WORN], b[SC.INV_A + 2 * WORN + 1] = 1, 1
        b[SC.INV_A + 2 * KEPT], b[SC.INV_A + 2 * KEPT + 1] = 2, 0
        struct.pack_into("<H", b, SC.CHECKSUM, SC.checksum(b, game, True))
        src.write_bytes(bytes(b))
        (slots / "slot01.ini").write_text("ruleset = expanded\n")
        script = tmp / "fr.txt"
        script.write_text(f"drop {ROKUSHO}\nplay\n", encoding="utf-8")
        kf, dump, bots = tmp / "k.txt", tmp / "d.dmp", tmp / "b.txt"
        kf.write_text("".join(f"{a} {k:x}\n{a + 6} 0\n" for a, k in KEYS))
        r = subprocess.run([str(exe), "--hidden", "--mute", "--slots", str(slots) + "/", "--options",
                            str(tmp / "o.ini"), "--first-run-script", str(script), "--keys", str(kf), "--frames",
                            str(FRAMES), "--dump", str(dump), "--bots-dump", str(bots)], cwd=exe.parent,
                           capture_output=True, text=True, timeout=600)
        if r.returncode:
            return f"exit {r.returncode}: {r.stderr[-300:]}"
        if f"bot {WORN} (its pack is absent) worn by the team: stands in" not in r.stderr:
            return "the title did not load slot 01 behind its menu (no stand-in seen): keys or frames off"
        absent = {int(x) for x in bots.read_text().split()}
        if WORN not in absent:
            return f"in the new game bot {WORN} is still standing in (slot 01's stand-in came along)"
        heads = T.ram(dump)(inv + 2 * KEPT, 2)
        if list(heads) != [0, 0]:
            return f"the new game has {list(heads)} of head {KEPT} (slot 01's hidden parts came along)"
        print(f"NEW GAME after slot 01 was loaded: bot {WORN} absent again, no head {KEPT}")
        return None
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    err = main(sys.argv[1])
    print("FAIL: " + err if err else "PASS")
    sys.exit(1 if err else 0)
