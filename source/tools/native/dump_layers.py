# MBDUMP1 (medabots.exe --dump) -> ui_referencia-style layers: <out>/bg0..bg3.png (each BG's whole tilemap, alpha
# where index 0) + obj.png (the sprites, 240x160 as on screen) + _composta.png (the frame itself, from the --shot bmp) + _info.txt (BGCNT, scroll, priority).
import sys
from pathlib import Path
from PIL import Image


def load(path):
    b = Path(path).read_bytes()
    i = b.index(b"\n", 8) + 1   # past "MBDUMP1\n" and the header line
    io, pal, vram = b[i:i + 0x400], b[i + 0x400:i + 0x800], b[i + 0x800:i + 0x800 + 0x18000]
    oam = b[i + 0x18800:i + 0x18C00]
    return io, pal, vram, oam


SIZES = {(0, 0): (8, 8), (0, 1): (16, 16), (0, 2): (32, 32), (0, 3): (64, 64), (1, 0): (16, 8), (1, 1): (32, 8),
         (1, 2): (32, 16), (1, 3): (64, 32), (2, 0): (8, 16), (2, 1): (8, 32), (2, 2): (16, 32), (2, 3): (32, 64)}


def sprites(io, pal, vram, oam):
    """The sprites as on screen (240x160, unscaled: affine ones drawn at their size), back to front."""
    rgb = [((c & 31) * 255 // 31, (c >> 5 & 31) * 255 // 31, (c >> 10 & 31) * 255 // 31, 255)
           for c in (r16(pal, 0x200 + 2 * k) for k in range(256))]
    one_d = r16(io, 0) >> 6 & 1
    im = Image.new("RGBA", (240, 160))
    px = im.load()
    for k in range(127, -1, -1):
        a0, a1, a2 = r16(oam, 8 * k), r16(oam, 8 * k + 2), r16(oam, 8 * k + 4)
        if a0 >> 8 & 3 == 2:   # hidden
            continue
        w, h = SIZES.get((a0 >> 14, a1 >> 14), (8, 8))
        dbl = (a0 >> 8 & 3) == 3
        y, x = a0 & 255, a1 & 511
        if y >= 160: y -= 256
        if x >= 240: x -= 512
        if dbl: x, y = x + w // 2, y + h // 2
        c256, hf, vf = a0 >> 13 & 1, (a1 >> 12 & 1) and not a0 >> 8 & 1, (a1 >> 13 & 1) and not a0 >> 8 & 1
        tile, p = a2 & 0x3FF, a2 >> 12
        for yy in range(h):
            for xx in range(w):
                sx, sy = (w - 1 - xx if hf else xx), (h - 1 - yy if vf else yy)
                tx, ty = sx // 8, sy // 8
                if c256:
                    t = tile + (ty * (w // 8) * 2 + tx * 2 if one_d else ty * 32 + tx * 2)
                    v = vram[0x10000 + (t & 0x3FF) * 32 + (sy % 8) * 8 + sx % 8]
                    col = rgb[v] if v else None
                else:
                    t = tile + (ty * (w // 8) + tx if one_d else ty * 32 + tx)
                    o = 0x10000 + (t & 0x3FF) * 32 + (sy % 8) * 4 + (sx % 8) // 2
                    v = vram[o] >> 4 * (sx & 1) & 15
                    col = rgb[p * 16 + v] if v else None
                if col and 0 <= x + xx < 240 and 0 <= y + yy < 160:
                    px[x + xx, y + yy] = col
    return im


def r16(m, o):
    return int.from_bytes(m[o:o + 2], "little")


def layers(path, shot, out):
    io, pal, vram, oam = load(path)
    out = Path(out)
    out.mkdir(parents=True, exist_ok=True)
    rgb = [((c & 31) * 255 // 31, (c >> 5 & 31) * 255 // 31, (c >> 10 & 31) * 255 // 31, 255)
           for c in (r16(pal, 2 * k) for k in range(256))]
    disp = r16(io, 0)
    info = [f"DISPCNT {disp:04X} (mode {disp & 7}, BG on {''.join(str(n) for n in range(4) if disp >> (8 + n) & 1)})"]
    for n in range(4):
        cnt = r16(io, 8 + 2 * n)
        cb, sb, size, c256 = (cnt >> 2 & 3) * 0x4000, (cnt >> 8 & 31) * 0x800, cnt >> 14, cnt >> 7 & 1
        hof, vof = r16(io, 0x10 + 4 * n) & 511, r16(io, 0x12 + 4 * n) & 511
        info.append(f"bg{n}: BGCNT {cnt:04X} prio {cnt & 3} chars {cb:#06x} map {sb:#06x} size {size} "
                    f"{'256' if c256 else '16'}-colour scroll {hof},{vof} {'on' if disp >> (8 + n) & 1 else 'off'}")
        if not disp >> (8 + n) & 1:
            continue
        wt, ht = (64 if size & 1 else 32), (64 if size & 2 else 32)
        im = Image.new("RGBA", (wt * 8, ht * 8))
        px = im.load()
        for ty in range(ht):
            for tx in range(wt):
                blk = (tx // 32) + (ty // 32) * (2 if wt == 64 else 1)
                e = r16(vram, sb + blk * 0x800 + ((ty % 32) * 32 + tx % 32) * 2)
                t, hf, vf, p = e & 0x3FF, e >> 10 & 1, e >> 11 & 1, e >> 12
                for y in range(8):
                    for x in range(8):
                        sx, sy = (7 - x if hf else x), (7 - y if vf else y)
                        if c256:
                            v = vram[cb + t * 64 + sy * 8 + sx] if cb + t * 64 + 64 <= 0x10000 else 0
                            col = rgb[v] if v else None
                        else:
                            a = cb + t * 32 + sy * 4 + sx // 2
                            v = vram[a] >> 4 * (sx & 1) & 15 if a < 0x10000 else 0
                            col = rgb[p * 16 + v] if v else None
                        if col:
                            px[tx * 8 + x, ty * 8 + y] = col
        im.save(out / f"bg{n}.png")
    sprites(io, pal, vram, oam).save(out / "obj.png")
    if shot:
        Image.open(shot).convert("RGB").save(out / "_composta.png")
    (out / "_info.txt").write_text("\n".join(info) + "\n")
    return info


if __name__ == "__main__":
    print("\n".join(layers(sys.argv[1], sys.argv[2] if len(sys.argv) > 2 else None, sys.argv[3])))
