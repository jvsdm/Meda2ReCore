"""The Native's save (64 KB, big save) back to an 8 KB EEPROM save of the same bot list (the Expanded's, mGBA's).

    py -3.12 tools/native/save_to_8k.py SLOT.sav --tree TREE --out OLD.sav

TREE: the generated tree the Native was built from (its bot_ids.json: the game's bots). The 8 KB save has no mod
slots: parts of mod bots (ids from the game's bot count to 1999) are dropped, and the tool says how many. A team
Medabot built with a mod part cannot go back: take the part off in the game first (the tool stops and says which).
The slot map of the mods (from 0x6000 in the file) has no place in the 8 KB save and is dropped with them.
The conversion itself is ../Medabots/tools/save_convert.py --big-save-from (the same one the Native does the other
way round when it opens an 8 KB save).
"""
import argparse
import json
import struct
import subprocess
import sys
from pathlib import Path

MEDABOTS = Path(__file__).resolve().parents[3] / "Medabots"
sys.path.insert(0, str(MEDABOTS / "tools"))
import save_convert as SC  # noqa: E402


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("sav")
    ap.add_argument("--tree", required=True)
    ap.add_argument("--out", required=True)
    a = ap.parse_args()
    ids = Path(a.tree) / "bot_ids.json"
    game = max(json.load(open(ids, encoding="utf-8")).values()) + 1
    b = SC.read_save(a.sav, True)
    inv, stride = SC.get_inv(b, game, True), SC.stride(game, True)
    dropped = sum(inv[t * stride + 2 * i] for t in range(4) for i in range(game, SC.SAVE_TINPET))
    for s in range(9):
        at = SC.TEAM + 16 * s
        for p in range(4):
            v = struct.unpack_from("<H", b, at + 4 + 2 * p)[0]
            if b[at] and game <= v < SC.SAVE_TINPET:
                raise SystemExit(f"team slot {s + 1} has a mod part (id {v}): take it off in the game first")
    r = subprocess.run([sys.executable, str(MEDABOTS / "tools/save_convert.py"), a.sav, "--from", str(ids), "--to",
                        str(ids), "--out", a.out, "--big-save-from"], capture_output=True, text=True)
    sys.stdout.write(r.stdout)
    sys.stderr.write(r.stderr)
    if r.returncode:
        sys.exit(r.returncode)
    if dropped:
        print(f"dropped {dropped} mod part{'s' if dropped != 1 else ''} (mod bots have no place in an 8 KB save)")


if __name__ == "__main__":
    main()
