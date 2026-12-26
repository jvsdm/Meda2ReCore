"""Turns a Medabots Expanded save (mGBA EEPROM, > 240 bots) into a save for this tree with the original 120 bots.

    py -3.12 tools/native/save_from_expanded.py OLD.sav --from bot_ids.json --to bot_ids_120.json --out NEW.sav
        [--swap SLOT=pack/name ...]

The two layouts (include/structs.h struct SaveData):
  Expanded (> 240 bots): part ids u16, team slots 16 B at 0xF2C, items 0xFBC, checksum 0x103C, field 0x1040,
      flags 0x1D00, inventory bytes = 0x780 at 0x7AC + the rest at 0x1D04 (stride ((N + 3) & ~3) * 2 per kind).
  120 bots (the original): part ids u8, team slots 8 B at 0xF2C, items 0xF74, checksum 0xFF4, field 0xFF8,
      flags 0x1CB8, size 0x1CBC; inventory 4 x 240 bytes, each byte kept in a u16 at 0x7AC.
Parts of bots missing from the 120 list are dropped. A team slot built from such a bot must be given a bot that is
in the list (--swap 0=core/rokusho); the equipped counts are recomputed from the team.
"""
import argparse, json, struct, sys

EEPROM, NEW_SIZE = 0x2000, 0x1CBC


def swap8(d):
    return bytearray(b"".join(bytes(d[i:i + 8][::-1]) for i in range(0, len(d), 8)))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("sav")
    ap.add_argument("--from", dest="src", required=True)
    ap.add_argument("--to", dest="dst", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--swap", nargs="*", default=[])
    a = ap.parse_args()
    old, new = (json.load(open(p, encoding="utf-8")) for p in (a.src, a.dst))
    n0, n1 = max(old.values()) + 1, max(new.values()) + 1
    assert n0 > 240 and n1 <= 120, "from an Expanded save (> 240 bots) to the original layout (120)"
    b = swap8(open(a.sav, "rb").read())
    s0 = ((n0 + 3) & ~3) * 2
    size0 = 0x1D04 + 4 * s0 - 0x780
    if struct.unpack_from("<H", b, 0x103C)[0] != (sum(b[:size0]) - b[0x103C] - b[0x103D]) & 0xFFFF:
        sys.exit(f"checksum does not match {n0} bots: --from is not this save's list")
    inv0 = b[0x7AC:0x7AC + 0x780] + b[0x1D04:0x1D04 + 4 * s0 - 0x780]
    idmap = {i: new[k] for k, i in old.items() if k in new}
    idmap.update({n0: n1, n0 + 1: n1 + 1})   # bare Tinpet, by gender
    swaps = {int(s.split("=")[0]): new[s.split("=")[1]] for s in a.swap}

    out = bytearray(NEW_SIZE)
    out[:0x7AC] = b[:0x7AC]                  # magic, player, Medals
    inv = bytearray(4 * 240)
    lost = set()
    for t in range(4):
        for i in range(n0):
            q = inv0[t * s0 + 2 * i]
            if not q:
                continue
            j = idmap.get(i)
            if j is None:
                lost.add(next(k for k, v in old.items() if v == i))
                continue
            inv[t * 240 + 2 * j] = q
    team = []
    for s in range(9):
        e = b[0xF2C + 16 * s:0xF2C + 16 * s + 16]
        state, gender, medal, slot_id = e[0], e[1], e[2], e[12]
        parts = list(struct.unpack_from("<4H", e, 4))
        if s in swaps:
            parts = [swaps[s]] * 4
        elif state:
            if any(p not in idmap for p in parts):
                sys.exit(f"team slot {s}: a part has no bot in the 120 list; give it one with --swap {s}=core/<name>")
            parts = [idmap[p] for p in parts]
        team.append((state, gender, medal, parts, slot_id))
    for state, _, _, parts, _ in team:       # equipped counts follow the team
        if state:
            for t, p in enumerate(parts):
                if p < n1:
                    inv[t * 240 + 2 * p + 1] += 1
                    inv[t * 240 + 2 * p] = max(inv[t * 240 + 2 * p], inv[t * 240 + 2 * p + 1])
    for i, v in enumerate(inv):
        struct.pack_into("<H", out, 0x7AC + 2 * i, v)
    for s, (state, gender, medal, parts, slot_id) in enumerate(team):
        out[0xF2C + 8 * s:0xF2C + 8 * s + 8] = bytes([state, gender, medal, *parts, slot_id])
    out[0xF74:0xFF4] = b[0xFBC:0x103C]       # items
    out[0xFF8:0xFF8 + 0xCC0] = b[0x1040:0x1040 + 0xCC0]   # field
    out[0x1CB8] = b[0x1D00]                  # flags
    struct.pack_into("<H", out, 0xFF4, sum(out) & 0xFFFF)
    img = out + b"\xff" * (EEPROM - len(out))
    open(a.out, "wb").write(swap8(img))
    print(f"{n0} -> {n1} bots; team: " + ", ".join(
        next((k for k, v in new.items() if v == p[3][0]), str(p[3][0])) for p in team if p[0])
        + (f"; dropped parts of {len(lost)} bots not in the list" if lost else ""))


if __name__ == "__main__":
    main()
