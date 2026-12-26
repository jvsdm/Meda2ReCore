"""Mods, final review: NEW GAME+ keeps each mod part on its own bot.

Usage: py -3.12 tools/native/tests/test_mod_ngplus.py <tree>   (a tree built with --mod-slots --version-rulesets;
wide_test/t.sav next to it: a save at story phase 9, the post-game, so it can start a NEW GAME+).
Slot 01 is t.sav as the port converts it, with a slot map in another order than the mods' folders give
(NUM_GAME_MEDABOTS = ok_two's beta, + 1 ok_basic's test_bot, + 2 ok_two's alpha) and 3 of beta's heads. NEW GAME,
slot 02, NEW GAME+, slot 01: the new game's map keeps beta in its slot, beta has the 3 heads and test_bot none; a game
part of t.sav came over too (the carry happened).
Run twice: alone, and with slot 03 a newer EXPANDED save (the one the title loads): the mods' parts still carry
(ngplus_take reads the finished save in its own ruleset, not the title's)."""
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import test_save_convert as T  # noqa: E402  (flags, symbols, ram, MEDABOTS)

sys.path.insert(0, str(T.MEDABOTS / "tools"))
import save_convert as SC  # noqa: E402

FIX = HERE / "mods"
MODMAP = 0x6000  # PORT_SAVE_MODMAP_OFS
# title: START, START, down (NEW GAME), A; slot 02 (the first empty), A; the rulesets: down (CUSTOM), down (NEW GAME+), A;
# slot 01, A
KEYS = [(2100, 8), (2500, 8), (2600, 0x80), (2700, 1), (3000, 1), (3200, 0x80), (3250, 0x80), (3300, 1), (3400, 1)]
FRAMES = 4600


def main(tree, newer_expanded=False):
    tree = Path(tree).resolve()
    f = T.flags(tree)
    game, n = int(f["NUM_GAME_MEDABOTS"]), int(f["NUM_MEDABOTS"])
    exe = tree / "build_native/medabots.exe"
    inv = T.symbols(tree)["gMedapartInventory"]
    stride = ((n + 3) & ~3) * 2
    tmp = Path(tempfile.mkdtemp(prefix="mb_ngp_"))
    try:
        slots, mods = tmp / "slots", tmp / "mods"
        slots.mkdir()
        for name in ("ok_basic", "ok_two"):
            shutil.copytree(FIX / name, mods / name)
        src = slots / "slot01.sav"
        r = subprocess.run([str(exe), "--hidden", "--mute", "--frames", "1", "--save-convert",
                            str(tree.parent / "wide_test/t.sav"), str(src)], cwd=exe.parent, timeout=120)
        if r.returncode or not src.exists():
            return f"--save-convert: exit {r.returncode}"
        b = bytearray(src.read_bytes())
        carried = max(i for i in range(1, game) if b[SC.INV_A + 2 * i])  # a game head the save owns (not a new game's)
        b[MODMAP:] = b"\xff" * (len(b) - MODMAP)
        text = f"MBMODS1\n{game} ok_two beta\n{game + 1} ok_basic test_bot\n{game + 2} ok_two alpha\n".encode()
        b[MODMAP:MODMAP + len(text) + 1] = text + b"\0"
        for k in range(3):
            b[SC.INV_A + 2 * (game + k)] = 3 if k == 0 else 0
            b[SC.INV_A + 2 * (game + k) + 1] = 0
        struct.pack_into("<H", b, SC.CHECKSUM, SC.checksum(b, game, True))
        src.write_bytes(bytes(b))
        (slots / "slot01.ini").write_text("ruleset = custom\ntime = 1000\n")  # mods play in CUSTOM, not the game's
        if newer_expanded:  # the title loads the newest save: a game ruleset, where no mod plays
            (slots / "slot03.sav").write_bytes(bytes(b))
            (slots / "slot03.ini").write_text("ruleset = expanded\ntime = 2000\n")
        kf, dump, md = tmp / "k.txt", tmp / "d.dmp", tmp / "m.txt"
        kf.write_text("".join(f"{a} {k:x}\n{a + 6} 0\n" for a, k in KEYS))
        r = subprocess.run([str(exe), "--hidden", "--mute", "--slots", str(slots) + "/", "--mods", str(mods),
                            "--keys", str(kf), "--frames", str(FRAMES), "--dump", str(dump), "--mods-dump", str(md)],
                           cwd=exe.parent, capture_output=True, text=True, timeout=600)
        if r.returncode or not dump.exists() or not md.exists():
            return f"run: exit {r.returncode}\n{r.stderr[-400:]}"
        rows = {}
        for line in md.read_text(encoding="utf-8").splitlines():
            slot, mod, key = line.split(" ", 5)[:3]
            rows[(mod, key)] = int(slot)
        g = T.ram(dump)
        heads = lambda i: g(inv + 2 * i, 1)[0]  # noqa: E731  (kind 0: heads)
        if not heads(carried):
            return f"the NEW GAME+ did not start with t.sav's parts (no head {carried}): keys or frames off"
        beta, test_bot = rows.get(("ok_two", "beta")), rows.get(("ok_basic", "test_bot"))
        if beta != game:
            return f"the new game's map puts beta in slot {beta}, the finished save had it in {game}"
        if heads(beta) != 3 or heads(test_bot):
            return f"after NEW GAME+ beta has {heads(beta)} heads (3 expected), test_bot {heads(test_bot)} (0 expected)"
        print(f"NEW GAME+{' (newer EXPANDED save)' if newer_expanded else ''}: beta keeps slot {game} and its 3 heads,"
              f" test_bot none; game head {carried} carried")
        return None
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    err = main(sys.argv[1]) or main(sys.argv[1], newer_expanded=True)
    print("FAIL: " + err if err else "PASS")
    sys.exit(1 if err else 0)
