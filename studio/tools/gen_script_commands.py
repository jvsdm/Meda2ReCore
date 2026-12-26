"""gen_script_commands.py - The map script command table of the Studio, generated from the decomp (dev tool).

Reads a decomp tree (the template: Medabots/build/scratch/studio_main) and writes
src/Medabots.Data/Catalog/script_commands.json: for each opcode, the name (the handler of gMapScriptCommands, from
config/data_ptrs, without "map_script_cmd_"), how many argument bytes it reads (read_map_script_byte = 1,
read_map_script_bytes(n) = n, through the file's helpers) and, for the branches, which argument is the target:
  - "branch8":  script_pos = branch_base + cmd_args[k]   (1 byte, from the byte after the opcode)
  - "jump16":   script_pos = start + (cmd_args[0] << 8 | cmd_args[1])   (big endian, from the byte after the opcode)
  - "switch":   a jump table of 1-byte offsets (from the byte after the opcode), as long as its smallest offset
  - "chain":    the handler reads the next opcode itself and runs it (move queue): not an argument
  - "yesno":    branch_base + cmd_args[0], taken later by the update of the yes/no window
Nothing comes from the Medabots-Romhacking-Toolkit. Usage: python tools/gen_script_commands.py <decomp tree>
"""
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
TABLE, COUNT = 0x083D20AC, 137

# Argument names and kinds, read from the handlers (src/field/map_script*.c, script_sprites.c). "name:kind" is one byte;
# "name:kind:2" two bytes big endian (cmd_args[k] << 8 | cmd_args[k + 1]). Kinds the editor knows:
#   text_bank (the game adds 2: bank - 2 = gTextBankTables index), message (u16), flag (event flag), counter (event
#   counter), object (an event of the map, its id), actor (script actor 0-3, high bits = flags), facing (0 up, 1 down,
#   2 left, 3 right), walk (direction << 4 | steps, 0xFF stops), area, x, y, sound, song, item, medal, tinpet, part,
#   part_kind, battle, frames, count, money (x10), label (a branch target), number (anything else).
ARGS = {
    "message": ["bank:text_bank", "id:message:2"],
    "skip_message": ["bank:text_bank", "id:message:2"],
    "wait": ["frames:frames"],
    "fade_out_black": ["speed:number"], "fade_in_black": ["speed:number"],
    "fade_out_white": ["speed:number"], "fade_in_white": ["speed:number"],
    "warp": ["area:area", "camera0:number", "camera1:number", "x:x", "y:y"],
    "warp_hidden": ["area:area", "camera0:number", "camera1:number", "x:x", "y:y"],
    "set_player_facing": ["facing:facing"],
    "player_jump": ["kind:number"],
    "player_walk": ["walk1:walk", "walk2:walk", "walk3:walk", "walk4:walk"],
    "set_player_form": ["form:number"],
    "clear_event_flag": ["flag:flag:2"], "set_event_flag": ["flag:flag:2"],
    "remove_object": ["object:object:2"],
    "set_event_counter": ["counter:counter:2", "value:number"],
    "increment_event_counter": ["counter:counter:2"],
    "select_object": ["object:object:2"],
    "self_anim": ["anim:number", "frames:frames"],
    "self_set_anim": ["anim:number"],
    "self_blink": ["times:count"],
    "actor_spawn_walk": ["actor:actor", "sprite:number", "x:x", "y:y", "walk:walk"],
    "actor_spawn_walk_2": ["actor:actor", "sprite:number", "x:x", "y:y", "walk:walk"],
    "actor_spawn_walk_fast": ["actor:actor", "sprite:number", "x:x", "y:y", "walk:walk"],
    "actor_spawn_glide": ["actor:actor", "sprite:number", "x:x", "y:y", "walk:walk"],
    "actor_spawn_glide_fast": ["actor:actor", "sprite:number", "x:x", "y:y", "walk:walk"],
    "actor_spawn": ["actor:actor", "sprite:number", "x:x", "y:y"],
    "actor_set_facing": ["actor:actor", "facing:facing"],
    "actor_walk": ["actor:actor", "walk:walk"], "actor_walk_2": ["actor:actor", "walk:walk"],
    "actor_walk_fast": ["actor:actor", "walk:walk"],
    "actor_glide": ["actor:actor", "walk:walk"], "actor_glide_fast": ["actor:actor", "walk:walk"],
    "actor_despawn": ["actor:actor"],
    "actor_blink": ["actor:actor", "times:count"],
    "actor_anim": ["actor:actor", "anim:number", "frames:frames"],
    "actor_hop": ["actor:actor"],
    "actor_jump": ["actor:actor", "kind:number"],
    "all_actors_set_facing": ["facing:facing"],
    "jump_if_no_spare_medapart": ["part:part", "kind:part_kind", "else:label"],
    "jump": ["to:label:2"],
    "jump_unless_follower": ["to:label:2"],
    "yes_no": ["no:label"], "yes_no_keep_window": ["no:label"],
    "robattle": ["battle:battle", "story:number", "flags:number"],
    "object_set_anim": ["object:object:2", "anim:number"],
    "give_item": ["item:item", "count:count"], "take_item": ["item:item", "count:count"],
    "give_medapart": ["part:part", "kind:part_kind", "count:count"],
    "take_medapart": ["part:part", "kind:part_kind", "count:count"],
    "give_money": ["amount:money:2"], "take_money": ["amount:money:2"],
    "give_medal": ["medal:medal"], "give_tinpet": ["tinpet:tinpet"],
    "raise_affinity": ["who:number", "amount:count"], "lower_affinity": ["who:number", "amount:count"],
    "play_sound": ["sound:sound"], "play_song": ["song:song"], "play_event_song": ["song:song"],
    "jump_unless_player_facing": ["facing:facing", "else:label"],
    "jump_unless_has_items": ["item:item", "count:count", "else:label"],
    "jump_unless_part_equipped": ["part:part", "kind:part_kind", "else:label"],
    "jump_unless_has_medal": ["medal:medal", "else:label"],
    "jump_if_money_below": ["amount:money:2", "then:label"],
    "jump_if_lost": ["then:label"],
    "jump_if_affinity_below": ["who:number", "amount:count", "then:label"],
    "jump_unless_part_value": ["value:number", "else:label"],
    "jump_unless_full_part_set": ["set:number", "else:label"],
    "race": ["race:number", "else:label"],
    "jump_unless_has_medapart": ["part:part", "kind:part_kind", "else:label"],
    "clear_self_tile": ["object:object:2"],
    "start_field_effect": ["effect:number", "x:x", "y:y"],
    "set_area_sprite_sheet": ["slot:number", "variant:number"],
    "open_shop": ["shop:number"],
    "set_follower_facing": ["facing:facing"],
    "set_encounters_off": ["off:number"],
    "set_story_phase": ["phase:number"], "set_town_map_phase": ["phase:number"],
    "event_picture": ["picture:number"],
    "follower_to_actor": ["actor:actor"],
}


