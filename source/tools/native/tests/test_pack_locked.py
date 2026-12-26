"""Packs absent, a finished save of the NAVI ruleset (src/menu/save_slots.c locked slots): it cannot be the source of
a NEW GAME+ (that would play NAVI without its bots).

A release-like folder (Rokusho only, no pack). Slot 01: t.sav (the post-game, phase 9) with ruleset navi and three
of head 5 (a marker); slot 03: t.sav with ruleset expanded and no head 5 (a valid save, so the title's menu is the
usual one). NEW GAME, slot 02, NEW GAME+, A on the first save the list offers: slot 03, not the locked slot 01 (no head
5 in the new game; a game part of t.sav came over, so a NEW GAME+ did start).

Usage: py -3.12 tools/native/tests/test_pack_locked.py <tree>"""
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
from test_mod_ngplus import KEYS, FRAMES  # noqa: E402  (NEW GAME, slot 02, NEW GAME+, the first source)

sys.path.insert(0, str(T.MEDABOTS / "tools"))
import save_convert as SC  # noqa: E402

MARK = 5


def write(src, path, game, heads):
    b = bytearray(src)
    b[SC.INV_A + 2 * MARK], b[SC.INV_A + 2 * MARK + 1] = heads, 0
    struct.pack_into("<H", b, SC.CHECKSUM, SC.checksum(b, game, True))
    path.write_bytes(bytes(b))


def main(tree):
    tree = Path(tree).resolve()
    if not list((tree / "build_native/packs").glob("*.rcp")):
        return "no build_native/packs: the build did not split the packs"
    game = int(T.flags(tree)["NUM_GAME_MEDABOTS"])
    inv = T.symbols(tree)["gMedapartInventory"]
    tmp = Path(tempfile.mkdtemp(prefix="mb_packlock_"))
    try:
        exe = package(tree, tmp / "p")
        slots = tmp / "slots"
        slots.mkdir()
        conv = tmp / "t.sav"
        r = subprocess.run([str(tree / "build_native/medabots.exe"), "--hidden", "--mute", "--frames", "1",
                            "--save-convert", str(tree.parent / "wide_test/t.sav"), str(conv)],
                           cwd=tree / "build_native", timeout=120)
        if r.returncode or not conv.exists():
            return f"--save-convert: exit {r.returncode}"
        src = conv.read_bytes()
        carried = max(i for i in range(1, 120) if i != MARK and src[SC.INV_A + 2 * i])  # a game bot's head
        write(src, slots / "slot01.sav", game, 3)
        (slots / "slot01.ini").write_text("ruleset = navi\n")
        write(src, slots / "slot03.sav", game, 0)
        (slots / "slot03.ini").write_text("ruleset = expanded\n")
        script = tmp / "fr.txt"
        script.write_text(f"drop {ROKUSHO}\nplay\n", encoding="utf-8")
        kf, dump = tmp / "k.txt", tmp / "d.dmp"
        kf.write_text("".join(f"{a} {k:x}\n{a + 6} 0\n" for a, k in KEYS))
        r = subprocess.run([str(exe), "--hidden", "--mute", "--slots", str(slots) + "/", "--options",
                            str(tmp / "o.ini"), "--first-run-script", str(script), "--keys", str(kf), "--frames",
                            str(FRAMES), "--dump", str(dump)], cwd=exe.parent, capture_output=True, text=True,
                           timeout=600)
        if r.returncode:
            return f"exit {r.returncode}: {r.stderr[-300:]}"
        ram = T.ram(dump)
        if not ram(inv + 2 * carried, 1)[0]:
            return f"no NEW GAME+ started (head {carried} not carried): keys or frames off"
        if ram(inv + 2 * MARK, 1)[0]:
            return "the NEW GAME+ came from slot 01, a NAVI save whose pack is absent"
        print("NEW GAME+: the locked NAVI save is passed over; it starts from the expanded one")
        return None
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    err = main(sys.argv[1])
    print("FAIL: " + err if err else "PASS")
    sys.exit(1 if err else 0)
