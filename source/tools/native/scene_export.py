"""Turns a --dump of the PC build (a field scene) into the data of the HD-2D preview.

Reads the BG layers of the whole area from VRAM (not only the screen), the sprites from OAM and the area's
collision grid from ../Medabots/data/maps, and writes <out>/scene.json with the images as PNG data URIs.

    py -3.12 tools/native/scene_export.py build_native/lab.dump preview/lab
"""
import os, base64, io, json, struct, sys
from pathlib import Path
from PIL import Image

ROOT = Path(__file__).resolve().parents[2]
# the ../Medabots project (toolchain, ROM finder, data); env MEDABOTS_DIR when this tree is elsewhere (an Expanded
# tree generated under ../Medabots/build/scratch)
MEDABOTS = Path(os.environ.get("MEDABOTS_DIR", ROOT.parent / "Medabots"))
MAPS = MEDABOTS / "data/maps"


def load_dump(path):
    raw = Path(path).read_bytes()
    assert raw.startswith(b"MBDUMP1\n")
    nl = raw.index(b"\n", 8)
    hdr = dict(kv.split("=") for kv in raw[8:nl].decode().split())
    p = nl + 1
    mem = {}
    for name, size in (("io", 0x400), ("pal", 0x400), ("vram", 0x18000), ("oam", 0x400), ("ewram", 0x40000),
                       ("iwram", 0x8000)):
        mem[name] = raw[p:p + size]
        p += size
    return hdr, mem


def rgb(c):
    r, g, b = c & 31, (c >> 5) & 31, (c >> 10) & 31
    return (r << 3 | r >> 2, g << 3 | g >> 2, b << 3 | b >> 2)


def palette(mem):
    return [rgb(struct.unpack_from("<H", mem["pal"], i * 2)[0]) for i in range(512)]