def functions(src):
    out = {}
    for m in re.finditer(r'^(?:static\s+)?[\w\s\*]+?\b(\w+)\s*\(([^)]*)\)\s*\{', src, re.M):
        i, depth, j = m.end(), 1, m.end()
        while depth and j < len(src):
            depth += {'{': 1, '}': -1}.get(src[j], 0)
            j += 1
        out.setdefault(m.group(1), src[i:j - 1])
    return out


def main(tree):
    tree = Path(tree)
    src = "\n".join((tree / f"src/field/{f}").read_text(encoding="utf-8") for f in ("map_script.c", "map_script_update.c", "script_helpers.c"))
    funcs = functions(src)
    tsv = [l.split("\t") for l in (tree / "config/data_ptrs/data_data_083AB9D0.tsv").read_text(encoding="utf-8").splitlines()
           if l and not l.startswith("#")]
    handlers = [r[1] for r in tsv if TABLE <= int(r[0], 16) < TABLE + COUNT * 4]
    assert len(handlers) == COUNT, len(handlers)

    def reads(name, seen=()):
        body = funcs.get(name, "")
        # "gFieldWork.cmd = read_map_script_byte()" then a dispatch = the next opcode (chain), not an argument
        body = re.sub(r'gFieldWork\.cmd\s*=\s*read_map_script_byte\(\)', 'CHAIN', body)
        total = 0
        for m in re.finditer(r'read_map_script_byte\(\)|read_map_script_bytes\((\d+)\)|\b(\w+)\s*\(', body):
            if m.group(0) == 'read_map_script_byte()':
                total += 1
            elif m.group(1):
                total += int(m.group(1))
            elif m.group(2) in funcs and m.group(2) not in seen and m.group(2) != name and 'read_map_script' in funcs[m.group(2)]:
                total += reads(m.group(2), seen + (name,))
        return total

    commands = []
    for op, h in enumerate(handlers):
        name = h.removeprefix("map_script_cmd_")
        body = funcs.get(h, "")
        size = reads(h)
        kind, target = None, None
        if 'gFieldWork.cmd = read_map_script_byte()' in body:
            kind = "chain"
        if re.search(r'script_pos\s*=\s*start\s*\+\s*read_map_script_byte\(\)', body):
            kind, size = "switch", 0
        m = re.search(r'script_pos\s*=\s*start\s*\+\s*\(\(gFieldWork\.cmd_args\[(\d)\]\s*<<\s*8\)', body)
        if m:
            kind, target = "jump16", int(m.group(1))
        m = re.search(r'script_pos\s*=\s*gFieldWork\.branch_base\s*\+\s*gFieldWork\.cmd_args\[(\d)\]', body)
        if m and int(m.group(1)) < size:
            kind, target = "branch8", int(m.group(1))
        if name.startswith("yes_no"):
            kind, target = "yesno", 0
        entry = {"op": op, "name": name, "size": size, "kind": kind, "target": target}
        if name in ARGS:
            spec = []
            for a in ARGS[name]:
                parts = a.split(":")
                spec.append({"name": parts[0], "kind": parts[1], "bytes": int(parts[2]) if len(parts) > 2 else 1})
            assert sum(x["bytes"] for x in spec) == size, (name, size, spec)
            if target is not None:
                at = sum(x["bytes"] for x in spec[:[x["kind"] for x in spec].index("label")])
                assert at == target, (name, at, target)
            entry["args"] = spec
        commands.append(entry)

    out = ROOT / "src/Medabots.Data/Catalog/script_commands.json"
    out.write_text(json.dumps({
        "_source": "generated by tools/gen_script_commands.py from the decomp (src/field/map_script*.c, gMapScriptCommands)",
        "commands": commands}, indent=1) + "\n", encoding="utf-8")
    kinds = {}
    for c in commands:
        kinds[c["kind"]] = kinds.get(c["kind"], 0) + 1
    print(f"{len(commands)} commands -> {out}; kinds {kinds}")


if __name__ == "__main__":
    main(sys.argv[1] if len(sys.argv) > 1 else r"D:\claude-brain\Medabots\build\scratch\studio_main")
