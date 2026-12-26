"""Field sheets in mods (docs/MODS.md, "Field sheets"): a mod's sheets/NNN.png replaces field sheet NNN while its
ruleset is the save's.

Usage: py -3.12 tools/native/tests/test_mod_sheets.py <tree>

Task 1 (--maps-dump MODDIR OUTDIR): sheets made here (no game art in the repo), a palette PNG at 4 bits, one at 8 bits
saved by another encoder path (optimize), an RGBA one with 15 opaque colours: the exe's tiles and palette are the
bytes of ../Medabots tools/field_sheets.py from_png. Broken sheets are refused, the file named: wrong size, an index
past 15, 16 opaque colours, a name that is not a number, a number past 65534, a file that is not a PNG.

Task 2 (in the game): NEW GAME in a mod's ruleset that replaces sheet 0 (the player's) with a sheet of one colour: the
field's frame differs from the same start without it, and the image's gFieldSpriteTiles[0] / gFieldSpritePalettes[0]
slots point into the mods' map region (--image-dump). With "name_entry" in the start, the name entry's walking boy
(top left) is that sheet's: red there."""
import json
import struct
import subprocess
import sys
import tempfile
import shutil
from pathlib import Path

from PIL import Image

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import test_mod_maps as tmm  # noqa: E402  (play, NEW_RS)

MEDABOTS = Path(__file__).resolve().parents[4] / "Medabots"
sys.path.insert(0, str(MEDABOTS / "tools"))
from field_sheets import from_png  # noqa: E402


def pattern(k):
    return [(x * 7 + y * 3 + k) % 16 for y in range(24) for x in range(192)]


def palette_png(path, k, bits_16=True, optimize=False):
    im = Image.new("P", (192, 24))
    im.putdata(pattern(k))
    pal = []
    for i in range(16 if bits_16 else 256):
        pal += [(i * 16 + k) & 0xFF, (i * 40) & 0xFF, (255 - i * 9) & 0xFF]
    im.putpalette(pal)
    im.save(path, optimize=optimize)


def rgba_png(path, ncolours=15):
    im = Image.new("RGBA", (192, 24))
    px = []
    for y in range(24):
        for x in range(192):
            v = (x + 2 * y) % (ncolours + 1)
            px.append((0, 0, 0, 0) if v == 0 else (v * 16, 255 - v * 8, (v * 37) & 0xF8, 255))
    im.putdata(px)
    im.save(path)


def manifest(mod, start=None):
    rs = {"key": "s", "base": "none", "name": {"en-US": "S"}, "description": {"en-US": "sheets"}}
    if start:
        rs["start"] = start
    (mod / "manifest.json").write_text(json.dumps({"id": mod.name, "name": mod.name, "version": "1.0", "api": 2,
                                                   "rulesets": [rs]}), encoding="utf-8")


def dump(exe, mod, out):
    out.mkdir(exist_ok=True)
    return subprocess.run([str(exe), "--maps-dump", str(mod), str(out)], cwd=exe.parent, capture_output=True,
                          text=True, encoding="utf-8", errors="replace", timeout=300)


def symbol(tree, name):
    for line in (tree / "medabots_rokusho.map").read_text(errors="replace").splitlines():
        p = line.split()
        if len(p) == 2 and p[1] == name and p[0].startswith("0x08"):
            return int(p[0], 16) - 0x08000000
    raise SystemExit(f"{name} not in the map file")