def render_bg(mem, pal, n, w, h):
    """Text BG n over the whole w x h pixel area (RGBA, index 0 transparent)."""
    cnt = struct.unpack_from("<H", mem["io"], 0x08 + n * 2)[0]
    char_base, map_base = ((cnt >> 2) & 3) * 0x4000, ((cnt >> 8) & 0x1F) * 0x800
    bpp8, size = (cnt >> 7) & 1, cnt >> 14
    vram = mem["vram"]
    img = Image.new("RGBA", (w, h))
    px = img.load()
    for ty in range(h // 8):
        for tx in range(w // 8):
            sb = 0
            if size == 1:
                sb = tx >> 5
            elif size == 2:
                sb = ty >> 5
            elif size == 3:
                sb = (tx >> 5) + (ty >> 5) * 2
            e = struct.unpack_from("<H", vram, map_base + sb * 0x800 + ((ty & 31) * 32 + (tx & 31)) * 2)[0]
            tile, hf, vf, pb = e & 0x3FF, (e >> 10) & 1, (e >> 11) & 1, e >> 12
            for y in range(8):
                for x in range(8):
                    sx, sy = (7 - x if hf else x), (7 - y if vf else y)
                    if bpp8:
                        a = char_base + tile * 64 + sy * 8 + sx
                        idx = vram[a] if a < 0x10000 else 0
                        col = pal[idx]
                    else:
                        a = char_base + tile * 32 + sy * 4 + (sx >> 1)
                        idx = (vram[a] >> ((sx & 1) * 4)) & 15 if a < 0x10000 else 0
                        col = pal[pb * 16 + idx]
                    if idx:
                        px[tx * 8 + x, ty * 8 + y] = col + (255,)
    return img, cnt & 3


OBJ_W = [[8, 16, 32, 64], [16, 32, 32, 64], [8, 8, 16, 32]]
OBJ_H = [[8, 16, 32, 64], [8, 8, 16, 32], [16, 32, 32, 64]]


def sprites(mem, pal):
    oam, vram, io_ = mem["oam"], mem["vram"], mem["io"]
    one_d = (struct.unpack_from("<H", io_, 0)[0] >> 6) & 1
    out = []
    for i in range(128):
        a0, a1, a2 = struct.unpack_from("<HHH", oam, i * 8)
        affine, dbl, mode, bpp8, shape = (a0 >> 8) & 1, (a0 >> 9) & 1, (a0 >> 10) & 3, (a0 >> 13) & 1, a0 >> 14
        if (not affine and dbl) or shape == 3 or mode == 2:
            continue
        w, h = OBJ_W[shape][a1 >> 14], OBJ_H[shape][a1 >> 14]
        y, x = a0 & 0xFF, a1 & 0x1FF
        if y >= 160:
            y -= 256
        if x >= 256:
            x -= 512
        if y + h <= 0 or y >= 160 or x + w <= 0 or x >= 240:
            continue
        tile, prio, pb = a2 & 0x3FF, (a2 >> 10) & 3, a2 >> 12
        img = Image.new("RGBA", (w, h))
        px = img.load()
        for ty in range(h):
            for tx in range(w):
                if bpp8:
                    ti = tile + ((ty >> 3) * (w >> 3) + (tx >> 3)) * 2 if one_d else tile + (ty >> 3) * 32 + (tx >> 3) * 2
                    idx = vram[0x10000 + (ti & 0x3FF) * 32 + (ty & 7) * 8 + (tx & 7)]
                    col = pal[256 + idx]
                else:
                    ti = tile + (ty >> 3) * (w >> 3) + (tx >> 3) if one_d else tile + (ty >> 3) * 32 + (tx >> 3)
                    b = vram[0x10000 + (ti & 0x3FF) * 32 + (ty & 7) * 4 + ((tx & 7) >> 1)]
                    idx = (b >> ((tx & 1) * 4)) & 15
                    col = pal[256 + pb * 16 + idx]
                if idx:
                    dx = w - 1 - tx if (not affine and (a1 >> 12) & 1) else tx
                    dy = h - 1 - ty if (not affine and (a1 >> 13) & 1) else ty
                    px[dx, dy] = col + (255,)
        if img.getbbox():
            out.append({"oam": i, "x": x, "y": y, "w": w, "h": h, "prio": prio, "png": data_uri(img)})
    return out


def data_uri(img):
    buf = io.BytesIO()
    img.save(buf, "PNG", optimize=True)
    return "data:image/png;base64," + base64.b64encode(buf.getvalue()).decode()


def main():
    dump, out = sys.argv[1], Path(sys.argv[2])
    hdr, mem = load_dump(dump)
    pal = palette(mem)
    area = int(hdr["area"])
    w, h = int(hdr["map_w"]) * 8, int(hdr["map_h"]) * 8
    cam = [int(v) for v in hdr["bg2"].split(",")]
    layers = []
    composite = Image.new("RGBA", (w, h), pal[0] + (255,))
    for n in (3, 2, 1):  # back to front
        img, prio = render_bg(mem, pal, n, w, h)
        layers.append({"bg": n, "prio": prio, "png": data_uri(img)})
        composite.alpha_composite(img)
    meta = json.loads((MAPS / f"area_{area:03d}/area.json").read_text())
    coll_area = meta.get("collision", f"area_{area:03d}")
    coll = (MAPS / f"{coll_area}/collision.txt").read_text().split()
    spr = sprites(mem, pal)
    for s in spr:  # screen -> area pixels
        s["mx"], s["my"] = s["x"] + cam[0], s["y"] + cam[1]
    out.mkdir(parents=True, exist_ok=True)
    composite.save(out / "composite.png")
    scene = {"area": area, "width": w, "height": h, "camera": cam, "collision": coll,
             "composite": data_uri(composite), "layers": layers, "sprites": spr}
    (out / "scene.json").write_text(json.dumps(scene))
    print(f"area {area}: {w}x{h} px, {len(coll[0])}x{len(coll)} cells, {len(spr)} sprites -> {out}")


if __name__ == "__main__":
    main()
