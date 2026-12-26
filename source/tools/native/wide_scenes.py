"""The widescreen's scenes (platform/pc/port_wide_scenes.c): script actors that appear out of nothing or vanish in
sight on the wide sides get moved 4 tiles further out, so a sprite at x = -16 or 240 (just past the GBA's screen) is
past the 60-pixel sides too.

tools/native/wide_scenes.json holds what was measured (--wide-tour / --wide-log on the original scripts): for each
map script, each actor event with its x on the GBA's screen and the script position right after it. That position
names the command:
- appears: the Initiate_* before it; its spawn x goes 4 tiles out (the side it showed on) and its first walk in from
  that side 4 steps longer (an NPC swapped for an actor where it stood is no event: the NPC would have vanished on
  the side in the same frame, and the measurement has none);
- vanishes: the Unload_Actor before it; the actor's last walk out to that side 4 steps longer.

Only bytes change (an x, a step count: the script keeps its size), in the image's own scripts (gMapScripts; the
KABUTO / KUWAGATA rulesets' are not measured). The PC build applies them at boot in either screen mode, so a scene
lasts the same in both (about a second longer than on the GBA for each actor moved). Each byte is checked against the
image first; a script that is not as measured is left alone. What cannot be moved this way is reported.
-> build_native/wide_scenes.c"""
import json
import sys
from pathlib import Path

PAD_TILES = 4                       # 60 px sides (port.h PORT_WIDE_PAD) past a sprite at -16 / 240: 3.75 tiles
FAR_TILES = 8                       # the json's "far" scenes: near a map's edge the wide frame slides into the map
                                    # (port_wide_shift), the inner side 120 px past the GBA's screen: 7.5 tiles
WEST, EAST = 2, 3                   # Move: direction << 4 | steps (north, south, west, east)


def header(blob):
    offs = (blob[0] | blob[1] << 8) - 0x4000
    banks = (blob[2] | blob[3] << 8) - 0x4000
    n = (banks - offs) // 2
    h = 0x4000
    starts = [(blob[h + offs + 2 * i] | blob[h + offs + 2 * i + 1] << 8) - 0x4000 for i in range(n)]
    return starts, [blob[h + banks + i] for i in range(n)]


