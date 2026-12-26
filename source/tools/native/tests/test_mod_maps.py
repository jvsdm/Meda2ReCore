"""Maps in mods (plan 2026-12-15-mods-mapas): a mod's maps/ is built by the exe as tools/maps_build.py builds data/maps.

Usage: py -3.12 tools/native/tests/test_mod_maps.py <tree>

Task 1 (--maps-dump MODDIR OUTDIR): the game's 192 areas (../Medabots/data/maps, copied into a mod at run time, no
game data in the repo) built by the exe give, piece by piece, the bytes the image's tables point at, and the image's
per-area bytes (size, battle settings, encounters, type, song, town map place). Broken mods are refused, the
area, file and field named (an area past 254; a new area, 192 and up, without a key the game reads).

Task 2 (a ruleset of the mod swaps the areas): a mod with every area of the game and a start in area 2 (tile 7,5):
  same     NEW GAME in its ruleset: the field's frame is the one of the same start with no maps;
  new      area 2 copied as area 192 and the start there: the same frame (the port's tables past the image's 192);
  high     the same with area 300 (the id's high byte); script 2 warps to areas 300 (Lua) and 301 (an .evt);
  free     areas 1, 9, 17, 23 as free tilesets (a PNG, .tm32 layers, animations): the same frames as the game's, in
           the fade in and the tile animation too;
  big      area 9's map repeated 6x6 as area 500 (168x90 tiles, past the GBA's 512 px): the same tile of two copies,
           one far past 512 px, gives the same frame, in widescreen too;
  swapped  its area 2 drawn with area 23's graphics: the frame differs, and the image's gAreaBgTiles[2] slot points
           into the maps' region (--image-dump);
  back     NEW GAME in the swapped mod's ruleset, reset (A+B+SELECT+START), CONTINUE of slot 01 (an Expanded save):
           every slot of the 192 areas is the image's again.

Task 3: an exit of area 2 (5,4, facing north) given message 300 (and then 0), which the mod brings in maps/_exit_messages.json:
  the start at (5,5) facing north, A: the exe logs the mod's message, and the frame differs with another text there;
  palette_banks 14 with a 14-bank .pal: bank 13 of the field's BG palette (0x0202FBA0 in the --dump) is the file's."""
import json
import re
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

MAPS = Path(__file__).resolve().parents[4] / "Medabots/data/maps"
PTR = {"collision": "gAreaCollisionMaps", "tileanim": "gAreaTileAnims", "exits": "gAreaExits", "warps": "gAreaWarps",
       "sprites": "gAreaSpriteSheetIds", "npcs": "gAreaNpcRecords", "tiles": "gAreaBgTiles",
       "animtiles": "gAreaAnimBgTiles", "palette": "gAreaBgPalettes"}
INLINE = {"size": ("gAreaMapSizes", 2), "battle_settings": ("gAreaBattleSettings", 8),
          "encounter_groups": ("gAreaRandomEncounters", 4), "type": ("gAreaTypes", 1), "song": ("gAreaSongs", 1),
          "town_map_place": ("gAreaTownMapPlace", 1)}


def make_mod(root, name, maps=MAPS):
    mod = root / name
    (mod / "maps").mkdir(parents=True)
    for d in sorted(maps.iterdir()):
        if d.is_dir() and (d.name.startswith("area_") or d.name == "gfx"):
            shutil.copytree(d, mod / "maps" / d.name)
    for aj in (mod / "maps").glob("area_*/area.json"):
        # data/maps keeps layers 2 and 3 as addresses of the original ROM (gfx_symbol in maps_build.py); a mod names
        # files, so they go: the exe keeps the image's layers of that area
        j = json.loads(aj.read_text(encoding="utf-8"))
        j.pop("tilemaps_unused", None)
        aj.write_text(json.dumps(j), encoding="utf-8")
    (mod / "manifest.json").write_text(json.dumps({
        "id": name, "name": name, "version": "1.0", "api": 1,
        "rulesets": [{"key": "m", "base": "none", "name": {"en-US": "M"}, "description": {"en-US": "maps"}}]}),
        encoding="utf-8")
    return mod


def symbols(tree):
    sym = {}
    for line in (tree / "medabots_rokusho.map").read_text(errors="replace").splitlines():
        p = line.split()
        if len(p) == 2 and p[0].startswith("0x08") and p[1].startswith("gArea"):
            sym[p[1]] = int(p[0], 16) - 0x08000000
    return sym


