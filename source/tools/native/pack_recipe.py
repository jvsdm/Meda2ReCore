"""Packs (docs/superpowers/specs/2026-12-10-pacotes-rom-design.md): the content another game's ROM gave the build
(Medarot Navi, Shingata Medarot) taken out of the game image as a recipe the exe replays on the player's own ROM.

For a pack, every piece of the image that came from its ROM becomes an operation:
  COPY     dst, src, len     bytes src..src+len of the ROM, as they are
  FLIP     dst, src, w, h    the LZ77 picture at src, mirrored left-right (4bpp tiles, w x h pixels), stored again as
                             literal-only LZ77 (tools/decomp_navi.py flip_picture)
  RECOLOR  dst, src, lut     the Malias block at src, each 4-bit colour through lut (16 entries: the build's palette
                             bank, tools/mini_palette.py), stored again as literal-only Malias (mini_palette.malias_store)
Each operation is found by search (the build is not re-run): a piece is looked up in the ROM as it is, a mirrored
picture by its pixels among the ROM's pictures, a recoloured block by its transparent pixels and a consistent colour
mapping. The recipe is made for each accepted version of the ROM (Kabuto, Kuwagata) and checked there: replaying it
gives the image's bytes, byte for byte. A piece also found in a version of the game itself (SAME) stays in the image:
it is the game's own.

  Navi:      the pictures of the Navi's molds (labels sNaviImg<N>, tools/decomp_navi.py), through the ELF's symbols.
  Shingata:  gExpBin (tools/build.py + gfx_port.py): its LZ77 and Malias blocks, and raw runs anywhere in the image
             (the part records of its bots in gMedapartData).
Pieces of neither (the user's own art: Windclap, Metal Beetle, Head Scissors) stay.

Output (out dir): <pack>.<version>.rcp and, with --base, the image with every pack's pieces zeroed (the source of the
release's patches/medabots.bps).

Recipe file: "MBRCP1" 0 0, u32 rom CRC32, u32 count, then per op: u8 kind (1 COPY, 2 FLIP, 3 RECOLOR), 3 zero
bytes, u32 dst (image offset), u32 src (ROM offset), then u32 len (COPY), or u16 w, u16 h (FLIP), or 8 bytes of lut
(RECOLOR: lut[2k] | lut[2k+1] << 4). Little-endian.

Usage: py -3.12 tools/native/pack_recipe.py --tree TREE --out DIR [--base IMAGE_OUT]"""
import argparse
import hashlib
import os
import struct
import subprocess
import sys
import zlib
from pathlib import Path

HERE = Path(__file__).resolve().parent
MEDABOTS = Path(os.environ.get("MEDABOTS_DIR", HERE.parents[2] / "Medabots"))   # the generator's repo, the ROMs
sys.path.insert(0, str(MEDABOTS / "tools"))
sys.path.insert(0, str(HERE))
from codecs_gba import compressed_size, lz77_decompress, lz77_store, malias_decompress  # noqa: E402
from mini_palette import malias_store  # noqa: E402
import release_audit  # noqa: E402

GBA = 0x08000000
COPY, FLIP, RECOLOR = 1, 2, 3
SAME = [MEDABOTS / "Medabots - Rokusho (USA).gba", MEDABOTS / "Medabots - Metabee (USA).gba",
        MEDABOTS / "Medabots - Rokusho (Europe).gba", MEDABOTS / "Medabots - Metabee (Europe).gba",
        MEDABOTS / "Medabots - Metabee (Spain).gba", MEDABOTS / "Medarot 2 Core - Kabuto Version.gba",
        MEDABOTS / "Medarot 2 Core - Kuwagata Version.gba"]
PACKS = {
    "navi": {"versions": {"kuwagata": "0100 - Medarot Navi - Kuwagata Version (J)(Eurasia).gba",
                          "kabuto": "0101 - Medarot Navi - Kabuto Version (J)(Eurasia).gba"}},
    "shingata": {"versions": {"kabuto": "1844 - Shingata Medarot - Kabuto Version (J)(Caravan).gba",
                              "kuwagata": "1845 - Shingata Medarot - Kuwagata Version (J)(Caravan).gba"}},
}
EXPBIN_SIZE = 392872   # gExpBin (expansion_eu.bin)
KEEP = HERE / "pack_keep.txt"   # the pieces no recipe explains that stay (the user's own art): sha1, why


