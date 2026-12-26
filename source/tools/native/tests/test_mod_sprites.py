"""New field sheets and portraits in mods (docs/MODS.md, "Field sheets" and "Portraits"): sheets/NNN.png past the
game's 336 and portraits/NNN.png past its 176 characters.

Usage: py -3.12 tools/native/tests/test_mod_sprites.py <tree>

Task 1 (--maps-dump MODDIR OUTDIR, pictures made here): new sheet 400 is the bytes of ../Medabots
tools/field_sheets.py from_png; portrait 176 (3 faces) and portrait 5 (1 face) are 8x8 tiles row by row with the
palette of their PNG; area 2's sprites.json in the list form ([{"sheet": 400}, 2, ...]) is the game's bytes with 01
in the slot, FF, "WIDE" and a u16 a slot (FFFF for a game code). Broken ones are refused, the file named.

Task 2 (in the game, NEW GAME in the mod's ruleset, area 2):
  list: area 2's slot 0 (the player's) is {"sheet": 400}, a red sheet: OBJ palette 0 and the first sheet slot are it;
  start: start.player_sprite 401, a blue sheet: the same, blue;
  portrait: start.scene 205 says a line that opens with <FB 00 B0 00> (character 176, face 0, a green portrait):
  the frame shows it (green in the portrait's 64x64)."""
import io
import json
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

from PIL import Image

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import test_mod_maps as tmm  # noqa: E402  (play, NEW_RS)
from test_mod_sheets import palette_png, dump  # noqa: E402

MEDABOTS = Path(__file__).resolve().parents[4] / "Medabots"
sys.path.insert(0, str(MEDABOTS / "tools"))
from field_sheets import from_png  # noqa: E402

AREA2 = [0x00, 0x02, 0x03, 0x04, 0x06, 0x07, 0x08, 0x16, 0x22, 0x17]  # the game's list (data/maps/area_002)


def manifest(mod, start=None):
    rs = {"key": "p", "base": "none", "name": {"en-US": "P"}, "description": {"en-US": "sprites"}}
    if start:
        rs["start"] = start
    (mod / "manifest.json").write_text(json.dumps({"id": mod.name, "name": mod.name, "version": "1.0", "api": 2,
                                                   "rulesets": [rs]}), encoding="utf-8")