UP, DOWN, A, START = 0x40, 0x80, 1, 8
NEW_RS = [(2100, START), (2500, START), (2600, A), (2900, A), (3000, DOWN), (3030, DOWN), (3100, A)]
# slot 01 holds a save: the title starts on CONTINUE; NEW GAME, the empty slot 02, the mod's ruleset, then a reset in
# the field and CONTINUE of slot 01
BACK_RS = [(2100, START), (2500, START), (2600, DOWN), (2700, A), (2900, DOWN), (2950, A), (3100, DOWN), (3130, DOWN),
           (3200, A), (5200, (0xF, 40)), (7500, START), (7900, START), (8000, A), (8300, A)]


def play(exe, tmp, name, mods, keys, frames, slot01=None, dump=None):
    sl = tmp / f"sl_{name}"
    sl.mkdir()
    if slot01:
        subprocess.run([str(exe), "--hidden", "--mute", "--frames", "1", "--save-convert", str(slot01),
                        str(sl / "slot01.sav")], cwd=exe.parent, timeout=120)
        (sl / "slot01.ini").write_text("ruleset = expanded\ntime = 1000\n")
    ev = []
    for f, k in keys:
        ev += [(f, k[0] if isinstance(k, tuple) else k), (f + (k[1] if isinstance(k, tuple) else 6), 0)]
    (tmp / "k.txt").write_text("".join(f"{f} {k:x}\n" for f, k in sorted(ev)))
    shot, img = tmp / f"{name}.bmp", tmp / f"{name}.img"
    r = subprocess.run([str(exe), "--hidden", "--mute", "--options", str(tmp / "o.ini"), "--slots", str(sl) + "/",
                        "--mods", str(mods), "--lang", "en-US", "--keys", str(tmp / "k.txt"), "--frames", str(frames),
                        "--scale", "1", "--shot", str(shot), "--image-dump", str(img),
                        *(["--dump", str(dump)] if dump else [])],
                       cwd=exe.parent, capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=600)
    return r.stderr, shot.read_bytes() if shot.exists() else b"", img.read_bytes() if img.exists() else b""


def start_mod(root, name, with_maps, edit=None, start=None):
    mods = root / f"mods_{name}"
    if with_maps:
        mod = make_mod(mods, "maps_swap")
    else:
        mod = mods / "maps_swap"
        mod.mkdir(parents=True)
    man = {"id": "maps_swap", "name": "maps_swap", "version": "1.0", "api": 1,
           "rulesets": [{"key": "m", "base": "none", "name": {"en-US": "M"}, "description": {"en-US": "maps"},
                         "start": start or {"map": {"area": 2, "x": 7, "y": 5, "dir": "south"}}}]}
    (mod / "manifest.json").write_text(json.dumps(man), encoding="utf-8")
    if edit:
        edit(mod / "maps")
    return mods


def three_layers(maps, area=2):
    """Layers 2 and 3 of the area named (the game's come from the image): layer 1's tilemap on all three."""
    p = maps / f"area_{area:03d}/area.json"
    j = json.loads(p.read_text(encoding="utf-8"))
    j.pop("tilemaps_unused", None)
    j["tilemaps1"] = j["tilemaps2"] = j["tilemaps"]
    p.write_text(json.dumps(j), encoding="utf-8")


def lz77(d):
    """The BIOS's LZ77 (0x10)."""
    n, i, out = d[1] | d[2] << 8 | d[3] << 16, 4, bytearray()
    while len(out) < n:
        flags = d[i]
        i += 1
        for bit in range(8):
            if len(out) >= n:
                break
            if flags & (0x80 >> bit):
                ln, back = (d[i] >> 4) + 3, ((d[i] & 15) << 8 | d[i + 1]) + 1
                i += 2
                for _ in range(ln):
                    out.append(out[-back])
            else:
                out.append(d[i])
                i += 1
    return bytes(out[:n])


