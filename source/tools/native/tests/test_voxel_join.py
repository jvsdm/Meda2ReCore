"""Field view 3D: an object the game makes of several sprites stands as one.

Usage: py -3.12 tools/native/tests/test_voxel_join.py <tree> [exe name]
The hangar at the Fort's entrance (area 166): the plane is four sprites of a tile each, two over two, there late in the
story; a mod made here has them there from the start. Checked: the plane in the 3D picture is the 2D one, a little
larger (else each sprite stands on its own foot line and its halves are of two sizes, apart)."""
import json
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

MAPS = Path(__file__).resolve().parents[4] / "Medabots/data/maps"
AREA, PIECES = 166, (18, 19, 20, 21)
ALIKE = 0.97


def make_mod(root):
    mod = root / "mods/plane"
    shutil.copytree(MAPS / f"area_{AREA}", mod / f"maps/area_{AREA}")
    area = json.loads((MAPS / f"area_{AREA}/area.json").read_text(encoding="utf-8"))
    area.pop("tilemaps_unused", None)  # layers 2 and 3: the image's
    (mod / f"maps/area_{AREA}/area.json").write_text(json.dumps(area), encoding="utf-8")
    (mod / "maps/gfx").mkdir()
    for p in (MAPS / "gfx").iterdir():
        if p.stem in (area["tiles"], area["animtiles"], area["tilemaps"], area["palette"]):
            shutil.copy(p, mod / "maps/gfx")
    npcs = mod / f"maps/area_{AREA}/npcs.json"
    j = json.loads(npcs.read_text(encoding="utf-8"))
    for i in PIECES:
        j["npcs"][i]["phases"] = list(range(16))
    npcs.write_text(json.dumps(j), encoding="utf-8")
    (mod / "manifest.json").write_text(json.dumps({
        "id": "plane", "name": "plane", "version": "1.0", "api": 1,
        "rulesets": [{"key": "m", "base": "none", "name": {"en-US": "M"}, "description": {"en-US": "plane"},
                      "start": {"map": {"area": AREA, "x": 9, "y": 13, "dir": "south"}}}]}), encoding="utf-8")
    return mod.parent


def picture(exe, tmp, mods, view):
    from PIL import Image
    ini, shot = tmp / f"o{view}.ini", tmp / f"s{view}.bmp"
    ini.write_text(f"hd_text = 1\nwidescreen = 1\nfield_3d = {view}\n")
    r = subprocess.run([str(exe), "--hidden", "--mute", "--options", str(ini), "--mods", str(mods), "--playtest",
                        f"mod:plane:m@{AREA},9,13", "--save", str(tmp / f"s{view}.sav"), "--frames", "700", "--shot-hd",
                        str(shot)], cwd=exe.parent, capture_output=True, text=True, timeout=600)
    if r.returncode or not shot.exists():
        raise SystemExit(f"FAIL: field_3d = {view}: exit {r.returncode} {r.stderr[-600:]}")
    with Image.open(shot) as im:
        return im.convert("RGB")


def box_of(im, colours):
    w, h = im.size
    px = im.load()
    at = [(x, y) for y in range(h) for x in range(w // 5, w * 2 // 5) if px[x, y] in colours]
    xs, ys = [p[0] for p in at], [p[1] for p in at]
    return min(xs), min(ys), max(xs) + 1, max(ys) + 1


def alike(a, b, colours):
    """The 2D plane's pixels (4 by 4 on the screen) and the share of them the 3D one has too, at the best size and lean
    (the camera's), two screen pixels off at most."""
    import numpy as np
    code = lambda im: (np.asarray(im).astype(np.int64) * (65536, 256, 1)).sum(2)
    a, b = code(a), code(b)
    ys, xs = np.nonzero(np.isin(a[2::4, 2::4], [r * 65536 + g * 256 + c for r, g, c in colours]))
    v, h, w = a[2::4, 2::4][ys, xs], *b.shape
    pad = np.pad(b, 26)
    near = np.stack([pad[24 + i:24 + i + h, j:j + w + 48] for i in range(5) for j in range(5)])
    y = (ys * 4 + 2) * h // a.shape[0]
    best = 0
    for wide in np.arange(1.0, 1.4, 0.02):
        for lean in np.arange(-0.4, 0.41, 0.04):
            x0 = (xs * 4 + 2) * wide + (y - h / 2) * lean + 24
            for at in range(-24, 25, 2):
                x = np.round(x0 + at).astype(int).clip(0, w + 43)
                best = max(best, (near[:, y, x] == v).any(0).sum())
    return len(v), best / len(v)


def main(tree, exe_name="medabots_ja_fontes.exe"):
    exe = Path(tree).resolve() / "build_native" / exe_name
    with tempfile.TemporaryDirectory(prefix="mb_voxjoin_") as tmp:
        tmp = Path(tmp)
        mods = make_mod(tmp)
        flat, deep = picture(exe, tmp, mods, 0), picture(exe, tmp, mods, 1)
    near = flat.crop((380, 290, 512, 445))
    rest = {c for box in ((330, 200, 640, 285), (330, 446, 580, 480), (520, 290, 640, 420))
            for _, c in flat.crop(box).getcolors(1 << 20)}
    plane = {c for n, c in near.getcolors(1 << 20) if c not in rest}
    n, best = alike(flat.crop(box_of(flat, plane)), deep.crop(box_of(deep, plane)), plane)
    print(f"the plane: {len(plane)} colours, {n} px, {best:.3f} alike")
    if n < 500:
        return f"the plane is not there: {n} px"
    if best < ALIKE:
        return f"the plane in 3D is not the 2D one: {best:.3f} alike"
    return None


if __name__ == "__main__":
    err = main(*sys.argv[1:])
    print("FAIL: " + err if err else "PASS: the plane of four sprites stands as one")
    sys.exit(1 if err else 0)