def portrait_png(path, faces, k):
    im = Image.new("P", (64 * faces, 64))
    im.putdata([(x * 5 + y * 3 + k + x // 64) % 16 for y in range(64) for x in range(64 * faces)])
    im.putpalette(sum(([(i * 16 + k) & 0xFF, (i * 30) & 0xFF, (200 - i * 7) & 0xFF] for i in range(16)), []))
    im.save(path)


def portrait_bytes(path):
    im = Image.open(path)
    idx, w = list(im.getdata()), im.width
    pal = im.getpalette()[:48]
    faces = []
    for f in range(w // 64):
        out = bytearray()
        for t in range(64):
            ox, oy = f * 64 + (t % 8) * 8, (t // 8) * 8
            for y in range(8):
                for x in range(0, 8, 2):
                    out.append(idx[(oy + y) * w + ox + x] | idx[(oy + y) * w + ox + x + 1] << 4)
        faces.append(bytes(out))
    p = b"".join(struct.pack("<H", (pal[i * 3] >> 3) | (pal[i * 3 + 1] >> 3) << 5 | (pal[i * 3 + 2] >> 3) << 10)
                 for i in range(16))
    return faces, p


def area2(mod, sprites):
    a = mod / "maps/area_002"
    a.mkdir(parents=True)
    (a / "area.json").write_text(json.dumps({"id": 2, "sprites": "area_002"}), encoding="utf-8")
    (a / "sprites.json").write_text(json.dumps({"sprites": sprites}), encoding="utf-8")


def solid(path, rgb):
    Image.new("RGBA", (192, 24), rgb + (255,)).save(path)


def slot0(dump_path):
    """The dump's (dump_state) OBJ palette 0 and first OBJ sheet slot."""
    b = dump_path.read_bytes()
    head = b.index(b"\n", b.index(b"\n") + 1) + 1
    pal = head + 0x400
    vram = pal + 0x400
    return b[pal + 0x200:pal + 0x220], b[vram + 0x10000:vram + 0x10900]


def rgb555(c):
    return struct.pack("<H", c[0] >> 3 | (c[1] >> 3) << 5 | (c[2] >> 3) << 10)


def main(tree):
    tree = Path(tree).resolve()
    exe = tree / "build_native/medabots.exe"
    tmp = Path(tempfile.mkdtemp(prefix="mb_sprites_"))
    try:
        # ---- task 1: conversion
        mod = tmp / "sprites_ok"
        (mod / "sheets").mkdir(parents=True)
        (mod / "portraits").mkdir()
        manifest(mod)
        palette_png(mod / "sheets/400.png", 3)
        (mod / "sheets/400.json").write_text('{"shadow": false, "blend": 1}')
        portrait_png(mod / "portraits/176.png", 3, 1)
        portrait_png(mod / "portraits/005.png", 1, 2)
        area2(mod, [{"sheet": 400}] + AREA2[1:])
        r = dump(exe, mod, tmp / "out")
        if r.returncode:
            return f"--maps-dump failed: {(r.stdout + r.stderr)[-400:]}"
        tiles, pal = from_png(mod / "sheets/400.png")
        if (tmp / "out/area_000_sheet400_tiles.bin").read_bytes() != tiles or \
                (tmp / "out/area_000_sheet400_pal.bin").read_bytes() != pal:
            return "sheet 400: the exe's bytes differ from field_sheets.py"
        for n, faces in ((176, 3), (5, 1)):
            want, _ = portrait_bytes(mod / f"portraits/{n:03d}.png")
            for f in range(faces):
                got = (tmp / f"out/area_000_portrait{n:03d}_{f}.bin").read_bytes()
                if got != want[f]:
                    return f"portrait {n} face {f}: the exe's tiles differ (8x8 tiles row by row expected)"
        want = bytes([1] + AREA2[1:] + [0xFF]) + b"WIDE" + struct.pack("<10H", 400, *([0xFFFF] * 9))
        got = (tmp / "out/area_002_sprites.bin").read_bytes()
        if got != want:
            return f"area 2's sprites: {got.hex()} (want {want.hex()})"
        r = subprocess.run([str(exe), "--mod-check", str(mod)], cwd=exe.parent, capture_output=True, text=True,
                           encoding="utf-8", errors="replace", timeout=300)
        if r.returncode or "1 field sheets" not in r.stdout or "2 portraits" not in r.stdout:
            return f"--mod-check: {(r.stdout + r.stderr)[-300:]}"

        # ---- broken ones
        sheet = lambda p: palette_png(p, 1)  # noqa: E731
        cases = [("sheets/65535.png", sheet, "a sheet's file is its number"),
                 ("sheets/0400.png", sheet, "a sheet's file is its number"),
                 ("sheets/005.json", lambda p: (sheet(p.with_suffix(".png")), p.write_text("{}")),
                  "only a new sheet (336 and up) has one"),
                 ("sheets/400.json", lambda p: (sheet(p.with_suffix(".png")), p.write_text('{"shade": 1}')),
                  '"shade": the keys are'),
                 ("portraits/000.png", lambda p: portrait_png(p, 1, 0), "a portrait's file is its character's"),
                 ("portraits/255.png", lambda p: portrait_png(p, 1, 0), "a portrait's file is its character's"),
                 ("portraits/176.png", lambda p: Image.new("P", (100, 64)).save(p), "must be 64 high and 64 a face"),
                 ("portraits/177.png", lambda p: portrait_png(p, 10, 0), "1 to 9 faces"),
                 ("maps/area_002/sprites.json", lambda p: area2(p.parents[2], [0, 255]), "sprites[1]: a game code"),
                 ("maps/area_002/sprites.json", lambda p: area2(p.parents[2], [{"sheet": 255}]), "sprites[0]"),
                 ("maps/area_002/sprites.json", lambda p: area2(p.parents[2], [1] * 15), "up to 14 sprites")]
        for i, (name, make, want) in enumerate(cases):
            bad = tmp / f"bad{i}" / "sprites_bad"
            bad.mkdir(parents=True)
            for d in ("sheets", "portraits"):
                (bad / d).mkdir()
            manifest(bad)
            make(bad / name)
            r = dump(exe, bad, tmp / f"bad{i}/out")
            txt = r.stdout + r.stderr
            short = name.split("/", 1)[1] if name.startswith("maps/") else name
            if not r.returncode or short not in txt or want not in txt:
                return f"broken {name} ({want}): {txt[-300:]}"

        # ---- task 2: in the game
        (tmp / "o.ini").write_text("hd_text = 0\ntext_speed = 3\n")
        start = {"map": {"area": 2, "x": 7, "y": 5, "dir": "south"}}
        red, blue, green = (240, 16, 16), (16, 32, 240), (16, 224, 40)
        runs = {}
        for name in ("list", "start", "portrait"):
            mods = tmp / f"mods_{name}"
            m = mods / "sprites_swap"
            (m / "sheets").mkdir(parents=True)
            if name == "list":
                manifest(m, start)
                solid(m / "sheets/400.png", red)
                area2(m, [{"sheet": 400}] + AREA2[1:])
            elif name == "start":
                manifest(m, dict(start, player_sprite=401))
                solid(m / "sheets/401.png", blue)
            else:
                manifest(m, dict(start, scene=205))
                (m / "portraits").mkdir()
                Image.new("RGBA", (64, 64), green + (255,)).save(m / "portraits/176.png")
                (m / "main.lua").write_text('return function(mod)\n  mod.scenes:replace(205, function(s)\n'
                                            '    s:say("p")\n  end)\nend\n')
                (m / "lang/en-US").mkdir(parents=True)
                (m / "lang/en-US/messages.txt").write_text("p = <FB 00 B0 00>Who is it?\n")
            d = tmp / f"{name}.bin"
            err, shot, _ = tmm.play(exe, tmp, name, mods, tmm.NEW_RS, 4200 if name == "portrait" else 3600, dump=d)
            if not shot or not d.exists():
                return f"{name}: no frame / dump\n{err[-300:]}"
            runs[name] = (shot, d, err)
        for name, colour in (("list", red), ("start", blue)):
            pal, vram = slot0(runs[name][1])
            if pal[2:4] != rgb555(colour) or vram != b"\x11" * 0x900:
                return (f"{name}: the player's slot is not the mod's sheet (palette {pal[:8].hex()}, "
                        f"tiles {vram[:8].hex()})")
        if "port: player sheet 401" not in runs["start"][2]:
            return "start: no \"port: player sheet 401\" in the log"
        im = Image.open(io.BytesIO(runs["portrait"][0])).convert("RGB")
        n = sum(1 for y in range(im.height) for x in range(im.width)
                if (lambda c: c[1] > 180 and c[0] < 60 and c[2] < 80)(im.getpixel((x, y))))
        if n < 3000:
            return f"portrait: {n} green px on the frame (character 176's 64x64 portrait expected)"
        print(f"ok: sheet 400, portraits 176 (3 faces) and 5, area 2's list form built; {len(cases)} broken ones "
              f"refused; in the game a list's {{\"sheet\": 400}}, start.player_sprite 401 and portrait 176 shown")
        return None
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    err = main(sys.argv[1] if len(sys.argv) > 1 else "../Medabots/build/scratch/native_mods")
    if err:
        print("FAIL:", err)
        sys.exit(1)
    print("PASS")
