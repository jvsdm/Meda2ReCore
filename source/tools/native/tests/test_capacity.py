"""Mods, Task 1: the image has reserved bot slots up to the big save's 2000 ids (Tinpet 2000/2001).

Usage: py -3.12 tools/native/tests/test_capacity.py <tree>   (an Expanded tree built with --mod-slots)
Reads the tree's Makefile (CPPFLAGS), medabots_rokusho.map and medabots_rokusho.gba; no emulator."""
import re
import struct
import sys
from pathlib import Path

CAPACITY = 2000           # SAVE_TINPET_ID: the big save's ids per kind
BASE = 0x08000000


def flags(tree):
    for line in (tree / "Makefile").read_text().splitlines():
        if line.startswith("CPPFLAGS") and ":=" in line:
            return dict(re.findall(r"-D(\w+)=(\w+)", line))
    return {}


def symbols(tree):
    out = {}
    for m in re.finditer(r"^\s+0x([0-9a-f]{8})\s+(\w+)\s*$", (tree / "medabots_rokusho.map").read_text(), re.M):
        out.setdefault(m.group(2), int(m.group(1), 16))
    return out


def main(tree):
    tree = Path(tree)
    f = flags(tree)
    if "NUM_GAME_MEDABOTS" not in f:
        return "NUM_GAME_MEDABOTS missing"
    n, game = int(f["NUM_MEDABOTS"]), int(f["NUM_GAME_MEDABOTS"])
    if n != CAPACITY:
        return f"NUM_MEDABOTS = {n}, expected {CAPACITY}"
    if not 120 <= game < n:
        return f"NUM_GAME_MEDABOTS = {game}"
    if f.get("EXP_BIG_SAVE") != "1":
        return "EXP_BIG_SAVE off: 2000 ids need the big save"
    img = (tree / "medabots_rokusho.gba").read_bytes()
    sym = symbols(tree)

    def u32(a):
        return struct.unpack_from("<I", img, a - BASE)[0]

    names, tiles, data = sym["gMedabotNames"], sym["gMedabotPartSpriteTiles"], sym["gMedapartData"]
    # the Tinpet sits at N / N+1, as in the big save. Only the 122-row tables have Tinpet rows (names / stats have
    # 120 rows plus the bytes that followed them): its battle sprite tiles are the game's (6 pointers, not null)
    for t in (n, n + 1):
        if any(u32(tiles + 24 * t + 4 * k) == 0 for k in range(6)):
            return f"row {t} (Tinpet) has a null sprite tile pointer"
    # the reserved rows: blank name (0xFE), zero stats, graphics never null
    for r in range(game, n):
        if img[u32(names + 4 * r) - BASE] != 0xFE:
            return f"reserved row {r}: name not blank"
        if img[data + 64 * r - BASE:data + 64 * (r + 1) - BASE] != bytes(64):
            return f"reserved row {r}: stats not zero"
        for k in range(6):
            if u32(tiles + 24 * r + 4 * k) == 0:
                return f"reserved row {r}: sprite tile pointer {k} is null"
    # the table list for Task 6
    import json
    mt = tree / "build_native" / "mod_tables.json"
    if not mt.exists():
        return "build_native/mod_tables.json missing"
    tables = {t["symbol"]: t for t in json.loads(mt.read_text())}
    for s in ("gMedapartData", "gMedabotNames", "gMedapartNames", "gMedabotPartSpriteTiles"):
        if s not in tables or tables[s]["rows"] < n + 2:
            return f"mod_tables.json: {s} missing or short"
    print(f"bots: game {game}, reserved {n - game}, Tinpet {n}/{n + 1}")
    return None


if __name__ == "__main__":
    err = main(sys.argv[1])
    print("FAIL: " + err if err else "PASS")
    sys.exit(1 if err else 0)
