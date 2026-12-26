"""tools/native/release_audit.py: a file holding 100 bytes of a ROM is found; a zero fill or a plain count 0, 1, 2...
is not proof; an allowed block (release_allow.txt) passes; a .sav, game.bin or .gba must not ship; a folder with
nothing of the ROM is ok.

Usage: py -3.12 tools/native/tests/test_release_audit.py [tree]   (uses this repo's baserom.gba)"""
import random
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import release_audit as A  # noqa: E402

ROM = HERE.parents[2] / "baserom.gba"


def bps_num(n):
    out = bytearray()
    while True:
        x = n & 0x7F
        n >>= 7
        if n == 0:
            out.append(0x80 | x)
            return bytes(out)
        out.append(x)
        n -= 1


def bps_with_literal(data):
    """A BPS from an empty source to data: one TargetRead action (the CRCs are not checked by the audit)."""
    body = b"BPS1" + bps_num(0) + bps_num(len(data)) + bps_num(0) + bps_num(((len(data) - 1) << 2) | 1) + data
    return body + bytes(12)


def findings(paths):
    out = []
    A.audit(paths, [ROM], out=out.append)
    return [m for m in out if m != "ok" and not m.endswith("findings")]


def main():
    if not ROM.exists():
        return "no baserom.gba"
    rom = ROM.read_bytes()
    rnd = random.Random(7)
    noise = bytes(rnd.randrange(256) for _ in range(4096))
    at = 0x4F2E60 + 5   # a palette run, not aligned
    tmp = Path(tempfile.mkdtemp(prefix="mb_audit_"))
    (tmp / "clean").mkdir()
    (tmp / "clean" / "a.bin").write_bytes(noise + bytes(256) + noise)
    if findings([tmp / "clean"]):
        return f"clean folder flagged: {findings([tmp / 'clean'])}"
    (tmp / "copy.bin").write_bytes(noise[:13] + rom[at:at + 100] + noise)
    if not findings([tmp / "copy.bin"]):
        return "100 ROM bytes not found"
    # a run of the other ROM's code (below 0xA0000: the engine both games share) is no evidence
    (tmp / "code.bin").write_bytes(noise[:13] + rom[0x3A000:0x3A100] + noise)
    if findings([tmp / "code.bin"]):
        return "a run of the ROM's code region is flagged"
    (tmp / "count.bin").write_bytes(noise[:7] + bytes(range(256)) + noise[:7])
    if findings([tmp / "count.bin"]):
        return "a plain count 0, 1, 2... is flagged (identity tables are in any program)"
    import struct
    (tmp / "count16.bin").write_bytes(noise[:7] + struct.pack("<256H", *range(4, 260)) + noise[:7])
    if findings([tmp / "count16.bin"]):
        return "a 16-bit count 4, 5, 6... is flagged"
    allow = A.allowed_blocks()
    if not allow:
        return "release_allow.txt has no blocks"
    block = next(iter(allow))
    (tmp / "allowed.bin").write_bytes(noise[:64] + block + noise[:64])
    if findings([tmp / "allowed.bin"]) and block in rom:
        return "an allowed block is flagged"
    # a BPS patch: what it carries are its TargetRead literals; ROM bytes there are found, a clean patch passes
    (tmp / "patches").mkdir()
    (tmp / "patches" / "dirty.bps").write_bytes(bps_with_literal(noise[:20] + rom[at:at + 200] + noise[:20]))
    (tmp / "patches" / "clean.bps").write_bytes(bps_with_literal(noise[:300]))
    msgs = findings([tmp / "patches"])
    if len(msgs) != 1 or "dirty.bps" not in msgs[0]:
        return f"patches: {msgs}"
    # a block that is also in a version of the same game (--same: the engine both games share) is no evidence
    out = []
    A.audit([tmp / "copy.bin"], [ROM], out=out.append, same=[ROM])
    if out != ["ok"]:
        return f"a block of a --same ROM is flagged: {out}"
    for bad in ("x.sav", "game.bin", "y.gba"):
        (tmp / "bad").mkdir(exist_ok=True)
        (tmp / "bad" / bad).write_bytes(noise)
    msgs = findings([tmp / "bad"])
    if len(msgs) != 3:
        return f"forbidden files: {msgs}"
    print("ok: ROM run found, zero fill and allowed blocks pass, .sav / game.bin / .gba refused")
    return None


if __name__ == "__main__":
    err = main()
    if err:
        print("FAIL: " + err)
        sys.exit(1)