def free_area(maps, area=2, rom=None, sym=None):
    """The area's GBA graphics as a free tileset (docs/MODS.md): each (tile, bank) its layers use a tile of a PNG in its
    colours (colour 0 transparent), its three layers as .tm32 cells, flips kept (layers 2 and 3 the image's, from its
    gAreaBgTilemaps; without the image, layer 1's tilemap on all three as three_layers). The tiles its tile animation
    swaps (1-n, from animtiles) an animation of a tile a frame."""
    from PIL import Image
    p = maps / f"area_{area:03d}/area.json"
    j = json.loads(p.read_text(encoding="utf-8"))
    gfx = maps / "gfx"
    tiles = lz77((gfx / f"{j['tiles']}.lz").read_bytes())
    pal = (gfx / f"{j['palette']}.pal").read_bytes()
    anim = bytes.fromhex(json.loads((maps / f"{j['tileanim']}/tileanim.json").read_text())["hex"])
    n = anim[0] if anim[2] else 0
    frames = max(anim[3:anim.index(0xFF, 3)] or [0]) + 1 if n else 0
    atiles = lz77((gfx / f"{j['animtiles']}.lz").read_bytes()) if n and j.get("animtiles") else b""
    tms = [lz77((gfx / f"{j['tilemaps']}.lz").read_bytes())]
    for k in (1, 2):
        at = struct.unpack_from("<I", rom, sym["gAreaBgTilemaps"] + 12 * area + 4 * k)[0] - 0x08000000 if rom else -1
        tms.append(lz77(rom[at:]) if at >= 0 else tms[0])
    pics, keys, anims = [], {}, []

    def tile_px(src, at, bank):
        out = []
        for y in range(8):
            for x in range(8):
                b = src[at + y * 4 + x // 2] if 0 <= at and at + 32 <= len(src) else 0
                c = (b >> (x & 1) * 4) & 15
                v = struct.unpack_from("<H", pal, (bank * 16 + c) * 2)[0] if c and (bank * 16 + c) * 2 < len(pal) else 0
                out.append(((v & 31) << 3, (v >> 5 & 31) << 3, (v >> 10 & 31) << 3, 255) if c else (0, 0, 0, 0))
        return out

    def key_of(t, bank):
        if (t, bank) not in keys:
            if 1 <= t <= n and atiles:   # animated: a tile per frame, the first the layers' one
                first = len(pics)
                for f in range(frames):
                    pics.append(tile_px(atiles, (f * n + t - 1) * 32, bank))
                anims.append(list(range(first, first + frames)))
                keys[(t, bank)] = first
            else:
                keys[(t, bank)] = len(pics)
                pics.append(tile_px(tiles, t * 32, bank))   # the cells' tiles count from the area's first
        return keys[(t, bank)]

    outs = []
    for tm in tms:
        w, h = struct.unpack_from("<II", tm)
        out = [key_of(e & 0x3FF, e >> 12) + 1 | (e & 0x400) << 20 | (e & 0x800) << 20
               for e in struct.unpack_from(f"<{w * h}H", tm, 16)]
        outs.append((w, h, out))
    cols = 16
    img = Image.new("RGBA", (cols * 8, (len(pics) + cols - 1) // cols * 8), (0, 0, 0, 0))
    for i, px in enumerate(pics):
        for k, c in enumerate(px):
            img.putpixel((i % cols * 8 + k % 8, i // cols * 8 + k // 8), c)
    img.save(gfx / f"free_{area:03d}.png")
    for k, (w, h, out) in enumerate(outs):
        (gfx / f"free_{area:03d}_{k}.tm32").write_bytes(b"TM32" + struct.pack(f"<II{w * h}I", w, h, *out))
    v = struct.unpack_from("<H", pal, 0)[0]
    for key in ("tiles", "animtiles", "palette", "tilemaps_unused", "palette_banks"):
        j.pop(key, None)
    j.update(tileset_png=f"free_{area:03d}", tilemaps=f"free_{area:03d}_0", tilemaps1=f"free_{area:03d}_1",
             tilemaps2=f"free_{area:03d}_2", backdrop=f"#{(v & 31) << 3:02x}{(v >> 5 & 31) << 3:02x}{(v >> 10 & 31) << 3:02x}")
    if anims:
        j["animations"] = anims
    p.write_text(json.dumps(j), encoding="utf-8")
    return len(pics)


def new_area(maps, area):
    """Area 2 copied as a new area (192 and up): its own segments named after it, its three layers named."""
    three_layers(maps)
    shutil.copytree(maps / "area_002", maps / f"area_{area:03d}")
    p = maps / f"area_{area:03d}/area.json"
    j = json.loads(p.read_text(encoding="utf-8"))
    j["id"] = area
    for k, v in j.items():
        if v == "area_002":
            j[k] = f"area_{area:03d}"
    p.write_text(json.dumps(j), encoding="utf-8")


def far_areas(exe, tmp):
    """Areas past 255 (the id's high byte, include/variables.h): area 2 copied as 300 and 301; the start in 300 draws as
    in 192; script 2 warps there, from Lua (s:warp(300, ...)) and from an .evt (Warp_A map_id=301): the field is in the
    area (the --dump's area=)."""
    mods = start_mod(tmp, "far", True, lambda m: (new_area(m, 300), new_area(m, 301)),
                     {"map": {"area": 2, "x": 7, "y": 5, "dir": "south"}})
    mod = mods / "maps_swap"
    man = json.loads((mod / "manifest.json").read_text(encoding="utf-8"))
    man["api"] = 2
    (mod / "manifest.json").write_text(json.dumps(man), encoding="utf-8")
    out = {}
    for name, lua, evt in (("lua", 'return function(mod) mod.scenes:replace(2, function(s) s:warp(300, 7, 5, "south") '
                                   'end) end\n', None),
                           ("evt", "return function(mod) end\n",
                            "Warp_A map_id=301, unused1=0, unused2=0, x=7, y=5\nEnd\n")):
        (mod / "main.lua").write_text(lua, encoding="utf-8")
        shutil.rmtree(mod / "events", ignore_errors=True)
        if evt:
            (mod / "events").mkdir()
            shutil.copy2(MAPS.parent / "events/_opcodes.json", mod / "events/_opcodes.json")
            (mod / "events/0002.evt").write_text(evt, encoding="utf-8")
        sl, dump = tmp / f"sl_far_{name}", tmp / f"far_{name}.dump"
        sl.mkdir()
        rr = subprocess.run([str(exe), "--hidden", "--mute", "--slots", str(sl) + "/", "--mods", str(mods),
                             "--playtest", "mod:maps_swap:m@2,7,5", "--run-script", "2@900", "--frames", "1500",
                             "--dump", str(dump)], cwd=exe.parent, capture_output=True, text=True, encoding="utf-8",
                            errors="replace", timeout=600)
        m = re.search(rb"area=(\d+)", dump.read_bytes()[:200]) if dump.exists() else None
        out[name] = (m and int(m.group(1)), rr.stderr)
    if out["lua"][0] != 300 or out["evt"][0] != 301:
        return f"far: area after the warps {out['lua'][0]} (Lua, want 300), {out['evt'][0]} (evt, want 301)\n" \
               f"{out['lua'][1][-300:]}\n{out['evt'][1][-300:]}"
    return None


def free_tilesets(exe, tmp, rom, sym):
    """Free tilesets: areas 1, 9, 17 and 23 as a PNG and .tm32 layers (free_area, their three layers; 17 and 23 animate
    their tiles) draw as the game's: frames of the fade in (dark, light, between) and of the animation."""
    for a in (1, 9, 17, 23):
        st = {"map": {"area": a, "x": 7, "y": 5, "dir": "south"}}
        game, free = start_mod(tmp, f"g{a}", True, None, st), start_mod(tmp, f"f{a}", True, lambda m: free_area(m, a, rom, sym), st)
        for f in (200, 260, 340, 900, 909, 960):
            shots = []
            for mods in (game, free):
                shot = tmp / f"shot_{mods.name}_{f}.bmp"
                rr = subprocess.run([str(exe), "--hidden", "--mute", "--scale", "1", "--mods", str(mods), "--playtest",
                                     f"mod:maps_swap:m@{a},7,5", "--frames", str(f), "--shot", str(shot)],
                                    cwd=exe.parent, capture_output=True, text=True, encoding="utf-8", errors="replace",
                                    timeout=600)
                shots.append(shot.read_bytes() if shot.exists() else rr.stderr)
            if not isinstance(shots[0], bytes) or shots[0] != shots[1]:
                return f"free: area {a} from a free tileset differs from the game's at frame {f}"
    return None


def big_map(exe, tmp, rom, sym):
    """A map past the GBA's 512 px screen (a free tileset's, up to 256x256 tiles): area 9 as a free tileset, its map
    (28x15 tiles) repeated 6x6 as new area 500 (168x90 tiles, 2688x1440 px), no NPCs, warps or exits. A start in copy
    (1, 1) and one in copy (4, 4), the same tile of the copy, give the same frame (the camera past 512 px draws the
    map's own cells, not the screen wrapped round), in widescreen too; a start elsewhere differs."""
    K, A = 6, 9

    def edit(m):
        free_area(m, A, rom, sym)
        j = json.loads((m / f"area_{A:03d}/area.json").read_text(encoding="utf-8"))
        sw, sh = j["size_8px"]
        d = m / "area_500"
        d.mkdir()
        for k, key in enumerate(("tilemaps", "tilemaps1", "tilemaps2")):
            b = (m / "gfx" / f"{j[key]}.tm32").read_bytes()
            w, h = struct.unpack_from("<II", b, 4)
            cells = struct.unpack_from(f"<{w * h}I", b, 12)
            out = [cells[(y % sh) * w + x % sw] for y in range(sh * K) for x in range(sw * K)]
            (m / "gfx" / f"big_{k}.tm32").write_bytes(b"TM32" + struct.pack(f"<II{len(out)}I", sw * K, sh * K, *out))
        col = [c for c in (m / f"area_{A:03d}/collision.txt").read_text() if not c.isspace()]
        cw, ch = sw // 2, sh // 2
        rows = ["".join(col[(y % ch) * cw + x % cw] for x in range(cw * K)) for y in range(ch * K)]
        (d / "collision.txt").write_text("\n".join(rows) + "\n")
        for seg, tail in (("warps", "ff"), ("npcs", "ff00000000000000"), ("exits", "00000000")):   # empty lists, their ends
            (d / f"{seg}.json").write_text(json.dumps({seg: [], "tail": tail}))
        big = {k: j[k] for k in ("tileset_png", "backdrop", "animations", "song", "encounter_groups", "type",
                                 "town_map_place", "tileanim", "sprites") if k in j}
        big.update(id=500, size_8px=[sw * K, sh * K], collision="area_500", warps="area_500", npcs="area_500",
                   exits="area_500", tilemaps="big_0", tilemaps1="big_1", tilemaps2="big_2",
                   battle_settings=[0] + j["battle_settings"][1:])
        (d / "area.json").write_text(json.dumps(big))

    mods = start_mod(tmp, "big", True, edit, {"map": {"area": 500, "x": 7, "y": 5, "dir": "south"}})
    code, out = check(exe, mods / "maps_swap")
    if code:
        return f"big: --mod-check refuses the 168x90 map\n{out[-400:]}"
    shots = {}
    for wide in (False, True):
        for name, (x, y) in (("near", (7 + 28, 5 + 15)), ("far", (7 + 28 * 4, 5 + 15 * 4)), ("other", (12 + 28, 9 + 15))):
            shot = tmp / f"big_{name}_{wide}.bmp"
            rr = subprocess.run([str(exe), "--hidden", "--mute", "--scale", "1", *(["--wide"] if wide else []), "--mods",
                                 str(mods), "--playtest", f"mod:maps_swap:m@500,{x},{y}", "--frames", "900", "--shot",
                                 str(shot)], cwd=exe.parent, capture_output=True, text=True, encoding="utf-8",
                                errors="replace", timeout=600)
            shots[name, wide] = shot.read_bytes() if shot.exists() else rr.stderr
            if not isinstance(shots[name, wide], bytes):
                return f"big: no frame at {x},{y}{' (wide)' if wide else ''}\n{rr.stderr[-400:]}"
        if shots["near", wide] != shots["far", wide] or shots["near", wide] == shots["other", wide]:
            return f"big: copy (4, 4) {'differs from' if shots['near', wide] != shots['far', wide] else 'is as'} copy (1, 1)" \
                   f"{', and another tile is the same' if shots['near', wide] == shots['other', wide] else ''}{' (wide)' if wide else ''}"
    return None


def area23_gfx(maps):
    p, q = maps / "area_002/area.json", maps / "area_023/area.json"
    j, k = json.loads(p.read_text(encoding="utf-8")), json.loads(q.read_text(encoding="utf-8"))
    for key in ("tiles", "animtiles", "tilemaps", "palette"):
        j[key] = k[key]
    p.write_text(json.dumps(j), encoding="utf-8")


def check(exe, mod):
    r = subprocess.run([str(exe), "--mod-check", str(mod)], cwd=exe.parent, capture_output=True, text=True,
                       encoding="utf-8", errors="replace", timeout=300)
    return r.returncode, r.stdout + r.stderr


def main(tree):
    tree = Path(tree).resolve()
    exe = tree / "build_native/medabots.exe"
    rom = (tree / "medabots_rokusho.gba").read_bytes()
    sym = symbols(tree)
    tmp = Path(tempfile.mkdtemp(prefix="mb_maps_"))
    try:
        mod = make_mod(tmp, "maps_all")
        out = tmp / "out"
        out.mkdir()
        r = subprocess.run([str(exe), "--maps-dump", str(mod), str(out)], cwd=exe.parent, capture_output=True,
                           text=True, encoding="utf-8", errors="replace", timeout=600)
        if r.returncode:
            return f"--maps-dump failed: {(r.stdout + r.stderr)[-400:]}"
        bad, n = [], 0
        for a in range(192):
            for kind, table in PTR.items():
                f = out / f"area_{a:03d}_{kind}.bin"
                if not f.exists():
                    continue
                ptr = struct.unpack_from("<I", rom, sym[table] + 4 * a)[0] - 0x08000000
                got = f.read_bytes()
                n += 1
                if rom[ptr:ptr + len(got)] != got:
                    bad.append(f"{kind} {a}")
            f = out / f"area_{a:03d}_tilemaps.bin"
            if f.exists():
                ptr = struct.unpack_from("<I", rom, sym["gAreaBgTilemaps"] + 12 * a)[0] - 0x08000000
                got = f.read_bytes()
                n += 1
                if rom[ptr:ptr + len(got)] != got:
                    bad.append(f"tilemaps {a}")
            for kind, (table, size) in INLINE.items():
                f = out / f"area_{a:03d}_{kind}.bin"
                if not f.exists():
                    continue
                n += 1
                if f.read_bytes() != rom[sym[table] + size * a:sym[table] + size * (a + 1)]:
                    bad.append(f"{kind} {a}")
        if n < 192 * 10 or bad:
            return f"{n} pieces, {len(bad)} differ from the image: {bad[:8]}"
        rc, txt = check(exe, mod)
        if rc or "maps: 192 areas" not in txt:
            return f"--mod-check of the 192 areas: {txt[-300:]}"

        def broken(name, edit, want):
            m = make_mod(tmp, name)
            edit(m / "maps")
            rc, txt = check(exe, m)
            return None if rc and all(w in txt for w in want) else f"{name}: rc {rc}, {txt[-300:]!r} (want {want})"

        def bad_col(maps):
            p = maps / "area_002/collision.txt"
            p.write_text(p.read_text(encoding="utf-8").replace(".", "!", 1), encoding="utf-8")

        def no_to_x(maps):
            p = maps / "area_002/warps.json"
            j = json.loads(p.read_text(encoding="utf-8"))
            del j["warps"][0]["to_x"]
            p.write_text(json.dumps(j), encoding="utf-8")

        def no_gfx(maps):
            p = maps / "area_002/area.json"
            j = json.loads(p.read_text(encoding="utf-8"))
            j["tiles"] = "tiles_NOPE"
            p.write_text(json.dumps(j), encoding="utf-8")

        def area_65535(maps):
            new_area(maps, 65535)

        def new_no_warps(maps):
            new_area(maps, 192)
            p = maps / "area_192/area.json"
            j = json.loads(p.read_text(encoding="utf-8"))
            del j["warps"]
            p.write_text(json.dumps(j), encoding="utf-8")

        def raw_addr(maps):
            p = maps / "area_002/area.json"
            j = json.loads(p.read_text(encoding="utf-8"))
            j["tilemaps_unused"] = ["0x8604534", "0x8604970"]
            p.write_text(json.dumps(j), encoding="utf-8")

        def free_past(maps):   # a cell past the free tileset's tiles
            free_area(maps)
            p = maps / "gfx/free_002_1.tm32"
            d = bytearray(p.read_bytes())
            d[12:16] = struct.pack("<I", 100000)
            p.write_bytes(bytes(d))

        def free_and_tiles(maps):   # a free tileset and GBA tiles both
            free_area(maps)
            p = maps / "area_002/area.json"
            j = json.loads(p.read_text(encoding="utf-8"))
            j["tiles"] = "tiles_602D4C"
            p.write_text(json.dumps(j), encoding="utf-8")

        def free_odd(maps):   # a picture whose sides are not multiples of 8
            from PIL import Image
            free_area(maps)
            Image.new("RGBA", (12, 8)).save(maps / "gfx/free_002.png")

        def gba_big(maps):   # GBA graphics on a map past the GBA's 64 cells
            p = maps / "area_002/area.json"
            j = json.loads(p.read_text(encoding="utf-8"))
            j["size_8px"] = [80, 20]
            p.write_text(json.dumps(j), encoding="utf-8")

        def game_230(maps):
            p = maps / "area_002/exits.json"
            j = json.loads(p.read_text(encoding="utf-8"))
            j["exits"][0]["value"] = 230
            p.write_text(json.dumps(j), encoding="utf-8")

        for name, edit, want in (("b_col", bad_col, ["area_002", "collision.txt", "'!'"]),
                                 ("b_exit", game_230, ["area_002", "exits.json", "230", "0-201"]),
                                 ("b_warp", no_to_x, ["area_002", "warps.json", "to_x"]),
                                 ("b_gfx", no_gfx, ["area_002", "tiles_NOPE"]),
                                 ("b_65535", area_65535, ["area_65535", "0-65534"]),
                                 ("b_new", new_no_warps, ["area_192", "\"warps\" missing"]),
                                 ("b_free_past", free_past, ["free_002_1.tm32", "cell 0,0", "99999"]),
                                 ("b_free_tiles", free_and_tiles, ["area_002", "\"tiles\"", "tileset_png"]),
                                 ("b_free_odd", free_odd, ["free_002.png", "12x8", "multiples of 8"]),
                                 ("b_gba_big", gba_big, ["area_002", "80x20", "tileset_png"]),
                                 ("b_addr", raw_addr, ["area_002", "0x8604534", "not an address"])):
            err = broken(name, edit, want)
            if err:
                return err
        _, plain, _ = play(exe, tmp, "plain", start_mod(tmp, "plain", False), NEW_RS, 4600)
        log, same, _ = play(exe, tmp, "same", start_mod(tmp, "same", True), NEW_RS, 4600)
        if not plain or same != plain:
            return f"same: the field with the game's areas from the mod differs from the plain start\n{log[-400:]}"
        # a new area (192): area 2 copied there, the start in it: the same field as area 2 with the same layers
        _, three, _ = play(exe, tmp, "three", start_mod(tmp, "three", True, three_layers), NEW_RS, 4600)
        log, new, img = play(exe, tmp, "new", start_mod(tmp, "new", True, lambda m: new_area(m, 192),
                                                        {"map": {"area": 192, "x": 7, "y": 5, "dir": "south"}}),
                             NEW_RS, 4600)
        if not three or new != three or "area 192" not in log:
            return f"new: the start in area 192 (area 2's copy) differs from area 2's\n{log[-400:]}"
        log, high, _ = play(exe, tmp, "high", start_mod(tmp, "high", True, lambda m: new_area(m, 300),
                                                         {"map": {"area": 300, "x": 7, "y": 5, "dir": "south"}}),
                            NEW_RS, 4600)
        if high != three or "area 300" not in log:
            return f"high: the start in area 300 (area 2's copy) differs from area 2's\n{log[-400:]}"
        err = free_tilesets(exe, tmp, rom, sym)
        if err:
            return err
        err = far_areas(exe, tmp)
        if err:
            return err
        err = big_map(exe, tmp, rom, sym)
        if err:
            return err
        log, swapped, img = play(exe, tmp, "swapped", start_mod(tmp, "swapped", True, area23_gfx), NEW_RS, 4600)
        slot = struct.unpack_from("<I", img, sym["gAreaBgTiles"] + 8)[0] if img else 0
        if swapped == plain or not 0x09000000 <= slot < 0x09800000:
            return f"swapped: frame {'same' if swapped == plain else 'differs'}, gAreaBgTiles[2] 0x{slot:08X}\n{log[-400:]}"
        # a copy of the mod (same id, broken maps) and a mod turned off (broken maps): the mod on keeps its own areas,
        # and neither of the others builds (nor errs on) maps
        mods = start_mod(tmp, "dup", True, area23_gfx)
        for folder, mid in (("maps_swap_z", "maps_swap"), ("off_bad", "off_bad")):
            m = make_mod(mods, folder)
            bad_col(m / "maps")
            (m / "manifest.json").write_text(json.dumps(
                {"id": mid, "name": mid, "version": "1.0", "api": 1,
                 "rulesets": [{"key": "m", "base": "none", "name": {"en-US": "M"}, "description": {"en-US": "x"}}]}),
                encoding="utf-8")
        (tmp / "o.ini").write_text("mods = maps_swap\n")
        log, dup, _ = play(exe, tmp, "dup", mods, NEW_RS, 4600)
        (tmp / "o.ini").unlink()
        if dup != swapped or "mod off_bad:" in log or "port: maps mod:maps_swap:m" not in log:
            return f"dup/off: frame {'as' if dup == swapped else 'not as'} the mod's, " \
                   f"{'an error for the mod off' if 'mod off_bad:' in log else 'no error for the mod off'}\n{log[-600:]}"
        veh = exe.parents[2] / "wide_test/veh.sav"
        log, _, img = play(exe, tmp, "back", start_mod(tmp, "back", True, area23_gfx), BACK_RS, 9800, slot01=veh)
        opened = re.findall(r"port: slot \d+, ruleset (\S+):", log)
        if "mod:maps_swap:m" not in opened or opened[-1] != "expanded" or \
                "expanded" not in opened[opened.index("mod:maps_swap:m"):]:
            return f"back: slot 01 was not continued\n{log[-500:]}"
        for table, size in (("gAreaBgTiles", 4), ("gAreaWarps", 4), ("gAreaBgTilemaps", 12), ("gAreaMapSizes", 2),
                            ("gAreaNpcRecords", 4), ("gAreaSongs", 1)):
            lo, hi = sym[table], sym[table] + 192 * size
            if img[lo:hi] != rom[lo:hi]:
                return f"back: {table} is not the image's after the reset and CONTINUE\n{log[-400:]}"
        at_exit = {"map": {"area": 2, "x": 5, "y": 5, "dir": "north"}}

        def exit_text(text, value=300):
            def edit(maps):
                p = maps / "area_002/exits.json"
                j = json.loads(p.read_text(encoding="utf-8"))
                for e in j["exits"]:
                    if (e["x"], e["y"]) == (5, 4):
                        e["value"] = value
                p.write_text(json.dumps(j), encoding="utf-8")
                (maps / "_exit_messages.json").write_text(json.dumps({"messages": [{"id": value, "text": text}]}),
                                                         encoding="utf-8")
            return edit

        ex_keys = NEW_RS + [(4400, A)]
        log, ex1, _ = play(exe, tmp, "exit1", start_mod(tmp, "exit1", True, exit_text("A sign of the mod."), at_exit),
                           ex_keys, 4700)
        _, ex2, _ = play(exe, tmp, "exit2", start_mod(tmp, "exit2", True, exit_text("Another text."), at_exit),
                         ex_keys, 4700)
        if "port: exit message 300" not in log or ex1 == ex2:
            return f"exit message: frames {'differ' if ex1 != ex2 else 'the same'}\n{log[-500:]}"
        # message 0 is a message like the others (the engine has no "none"): the mod's own when it lists id 0
        log, ex0, _ = play(exe, tmp, "exit0", start_mod(tmp, "exit0", True, exit_text("A sign of the mod.", 0),
                                                         at_exit), ex_keys, 4700)
        if "port: exit message 0 " not in log or ex0 != ex1:
            return f"exit message 0: {'logged' if 'port: exit message 0 ' in log else 'not the mod' + chr(39) + 's'}, " \
                   f"frame {'as' if ex0 == ex1 else 'not as'} message 300's\n{log[-500:]}"

        def banks14(maps):
            p = maps / "area_002/area.json"
            j = json.loads(p.read_text(encoding="utf-8"))
            j["palette_banks"] = 14
            pal = maps / "gfx" / f"{j['palette']}.pal"
            data = pal.read_bytes()[:13 * 32] + bytes(range(32))
            j["palette"] = "palette_banks14"
            (maps / "gfx/palette_banks14.pal").write_bytes(data)
            p.write_text(json.dumps(j), encoding="utf-8")

        dump = tmp / "pal.bin"
        log, _, _ = play(exe, tmp, "pal", start_mod(tmp, "pal", True, banks14), NEW_RS, 4600, dump=dump)
        d = dump.read_bytes() if dump.exists() else b""
        hdr = d.index(b"\n", d.index(b"\n") + 1) + 1 if d else 0
        ew = hdr + 0x400 + 0x400 + 0x18000 + 0x400
        if d[ew + 0x2FBA0:ew + 0x2FBA0 + 32] != bytes(range(32)):
            return f"palette_banks 14: bank 13 is {d[ew + 0x2FBA0:ew + 0x2FBA0 + 32].hex()}\n{log[-400:]}"
        print(f"ok: {n} pieces of the 192 areas as the image's; 11 broken mods refused; a new area (192) and one past 255 (300) drawn as area 2; warps to areas 300 (Lua) and 301 (evt); areas 1, 9, 17, 23 from free tilesets as the game's (fades, tile animations); a 168x90 map (2688x1440 px) drawn past the GBA's 512 px, wide too; a copy with the same id and a mod off leave the mod on its areas; the ruleset swaps the areas "
              f"and CONTINUE of another save puts the image's back; a mod's exit message (0 too); 14 palette banks")
        return None
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    err = main(sys.argv[1])
    if err:
        print("FAIL:", err)
        sys.exit(1)
