"""The keys of the field 3D view's shape table (platform/pc/port_voxel_shapes.inc).

Usage: py -3.12 tools/native/voxel_keys.py <dumps dir>   (the dumps/ folder voxel_report.py writes)

A key is the FNV hash of an area's collision map and its width in tiles, as read_boxes() makes it (port_voxel.c).
Prints a line for each different map: the key, whether the table has it, and the areas that share it."""
import re
import struct
import sys
from pathlib import Path

TABLE = Path(__file__).resolve().parents[2] / "platform/pc/port_voxel_shapes.inc"


def key(dump):
    d = dump.read_bytes()
    _, _, tw, th = struct.unpack_from("<4i", d, 0)
    h = 2166136261
    for c in d[24:24 + tw * th]:
        h = (h ^ c) * 16777619 & 0xFFFFFFFF
    return (h ^ tw) * 16777619 & 0xFFFFFFFF


def main(dumps):
    table = {int(k, 16) for k in re.findall(r"^\s*\{(0x[0-9A-Fa-f]+)", TABLE.read_text("utf8"), re.M)}
    areas = {}
    for f in sorted(Path(dumps).glob("*.bin")):
        areas.setdefault(key(f), []).append(int(re.search(r"\d+", f.stem)[0]))
    for k, a in sorted(areas.items(), key=lambda e: min(e[1])):
        print(f"0x{k:08X} {'table' if k in table else '-    '} {' '.join(map(str, sorted(a)))}")
    for k in sorted(table - set(areas)):
        print(f"0x{k:08X} in the table, in none of these dumps")


if __name__ == "__main__":
    main(*sys.argv[1:])