def keep_list():
    out = {}
    if KEEP.exists():
        for line in KEEP.read_text(encoding="utf-8").splitlines():
            if line.strip() and not line.startswith("#"):
                h, _, why = line.partition(" ")
                out[h] = why.strip()
    return out


def symbols(tree):
    nm = MEDABOTS / "tools/arm-gcc/bin/arm-none-eabi-nm"
    out = subprocess.run([str(nm), "-n", str(Path(tree) / "medabots_rokusho.elf")], capture_output=True, text=True,
                         check=True).stdout
    syms = []
    for line in out.splitlines():
        w = line.split()
        if len(w) == 3 and w[0].startswith(("08", "09")):
            syms.append((int(w[0], 16) - GBA, w[2]))
    return syms


def block_len(img, at):
    """(kind, length) of an LZ77 / Malias block at at, or (None, 0)."""
    try:
        if img[at:at + 2] == b"Le":
            return "malias", compressed_size(img, at)
        if img[at] == 0x10:
            size = img[at + 1] | img[at + 2] << 8 | img[at + 3] << 16
            if 0 < size <= 0x4000:
                return "lz", compressed_size(img, at)
    except Exception:
        pass
    return None, 0


def flip(px, w, h):
    out = bytearray(px)
    across = w // 8
    for ty in range(h // 8):
        for tx in range(across):
            fr, to = 32 * (ty * across + tx), 32 * (ty * across + across - 1 - tx)
            for row in range(8):
                for b in range(4):
                    v = px[fr + 4 * row + b]
                    out[to + 4 * row + 3 - b] = ((v >> 4) | (v << 4)) & 0xFF
    return bytes(out)


def recolor(payload, lut):
    return bytes(lut[v & 15] | lut[v >> 4] << 4 for v in payload)


class Rom:
    """A pack ROM and its indexes: LZ77 pictures by pixels, Malias blocks by transparency mask."""

    def __init__(self, path):
        self.d = Path(path).read_bytes()
        self.crc = zlib.crc32(self.d)
        self._pics = self._mal = None

    def pointed(self, magic):
        d = self.d
        seen = set()
        for o in range(0, len(d) - 4, 4):
            p = struct.unpack_from("<I", d, o)[0] - GBA
            if 0 <= p < len(d) - 8 and p not in seen and d[p:p + len(magic)] == magic:
                seen.add(p)
                yield p

    def pictures(self):
        if self._pics is None:
            self._pics = {}
            for p in self.pointed(b"\x10"):
                size = self.d[p + 1] | self.d[p + 2] << 8 | self.d[p + 3] << 16
                if 32 <= size <= 0x2000 and size % 32 == 0:
                    try:
                        self._pics.setdefault(hashlib.sha1(lz77_decompress(self.d, p)[0]).digest(), p)
                    except Exception:
                        pass
        return self._pics

    def malias(self):
        if self._mal is None:
            self._mal = {}
            for p in self.pointed(b"Le"):
                try:
                    pay = malias_decompress(self.d, p)[0]
                except Exception:
                    continue
                if 0 < len(pay) <= 0x800:
                    self._mal.setdefault(bytes(1 if v & 15 else 0 for v in pay) + bytes(1 if v >> 4 else 0 for v in pay),
                                         []).append((p, pay))
        return self._mal


def find_op(img, dst, ln, rom):
    data = img[dst:dst + ln]
    src = rom.d.find(data)
    if src >= 0:
        return (COPY, dst, src, ln, 0)
    kind, _ = block_len(img, dst)
    if kind == "lz":
        px = lz77_decompress(img, dst)[0]
        for w in (8, 16, 32, 64):
            for h in (8, 16, 32, 64):
                if w * h // 2 == len(px):
                    s = rom.pictures().get(hashlib.sha1(flip(px, w, h)).digest())
                    if s is not None and lz77_store(flip(lz77_decompress(rom.d, s)[0], w, h)) == data:
                        return (FLIP, dst, s, w, h)
    if kind == "malias":
        pay = malias_decompress(img, dst)[0]
        mask = bytes(1 if v & 15 else 0 for v in pay) + bytes(1 if v >> 4 else 0 for v in pay)
        for s, spay in rom.malias().get(mask, []):
            lut = {}
            if all(lut.setdefault(a, b) == b for x, y in zip(spay, pay) for a, b in ((x & 15, y & 15), (x >> 4, y >> 4))):
                full = [lut.get(k, 0) for k in range(16)]
                if malias_store(recolor(spay, full)) == data:
                    return (RECOLOR, dst, s, full, 0)
    return None


def op_len(op, rom):
    return op[3] if op[0] == COPY else len(replay(op, rom))


def replay(op, rom):
    kind, dst, src, a, b = op
    if kind == COPY:
        return rom.d[src:src + a]
    if kind == FLIP:
        return lz77_store(flip(lz77_decompress(rom.d, src)[0], a, b))
    return malias_store(recolor(malias_decompress(rom.d, src)[0], a))


def write_recipe(path, ops, crc):
    out = bytearray(b"MBRCP1\0\0") + struct.pack("<II", crc, len(ops))
    for kind, dst, src, a, b in ops:
        out += struct.pack("<B3xII", kind, dst, src)
        if kind == COPY:
            out += struct.pack("<I", a)
        elif kind == FLIP:
            out += struct.pack("<HH", a, b)
        else:
            out += bytes(a[2 * k] | a[2 * k + 1] << 4 for k in range(8))
    path.write_bytes(bytes(out))


def in_same(data, same_roms):
    return any(r.find(data) >= 0 for r in same_roms)


def navi_pieces(img, syms):
    out = []
    for at, name in syms:
        if name.startswith("sNaviImg") and name[8:].isdigit():
            kind, n = block_len(img, at)
            out.append((at, n if kind else 32))
    return out


def scan_step(img, start, end, step, rix):
    """(offset, ROM offset) of the 32-byte windows at start, start+step, ... found in the ROM (index rix), with at
    least 8 different bytes."""
    import numpy as np
    data, sorted_h, order = rix
    offs = np.arange(start, end - 32, step, dtype=np.int64)
    h = release_audit.lanes(img, offs)
    pos = np.searchsorted(sorted_h, h)
    pos[pos >= len(sorted_h)] = 0
    out = []
    for o, p in zip(offs[sorted_h[pos] == h], pos[sorted_h[pos] == h]):
        o, r = int(o), int(order[p])
        if img[o:o + 32] == data[r:r + 32] and len(set(img[o:o + 32])) >= 8:
            out.append((o, r))
    return out


def shingata_pieces(img, syms, first_rom, same_idx):
    """The blocks of gExpBin, then raw runs of the ROM anywhere else in the image (not in the game itself)."""
    start = dict((n, a) for a, n in syms)["gExpBin"]
    out, o, end = [], start, start + EXPBIN_SIZE
    while o < end:
        kind, n = block_len(img, o)
        if kind:
            out.append((o, n))
            o += n
            if kind == "lz":
                o = (o + 3) & ~3
            continue
        o += 1
    covered = bytearray(len(img))   # 1: a byte of a block already listed
    for a, n in out:
        covered[a:a + n] = b"\1" * n
    # raw runs: aligned 32-byte blocks of the pack ROM that the game's versions do not have, grown byte by byte
    own = {fo for ix in same_idx for fo, _ in release_audit.scan(img, ix)}
    rd = Path(first_rom).read_bytes()
    rix = release_audit.rom_index(first_rom)
    same_roms = [p.read_bytes() for p in SAME if p.exists()]
    # candidates: aligned 32-byte blocks over the whole image, and every 4th byte inside gExpBin (its 32-byte palettes
    # sit at any word)
    cands = [(fo, ro) for fo, ro in release_audit.scan(img, rix) if fo not in own]
    cands += [c for c in scan_step(img, start, end, 4, rix) if not any(r.find(img[c[0]:c[0] + 32]) >= 0 for r in same_roms)]
    runs = []
    for fo, ro in sorted(set(cands)):
        if all(covered[fo:fo + 32]):
            continue
        if runs and fo < runs[-1][1]:
            continue
        a, r = fo, ro
        while a > 0 and r > 0 and img[a - 1] == rd[r - 1]:
            a, r = a - 1, r - 1
        b, rb = fo + 32, ro + 32
        while b < len(img) and rb < len(rd) and img[b] == rd[rb]:
            b, rb = b + 1, rb + 1
        runs.append((a, b))
    # each run is one place of the ROM: runs side by side in the image stay apart (cut where the one before ends);
    # the bytes of listed blocks are left to the block
    pieces = []
    for a, b in sorted(runs):
        if pieces and a < pieces[-1][1]:
            a = pieces[-1][1]
        while a < b and covered[a]:
            a += 1
        while b > a and covered[b - 1]:
            b -= 1
        if b > a:
            pieces.append((a, b))
    return out + [(a, b - a) for a, b in pieces]


def build(tree, out, base=None, log=print, write_keep=False):
    tree, out = Path(tree), Path(out)
    out.mkdir(parents=True, exist_ok=True)
    img = (tree / "medabots_rokusho.gba").read_bytes()
    syms = symbols(tree)
    same_roms = [p.read_bytes() for p in SAME if p.exists()]
    same_idx = None
    zero, report = [], {}
    keep, unexplained, new_keep = keep_list(), [], []
    for pack, spec in PACKS.items():
        first = MEDABOTS / next(iter(spec["versions"].values()))
        if pack == "navi":
            pieces = navi_pieces(img, syms)
        else:
            if same_idx is None:
                same_idx = [release_audit.rom_index(p) for p in SAME if p.exists()]
            pieces = shingata_pieces(img, syms, first, same_idx)
        pieces = [(a, n) for a, n in pieces if not in_same(img[a:a + n], same_roms)]
        total = sum(n for _, n in pieces)
        for version, fname in spec["versions"].items():
            rom = Rom(MEDABOTS / fname)
            ops, missing = [], []
            for dst, ln in pieces:
                op = find_op(img, dst, ln, rom)
                (ops.append(op) if op else missing.append((dst, ln)))
            for op in ops:
                n = op_len(op, rom)
                if replay(op, rom) != img[op[1]:op[1] + n]:
                    raise SystemExit(f"{pack}/{version}: replay differs at 0x{op[1]:X}")
            counts = {k: sum(1 for o in ops if o[0] == k) for k in (COPY, FLIP, RECOLOR)}
            log(f"{pack}/{version}: {len(pieces)} pieces, {total} B: {counts[COPY]} COPY, {counts[FLIP]} FLIP, "
                f"{counts[RECOLOR]} RECOLOR; not from the ROM (kept): {len(missing)} pieces, "
                f"{sum(n for _, n in missing)} B")
            write_recipe(out / f"{pack}.{version}.rcp", ops, rom.crc)
            report[(pack, version)] = (ops, missing)
            spots = sorted((o[1], op_len(o, rom)) for o in ops)
            if version == next(iter(spec["versions"])):
                zero += spots
                first_spots = spots
                for dst, ln in missing:   # not explained: allowed only when reviewed (pack_keep.txt)
                    h = hashlib.sha1(img[dst:dst + ln]).hexdigest()
                    if h not in keep:
                        unexplained.append(f"{pack} 0x{dst:X} ({ln} B) sha1 {h}")
                        new_keep.append(f"{h} {pack}: 0x{dst + GBA:08X}, {ln} B")
            elif spots != first_spots:   # both versions must take out the same pieces
                raise SystemExit(f"{pack}/{version}: its pieces are not the same as the first version's")
    if unexplained:
        if write_keep:   # --write-keep: add them for review (then say why on each line)
            with KEEP.open("a", encoding="utf-8") as f:
                f.write("\n".join(new_keep) + "\n")
        else:
            raise SystemExit("pieces of the packs' region no recipe explains (stop: converted content would ship; "
                             "review, then tools/native/pack_keep.txt):\n  " + "\n  ".join(unexplained[:20]))
    if base:
        b = bytearray(img)
        for dst, ln in zero:
            b[dst:dst + ln] = bytes(ln)
        Path(base).write_bytes(bytes(b))
        log(f"base image: {sum(n for _, n in zero)} B zeroed -> {base}")
    return report


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--tree", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--base")
    ap.add_argument("--write-keep", action="store_true", help="add the unexplained pieces to pack_keep.txt (review!)")
    a = ap.parse_args(argv)
    build(a.tree, a.out, a.base, write_keep=a.write_keep)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
