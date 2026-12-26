"""Catalog/rom_symbols.txt: the names of the Rokusho (USA) ROM, for the Studio's ROM inspector.

Usage: py tools/gen_rom_symbols.py <medabots_rokusho.map of a matching build>
The build must be byte-identical to Rokusho (USA) (sha1 c4572428...): its linker map then gives every function and
table at its place in the player's ROM. One line per symbol, "AAAAAAAA name" (GBA address, hex), sorted.
"""
import re
import sys
from pathlib import Path

LINE = re.compile(r"^ {16}0x(08[0-9a-f]{6}) {16}([A-Za-z_]\w*)\s*$")


def main(map_file):
    seen = {}
    for line in Path(map_file).read_text(errors="replace").splitlines():
        m = LINE.match(line)
        if m and m.group(2) not in seen:
            seen[m.group(2)] = int(m.group(1), 16)
    out = Path(__file__).resolve().parents[1] / "src/Medabots.Data/Catalog/rom_symbols.txt"
    rows = sorted(seen.items(), key=lambda kv: (kv[1], kv[0]))
    out.write_text("".join(f"{a:08X} {n}\n" for n, a in rows), newline="\n")
    print(f"{len(rows)} symbols -> {out}")


if __name__ == "__main__":
    main(sys.argv[1])