def generate(medabots, img, addr, listing, out):
    sys.path.insert(0, str(Path(medabots) / "tools"))
    import events_text as et
    ops, _ = et.load_ops(Path(medabots) / "data/events")
    blob = img[addr - 0x08000000:]
    starts, banks = header(blob)
    blob = blob[:(max(banks) + 1) * 0x4000]       # the scripts' banks (some past 0x20000)
    doc = json.loads(Path(listing).read_text(encoding="utf-8"))
    measured, manual, far = doc["scripts"], doc.get("manual", {}), set(doc.get("far", []))
    edits, report, moved = [], [], 0

    def name(op):
        return ops[op]["name"] if op in ops else ""

    def arg(op, vals, at_off, key):
        """(byte offset, value) of argument key, or None."""
        cur = 1
        for a, v in zip(ops[op]["args"], vals):
            if a["name"] == key:
                return at_off + cur, v
            cur += et.arg_size(a)
        return None

    def actor(op, vals):
        for k in ("packed_actor_id", "tracked_object_slot"):
            r = arg(op, vals, 0, k)
            if r:
                return r[1] & 0x7F
        return None

    def walk_of(op, vals, off, k, alive):
        """(byte offset, Move) of this command's walk for actor k, or None."""
        n = name(op)
        if n.startswith("Move_All_Tracked_Actors"):
            return arg(op, vals, off, "move_pattern") if k in alive else None
        if (n.startswith("Move_Actor") or n.startswith("Initiate_")) and actor(op, vals) == k:
            return arg(op, vals, off, "move")
        return None

    def alive_at(cmds, j):
        """Actors initiated and not unloaded before command j: {actor: index of its Initiate}."""
        alive = {}
        for i2, (_, (_, op, vals, _)) in enumerate(cmds[:j]):
            n = name(op)
            if n.startswith("Initiate_"):
                alive[actor(op, vals)] = i2
            elif n == "Unload_Actor":
                alive.pop(actor(op, vals), None)
        return alive

    for sid, events in sorted(measured.items(), key=lambda kv: int(kv[0])):
        s = int(sid)
        base = banks[s] * 0x4000 + starts[s]
        data = blob[base:banks[s] * 0x4000 + 0x4000]
        cmds = sorted(et.parse(data, ops).items())
        mine, notes = {}, []
        pad = FAR_TILES if s in far else PAD_TILES

        def grow(at, v, why, want):
            """The walk at byte at (Move v) want steps longer, or as many as a Move holds (15): the steps added (0:
            fewer than PAD_TILES fit, left alone)."""
            if at in mine:
                return (mine[at] & 0xF) - (v & 0xF)
            n = min(want, 15 - (v & 0xF))
            if n < PAD_TILES:
                notes.append(f"{why}: a walk of {v & 0xF} steps cannot take {PAD_TILES} more")
                return 0
            if n < want:
                notes.append(f"{why}: {n} tiles, not {want} (a walk of {v & 0xF} steps)")
            mine[at] = (v & 0xF0) | ((v & 0xF) + n)
            return n

        def before(pos, want):
            """Index of the last command named by want() that starts before pos."""
            for i in range(len(cmds) - 1, -1, -1):
                off, (_, op, vals, _) = cmds[i]
                if off < pos and want(name(op)):
                    return i
            return None

        done_cmds = set()
        for ev in events:
            left = ev["x"] < 120
            if ev["k"] == "appears":
                i = before(ev["pos"], lambda n: n.startswith("Initiate_"))
                if i is None or i in done_cmds:
                    continue
                done_cmds.add(i)
                off, (_, op, vals, _) = cmds[i]
                k = actor(op, vals)
                inward = EAST if left else WEST
                walk, group = None, None
                mv = arg(op, vals, off, "move")
                if mv and mv[1] >> 4 == inward:
                    walk = mv
                else:
                    for j in range(i + 1, len(cmds)):
                        off2, (_, op2, vals2, _) = cmds[j]
                        n2 = name(op2)
                        if (n2 == "Unload_Actor" or n2.startswith("Initiate_")) and actor(op2, vals2) == k:
                            break
                        alive = alive_at(cmds, j)
                        m2 = walk_of(op2, vals2, off2, k, alive)
                        if m2 and m2[1] >> 4 == inward:
                            walk = m2
                            if n2.startswith("Move_All_Tracked_Actors"):
                                group = alive          # everyone it moves starts 4 tiles out with this actor
                            break
                xa = arg(op, vals, off, "x")
                want = min(pad, xa[1]) if left else pad    # (x is a byte: no further than the map's left edge)
                if not walk:
                    notes.append(f"actor {k} at x={xa[1]} (offset {off}) never walks in from the {'left' if left else 'right'}")
                elif want < PAD_TILES:
                    notes.append(f"actor {k} at x={xa[1]} (offset {off}): the map's edge, no room {PAD_TILES} tiles out")
                elif group:
                    starts_x = []
                    for g, gi in group.items():
                        goff, (_, gop, gvals, _) = cmds[gi]
                        gm = arg(gop, gvals, goff, "move")
                        if gm and gm[1] >> 4 in (WEST, EAST) and gm[0] in mine:
                            starts_x = None     # its own walk already moved: the group cannot move as one
                            break
                        starts_x.append(arg(gop, gvals, goff, "x"))
                    if starts_x is None:
                        notes.append(f"actor {k} (offset {off}): walks in with others, one already moved alone")
                    else:
                        if left:
                            want = min([want] + [ga[1] for ga in starts_x])
                        n = grow(walk[0], walk[1], f"actors {sorted(group)} (offset {off})", want) if want >= PAD_TILES else 0
                        if n:
                            for ga in starts_x:
                                mine[ga[0]] = ga[1] - n if left else ga[1] + n
                            done_cmds.update(group.values())
                else:
                    n = grow(walk[0], walk[1], f"actor {k} (offset {off})", want)
                    if n:
                        mine[xa[0]] = xa[1] - n if left else xa[1] + n
            else:
                i = before(ev["pos"], lambda n: n == "Unload_Actor")
                if i is None or i in done_cmds:
                    continue
                done_cmds.add(i)
                off, (_, op, vals, _) = cmds[i]
                k = actor(op, vals)
                outward = WEST if left else EAST
                for j in range(i - 1, -1, -1):
                    off2, (_, op2, vals2, _) = cmds[j]
                    m2 = walk_of(op2, vals2, off2, k, alive_at(cmds, j))
                    if m2 is None and not (name(op2).startswith("Initiate_") and actor(op2, vals2) == k):
                        continue
                    if m2 and m2[1] >> 4 == outward:
                        grow(m2[0], m2[1], f"actor {k} (unload at offset {off})", pad)
                    elif m2 and m2[1] >> 4 not in (WEST, EAST):
                        continue                          # a step up / down on the way: the walk out is before it
                    else:
                        notes.append(f"actor {k} (unload at offset {off}) does not walk out before it")
                    break
        for at, old, new in manual.get(sid, []):
            if data[at] != old:
                notes.append(f"manual edit at {at}: the image has 0x{data[at]:02X}, not 0x{old:02X}")
            else:
                mine[at] = new
        for n in notes:
            report.append(f"{s}: {n}")
        if mine:
            moved += 1
            edits += [(s, at, data[at], new) for at, new in sorted(mine.items())]
    lines = ["// generated by tools/native/wide_scenes.py: the widescreen's scenes (platform/pc/port_wide_scenes.c)",
             "#include <stdint.h>", "#include \"port_wide_scenes.h\"",
             "const struct PortWideEdit gPortWideEdits[] = {"]
    lines += [f"    {{{s}, {at}, 0x{old:02X}, 0x{new:02X}}}," for s, at, old, new in edits]
    lines += ["    {0xFFFF, 0, 0, 0}", "};", f"const int gPortWideEditCount = {len(edits)};", ""]
    Path(out).write_text("\n".join(lines), encoding="utf-8")
    return [f"{moved} of {len(measured)} scenes moved, {len(edits)} bytes"] + report