def main(tree):
    tree = Path(tree).resolve()
    exe = tree / "build_native/medabots.exe"
    tmp = Path(tempfile.mkdtemp(prefix="mb_sheets_"))
    try:
        # ---- task 1: conversion
        mod = tmp / "sheets_ok"
        (mod / "sheets").mkdir(parents=True)
        manifest(mod)
        palette_png(mod / "sheets/005.png", 1)
        palette_png(mod / "sheets/061.png", 2, bits_16=False, optimize=True)
        rgba_png(mod / "sheets/097.png")
        (mod / "sheets/notes.txt").write_text("not a sheet")   # not a .png: left alone
        r = dump(exe, mod, tmp / "out")
        if r.returncode:
            return f"--maps-dump failed: {(r.stdout + r.stderr)[-400:]}"
        for n in (5, 61, 97):
            tiles, pal = from_png(mod / f"sheets/{n:03d}.png")
            got_t = (tmp / f"out/area_000_sheet{n:03d}_tiles.bin").read_bytes()
            got_p = (tmp / f"out/area_000_sheet{n:03d}_pal.bin").read_bytes()
            if got_t != tiles or got_p != pal:
                return f"sheet {n}: the exe's {'tiles' if got_t != tiles else 'palette'} differ from field_sheets.py"
        real = Path(__file__).resolve().parents[4] / "Medabots-Remake/art/field_sheets/novas/henry_m1.png"
        if real.exists():   # a sheet drawn in an editor (other encoder), when the remake is next to this repo
            shutil.copy(real, mod / "sheets/000.png")
            r = dump(exe, mod, tmp / "out2")
            tiles, pal = from_png(real)
            if r.returncode or (tmp / "out2/area_000_sheet000_tiles.bin").read_bytes() != tiles \
                    or (tmp / "out2/area_000_sheet000_pal.bin").read_bytes() != pal:
                return f"{real.name}: the exe's sheet differs from field_sheets.py ({(r.stdout + r.stderr)[-200:]})"
        r = subprocess.run([str(exe), "--mod-check", str(mod)], cwd=exe.parent, capture_output=True, text=True,
                           encoding="utf-8", errors="replace", timeout=300)
        if r.returncode or "field sheets" not in r.stdout:
            return f"--mod-check: {(r.stdout + r.stderr)[-300:]}"

        # ---- broken sheets
        def bad_size(p):
            Image.new("P", (96, 24)).save(p)

        def bad_index(p):
            im = Image.new("P", (192, 24))
            im.putdata([17] * (192 * 24))
            im.putpalette([0] * 768)
            im.save(p, bits=8)

        cases = [("004.png", bad_size, "must be 192x24"), ("004.png", bad_index, "colour index 17 > 15"),
                 ("004.png", lambda p: rgba_png(p, 16), "more than 15 opaque colours"),
                 ("4.png", lambda p: palette_png(p, 1), "a sheet's file is its number"),
                 ("65535.png", lambda p: palette_png(p, 1), "a sheet's file is its number"),
                 ("004.png", lambda p: p.write_bytes(b"GIF89a not a png"), "not a PNG")]
        for i, (name, make, want) in enumerate(cases):
            bad = tmp / f"bad{i}" / "sheets_bad"
            (bad / "sheets").mkdir(parents=True)
            manifest(bad)
            make(bad / "sheets" / name)
            r = dump(exe, bad, tmp / f"bad{i}/out")
            txt = r.stdout + r.stderr
            if not r.returncode or f"sheets/{name}" not in txt or want not in txt:
                return f"broken sheet {name} ({want}): {txt[-300:]}"

        # ---- task 2: in the game
        tiles_sym, pals_sym = symbol(tree, "gFieldSpriteTiles"), symbol(tree, "gFieldSpritePalettes")
        (tmp / "o.ini").write_text("hd_text = 0\n")
        start = {"map": {"area": 2, "x": 7, "y": 5, "dir": "south"}}
        frames = {}
        for name, with_sheet in (("plain", False), ("sheet", True), ("name", True)):
            mods = tmp / f"mods_{name}"
            m = mods / "sheet_swap"
            m.mkdir(parents=True)
            manifest(m, dict(start, name_entry=True) if name == "name" else start)
            if with_sheet:
                (m / "sheets").mkdir()
                im = Image.new("RGBA", (192, 24), (240, 16, 16, 255))   # a red block in every frame
                im.save(m / "sheets/000.png")
            err, shot, img = tmm.play(exe, tmp, name, mods, tmm.NEW_RS, 3500 if name == "name" else 3600)
            if not shot or not img:
                return f"{name}: no frame / image dump\n{err[-300:]}"
            frames[name] = (shot, img)
        img = frames["sheet"][1]
        t0 = struct.unpack_from("<I", img, tiles_sym)[0]
        p0 = struct.unpack_from("<I", img, pals_sym)[0]
        if not (0x09000000 <= t0 < 0x09800000 and 0x09000000 <= p0 < 0x09800000):
            return f"gFieldSpriteTiles[0] = {t0:#x}, gFieldSpritePalettes[0] = {p0:#x}: not the mod's"
        if struct.unpack_from("<I", frames["plain"][1], tiles_sym)[0] >= 0x09000000:
            return "without sheets/ the slot points into the mods' region"
        if frames["plain"][0] == frames["sheet"][0]:
            return "the field's frame is the same with sheet 0 replaced"
        im = Image.open(__import__("io").BytesIO(frames["name"][0])).convert("RGB")
        red = sum(1 for y in range(8, 40) for x in range(8, 40) if (lambda c: c[0] > 200 and c[1] < 60 and c[2] < 60)(im.getpixel((x, y))))
        if red < 50:
            return f"the name entry's walking boy is not sheet 0's ({red} red px in its corner)"
        print("ok: 3 sheets as field_sheets.py builds them" + (", the remake's Henry too" if real.exists() else "")
              + f", {len(cases)} broken ones refused; sheet 0 of the ruleset at {t0:#x} on the field and in the name entry")
        return None
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    err = main(sys.argv[1] if len(sys.argv) > 1 else "../Medabots/build/scratch/native_mods")
    if err:
        print("FAIL:", err)
        sys.exit(1)
    print("PASS")
