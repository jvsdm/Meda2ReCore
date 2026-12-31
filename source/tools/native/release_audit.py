"""Release audit: a package must hold nothing of a game ROM (LEGAL.md). Checks a folder (or files) for

  - files that must never ship: ROM images, saves, savestates, patches other than patches/*.bps, the game cache;
  - runs of ROM bytes: every aligned 32-byte block of each file (skipping blocks of few distinct bytes, such as
    zeros or a flat fill, or a plain count n, n+1, n+2... of bytes, 16- or 32-bit words; and a ROM's code, below
    0xA0000) is looked up among all 32-byte windows of each ROM given; a copied run of 63 bytes or more
    always contains such a block. Blocks listed in release_allow.txt (with why each is not game content) pass.

A BPS patch is scanned for what it carries itself: its literal (TargetRead) bytes.

Usage: py -3.12 tools/native/release_audit.py PATH... --rom ROM [--rom ROM ...] [--same ROM ...]
(--rom: the other games' ROMs that must not be in it; --same: the game's own versions, whose blocks are no proof)
Prints each finding and "ok" or "N findings"; exit 1 if any."""
import argparse
import sys
from pathlib import Path

import numpy as np

W = 32                      # block size
MIN_DISTINCT = 8            # a block with fewer distinct byte values is not evidence
CODE_END = 0xA0000             # below: a ROM's code (the engine the games share), no evidence of its content
FORBIDDEN_EXT = {".gba", ".gb", ".gbc", ".agb", ".sav", ".srm", ".ss0", ".ss1", ".ss2", ".ss3", ".state", ".ips",
                 ".ups", ".sgm", ".elf", ".map"}
FORBIDDEN_NAMES = {"game.bin", "portable.txt", "options.ini", "baserom.gba"}
MULT = np.array([0x9E3779B97F4A7C15, 0xC2B2AE3D27D4EB4F, 0x165667B19E3779F9, 0x27D4EB2F165667C5],
                dtype=np.uint64)


def lanes(data, offsets):
    """The 4 little-endian u64 lanes of the 32 bytes at each offset (offsets: int64 array)."""
    a = np.frombuffer(data, dtype=np.uint8)
    out = np.zeros(len(offsets), dtype=np.uint64)
    for k in range(4):
        idx = offsets[:, None] + (8 * k + np.arange(8))[None, :]
        b = a[idx].astype(np.uint64)
        v = np.zeros(len(offsets), dtype=np.uint64)
        for j in range(8):
            v |= b[:, j] << np.uint64(8 * j)
        out += v * MULT[k]
    return out


def rom_index(path):
    data = Path(path).read_bytes()
    n = len(data) - W + 1
    hashes = []
    step = 1 << 20
    for s in range(0, n, step):
        hashes.append(lanes(data, np.arange(s, min(n, s + step), dtype=np.int64)))
    h = np.concatenate(hashes)
    order = np.argsort(h, kind="stable")
    return data, h[order], order


ALLOW_FILE = Path(__file__).with_name("release_allow.txt")


def allowed_blocks(path=ALLOW_FILE):
    out = set()
    if path.exists():
        for line in path.read_text(encoding="utf-8").splitlines():
            if line.strip() and not line.startswith("#"):
                out.add(bytes.fromhex(line.split()[0]))
    return out


