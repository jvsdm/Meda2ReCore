"""The Silver Locket's block does not stay after its quest (src/field/vehicle_menu.c, locket_quest_running). In the
Partsun Rally the quests of STORY_PHASE 9 block it (map script opcode 0x2C, saved in useBlockFlags bit 4) and their last
script frees it. Script 263 (the dog's quest finished from the west side of the woods, area 28) does not, also in the
original game, so the Locket could stay blocked (medabots-expansion issue 11).

A save in phase 9 with the block set: with no such quest running the Vehicle menu starts the Locket; with one running
(255, the dog's) it says "You can't use this now!"; a follower blocks it too.
Usage: test_locket.py <tree> [shots_dir]"""
import shutil
import struct
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import test_save_convert as T  # noqa: E402  (symbols)

CHECKSUM, FIELD, SIZE = 0x103C, 0x1040, 0x1FC3   # wide_test/t.sav (328 bots, 8 KB)
PHASE, BLOCK, FOLLOWER = 0x7FF, 0xC5D, 0xC76
RELEASES = (56, 255, 1016, 1026, 1299, 1429, 1482, 1525, 1969)
OTHERS = (1985, 1024, 996)   # a step of the quest comes before its release: 1978 .. 2011, 969 .. 1024
AT = 3400


def swap8(b):
    return bytearray(b"".join(b[i:i + 8][::-1] for i in range(0, len(b), 8)))


def save(src, running=(), follower=0):
    b = swap8(src)
    for i in RELEASES + OTHERS:
        bit = 0x80 if i % 2 == 0 else 0x08
        at = FIELD + (i >> 1)
        b[at] = b[at] & ~bit if i in running else b[at] | bit
    assert b[FIELD + PHASE] == 9
    b[FIELD + BLOCK] = 0x10
    b[FIELD + FOLLOWER] = follower
    struct.pack_into("<H", b, CHECKSUM, 0)
    struct.pack_into("<H", b, CHECKSUM, sum(b[:SIZE]) & 0xFFFF)
    return bytes(swap8(b))


def main(tree, shots=None):
    tree = Path(tree).resolve()
    exe = tree / "build_native/medabots.exe"
    tmp = Path(tempfile.mkdtemp(prefix="mb_locket_"))
    try:
        keys = [l for l in (tree.parent / "wide_test/kboot.txt").read_text().splitlines()
                if l.split() and l.split()[0].isdigit()]
        # B: the field menu; down x2: Vehicle; A; down: the Locket; A
        for f, k in ((0, 2), (60, 0x80), (80, 0x80), (110, 1), (190, 0x80), (220, 1)):
            keys += [f"{AT + f} {k:x}", f"{AT + f + 5} 0"]
        (tmp / "k.txt").write_text("\n".join(keys) + "\n")
        (tmp / "no_mods").mkdir()
        src = (tree.parent / "wide_test/t.sav").read_bytes()
        sym = T.symbols(tree)
        mode = [sym[n] - 0x03000000 for n in ("gGameMode", "gGameState", "gGameSubState")]

        def case(name, running, follower=0):
            (tmp / f"{name}.sav").write_bytes(save(src, running, follower))
            r = subprocess.run([str(exe), "--hidden", "--mute", "--save", str(tmp / f"{name}.sav"), "--mods",
                                str(tmp / "no_mods"), "--keys", str(tmp / "k.txt"), "--frames", str(AT + 228),
                                "--dump", str(tmp / f"{name}.dmp"), "--shot", str(tmp / f"{name}.bmp")], cwd=exe.parent,
                               capture_output=True, text=True, timeout=300)
            if r.returncode:
                return name, f"exit {r.returncode} {r.stderr[-200:]}"
            b = (tmp / f"{name}.dmp").read_bytes()
            iw = b[b.index(b"\n", 8) + 1:][0x400 + 0x400 + 0x18000 + 0x400 + 0x40000:][:0x8000]
            return name, tuple(struct.unpack_from("<I", iw, o)[0] for o in mode)

        cases = [("finished", ()), ("dog", (255,)), ("tour", (1985,)), ("last_part", (996,)), ("follower", (), 1)]
        with ThreadPoolExecutor(5) as ex:
            got = dict(ex.map(lambda c: case(*c), cases))
        if shots:
            for p in tmp.glob("*.bmp"):
                shutil.copy(p, Path(shots) / p.name)
        print(got)
        no = {n: got[n] for n, *_ in cases if n != "finished"}
        for n, g in no.items():
            if isinstance(g, str) or g[2] not in (0xF, 0x10):
                return f"{n}: the Locket is not refused {g}"
        if isinstance(got["finished"], str) or got["finished"][:2] == no["dog"][:2]:
            return f"no quest running and the Locket is still refused {got['finished']}"
        return None
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    err = main(sys.argv[1], sys.argv[2] if len(sys.argv) > 2 else None)
    print("FAIL: " + err if err else "PASS")
    sys.exit(1 if err else 0)