def scan(file_bytes, rom, allow=frozenset(), code_end=CODE_END):
    """[(file offset, rom offset)] of blocks of file_bytes found in rom (at or above code_end)."""
    data, sorted_h, order = rom
    n = len(file_bytes) // W
    if n == 0:
        return []
    offs = np.arange(n, dtype=np.int64) * W
    a = np.frombuffer(file_bytes, dtype=np.uint8)[: n * W].reshape(n, W)
    srt = np.sort(a, axis=1)
    distinct = 1 + (np.diff(srt.astype(np.int16), axis=1) != 0).sum(axis=1)
    # 0, 1, 2... (bytes, 16-bit words in either byte order, 32-bit words): an identity table, in any program
    counting = (np.diff(a.astype(np.int16), axis=1) == 1).all(axis=1)
    for words in ("<u2", ">u2", "<u4"):
        counting |= (np.diff(a.view(words).astype(np.int64), axis=1) == 1).all(axis=1)
    keep = (distinct >= MIN_DISTINCT) & ~counting
    offs = offs[keep]
    if len(offs) == 0:
        return []
    h = lanes(file_bytes, offs)
    pos = np.searchsorted(sorted_h, h)
    pos[pos >= len(sorted_h)] = 0
    hit = sorted_h[pos] == h
    found = []
    for fo, p in zip(offs[hit], pos[hit]):
        ro = int(order[p])
        if ro >= code_end and file_bytes[fo:fo + W] == data[ro:ro + W] and file_bytes[fo:fo + W] not in allow:
            found.append((int(fo), ro))
    return found


def runs(found):
    """Consecutive blocks merged: [(file start, file end, rom start)]."""
    out = []
    for fo, ro in found:
        if out and fo == out[-1][1] and ro == out[-1][2] + (out[-1][1] - out[-1][0]):
            out[-1] = (out[-1][0], fo + W, out[-1][2])
        else:
            out.append((fo, fo + W, ro))
    return out


def bps_num(p, i):
    n, shift = 0, 1
    while i < len(p):
        x = p[i]
        i += 1
        n += (x & 0x7F) * shift
        if x & 0x80:
            break
        shift <<= 7
        n += shift
    return n, i


def bps_literals(p):
    """The bytes a BPS patch carries itself (TargetRead actions), one after another; the rest of a patch only copies
    from the source or the target. Not a BPS: the file as it is."""
    if p[:4] != b"BPS1":
        return p
    end = len(p) - 12
    _, i = bps_num(p, 4)
    _, i = bps_num(p, i)
    meta, i = bps_num(p, i)
    i += meta
    out = bytearray()
    while i < end:
        d, i = bps_num(p, i)
        kind, length = d & 3, (d >> 2) + 1
        if kind == 1:
            out += p[i:i + length]
            i += length
        elif kind >= 2:
            _, i = bps_num(p, i)
    return bytes(out)


def files_of(paths):
    for p in paths:
        p = Path(p)
        if p.is_dir():
            yield from (q for q in sorted(p.rglob("*")) if q.is_file())
        elif p.is_file():
            yield p


def audit(paths, roms, out=print, same=()):
    """same: ROMs of the game itself (its other versions): a block also found there is the shared engine or the
    game's own content, not the other ROM's."""
    findings = 0
    indexed = [(Path(r).name, rom_index(r)) for r in roms]
    same_ix = [rom_index(r) for r in same]
    allow = allowed_blocks()
    for f in files_of(paths):
        name = f.name.lower()
        if f.suffix.lower() in FORBIDDEN_EXT or name in FORBIDDEN_NAMES:
            out(f"{f}: must not ship ({f.suffix or name})")
            findings += 1
            continue
        body = f.read_bytes()
        if f.suffix.lower() == ".bps":   # what a patch carries: its literal bytes
            body = bps_literals(body)
        # the game's own versions count whole, code included: the engine sits lower in them than in a longer ROM
        own = {fo for ix in same_ix for fo, _ in scan(body, ix, code_end=0)}
        for rname, rom in indexed:
            rs = runs([(fo, ro) for fo, ro in scan(body, rom, allow) if fo not in own])
            if rs:
                total = sum(e - s for s, e, _ in rs)
                first = ", ".join(f"0x{s:X}-0x{e:X} (ROM 0x{r:X})" for s, e, r in rs[:4])
                out(f"{f}: {total} bytes of {rname} in {len(rs)} runs: {first}{' ...' if len(rs) > 4 else ''}")
                findings += 1
    out("ok" if not findings else f"{findings} findings")
    return findings


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("paths", nargs="+")
    ap.add_argument("--rom", action="append", default=[], required=True)
    ap.add_argument("--same", action="append", default=[], help="a version of the game itself (not evidence)")
    a = ap.parse_args(argv)
    return 1 if audit(a.paths, a.rom, same=a.same) else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
