"""Field view 3D on every map: what stands, what lies, and the objects it breaks.

Usage: py -3.12 tools/native/voxel_report.py <tree> <out dir> [areas, e.g. 0-191 or 3,7,16] [--jobs N] [--shots]
(--shots: a 3D picture of each map's middle in shots/)
Each map is played (--playtest, the map's middle) with --voxel and MB_VOXEL_DUMP: the port writes the map's art,
its collision map and the standing runs of every column (port_voxel.c, find_runs). Seams are counted
(analyse): where the 3D view pulls the art apart. A report (report.md) lists every map with its counts and the places
with the most; dumps/ keeps the raw
files for a second look (voxel_report.py --redo reads them again without playing)."""
import json
import struct
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import numpy as np

MAX_RUNS = 32
RUN = np.dtype([("a", "<i2"), ("b", "<i2"), ("h", "<i2"), ("pad", "<i2"), ("grp", "<i4")])
FOOT_GAP = 8     # feet further apart than this split an object


def read_dump(path):
    d = path.read_bytes()
    w, h, tw, th, ox, oy = struct.unpack_from("<6i", d, 0)
    o = 24
    col = np.frombuffer(d, np.uint8, tw * th, o).reshape(th, tw)
    o += tw * th
    atlas = np.frombuffer(d, np.uint32, w * h, o).reshape(h, w)
    o += w * h * 4
    nrun = np.frombuffer(d, np.int32, w, o)
    o += w * 4
    runs = np.frombuffer(d, RUN, w * MAX_RUNS, o).reshape(w, MAX_RUNS)
    return w, h, col, atlas, nrun, runs


def analyse(path):
    """Seams: two neighbouring art pixels the 3D view pulls apart. 'tear': side by side, standing on feet more than
    FOOT_GAP rows apart (a tree in slices, a wall in steps); 'edge': one stands, the other lies (a crown half flat).
    Counted per 32-px cell; the cells with the most are the places to look at."""
    w, h, col, atlas, nrun, runs = read_dump(path)
    art = (atlas >> 24) != 0
    foot = np.full((h, w), -1, np.int32)
    for x in range(w):
        for k in range(nrun[x]):
            r = runs[x, k]
            if r["h"] > 0:  # a run with no height lies
                foot[r["a"]:r["b"] + 1, x] = r["b"] + 1
    st = (foot >= 0) & art
    both = st[:, 1:] & st[:, :-1]
    tear = np.zeros((h, w), bool)
    tear[:, 1:] = both & (np.abs(foot[:, 1:] - foot[:, :-1]) > FOOT_GAP)
    edge = np.zeros((h, w), bool)
    a2 = art[:, 1:] & art[:, :-1]
    edge[:, 1:] |= a2 & (st[:, 1:] != st[:, :-1])
    a2 = art[1:, :] & art[:-1, :]
    edge[1:, :] |= a2 & (st[1:, :] != st[:-1, :]) & ~st[1:, :]  # standing above lying: a foot on the ground is fine
    cells = {}
    for name, m in (("tear", tear), ("edge", edge)):
        ys, xs = np.nonzero(m)
        for y, x in zip(ys // 32, xs // 32):
            c = cells.setdefault((int(x) * 32, int(y) * 32), {"tear": 0, "edge": 0})
            c[name] += 1
    worst = sorted(cells.items(), key=lambda kv: -(kv[1]["tear"] + kv[1]["edge"]))[:8]
    return {"w": w, "h": h, "art": int(art.sum()), "stand": int(st.sum()), "tear": int(tear.sum()),
            "edge": int(edge.sum()), "worst": [[k[0], k[1], v["tear"], v["edge"]] for k, v in worst]}


def play(exe, area, dump, size, shot=None):
    tx, ty = max(1, size[0] // 4), max(1, size[1] // 4)
    env = dict(**__import__("os").environ, MB_VOXEL_DUMP=str(dump))
    ini = dump.with_suffix(".ini")
    ini.write_text("hd_text = 1\nwidescreen = 1\n")
    cmd = [str(exe), "--hidden", "--mute", "--voxel", "--options", str(ini), "--playtest", f"2core@{area},{tx},{ty}",
           "--frames", "1300"] + (["--shot-hd", str(shot)] if shot else [])
    r = subprocess.run(cmd, cwd=exe.parent, env=env, capture_output=True, text=True, timeout=300)
    ini.unlink(missing_ok=True)
    if shot and shot.exists():  # a small PNG to look at (the BMP is 3.5 MB)
        from PIL import Image
        Image.open(shot).convert("RGB").resize((720, 320)).save(shot.with_suffix(".png"))
        shot.unlink()
    return r.returncode, r.stderr[-300:]


def areas_arg(s):
    out = []
    for part in s.split(","):
        a, _, b = part.partition("-")
        out += list(range(int(a), int(b or a) + 1))
    return out


def main(argv):
    tree, out = Path(argv[0]).resolve(), Path(argv[1]).resolve()
    rest = argv[2:]
    redo = "--redo" in rest
    shots = "--shots" in rest
    jobs = int(rest[rest.index("--jobs") + 1]) if "--jobs" in rest else 3
    sel = [a for a in rest if a[0].isdigit() and (rest.index(a) == 0 or rest[rest.index(a) - 1] != "--jobs")]
    areas = areas_arg(sel[0]) if sel else list(range(192))
    exe = tree / "build_native" / "medabots_ja_fontes.exe"
    maps = tree.parent.parent.parent / "data" / "maps"
    names = json.loads((tree.parent.parent.parent.parent / "Medabots-Studio/src/Medabots.Data/Catalog/map_names.json")
                       .read_text(encoding="utf8"))["rokusho-us"]
    (out / "dumps").mkdir(parents=True, exist_ok=True)
    (out / "shots").mkdir(parents=True, exist_ok=True)

    def one(a):
        dump = out / "dumps" / f"area_{a:03d}.bin"
        if not redo or not dump.exists():
            size = json.loads((maps / f"area_{a:03d}" / "area.json").read_text())["size_8px"]
            dump.unlink(missing_ok=True)
            code, err = play(exe, a, dump, size, out / "shots" / f"area_{a:03d}.bmp" if shots else None)
            if not dump.exists():
                return a, {"error": f"exit {code}, no dump: {err.strip()[-160:]}"}
        try:
            return a, analyse(dump)
        except Exception as e:  # noqa: BLE001
            return a, {"error": repr(e)}

    with ThreadPoolExecutor(jobs) as ex:
        results = dict(ex.map(one, areas))
    lines = ["# Field view 3D: every map", "",
             "tear: neighbouring pixels standing at depths more than 8 rows apart; edge: standing next to lying. "
             "Per 1000 art pixels in the last columns.", "",
             "| map | name | size | art px | standing % | tear | edge | tear/1k | edge/1k |",
             "|---|---|---|---|---|---|---|---|---|"]
    detail = []
    tot = {"tear": 0, "edge": 0, "err": 0}
    for a in areas:
        r = results[a]
        nm = names[a] if a < len(names) else "?"
        if "error" in r:
            tot["err"] += 1
            lines.append(f"| {a} | {nm} | - | - | - | - | - | - | {r['error']} |")
            continue
        tot["tear"] += r["tear"]
        tot["edge"] += r["edge"]
        k = max(1, r["art"]) / 1000
        lines.append(f"| {a} | {nm} | {r['w']}x{r['h']} | {r['art']} | {100 * r['stand'] // max(1, r['art'])} | "
                     f"{r['tear']} | {r['edge']} | {r['tear'] / k:.1f} | {r['edge'] / k:.1f} |")
        if r["worst"] and r["worst"][0][2] + r["worst"][0][3] >= 20:
            detail.append(f"- **{a} {nm}**: " + "; ".join(f"({x},{y}) t{tt} e{ee}" for x, y, tt, ee in r["worst"]
                                                         if tt + ee >= 10))
    lines += ["", f"Total: {tot['tear']} tear, {tot['edge']} edge, {tot['err']} maps not read.", "",
              "## Places to look at (32-px cells, map pixels)", ""] + detail
    (out / "report.md").write_text("\n".join(lines) + "\n", encoding="utf8")
    (out / "report.json").write_text(json.dumps({str(k): v for k, v in results.items()}), encoding="utf8")
    print(f"{len(areas)} maps: {tot['tear']} tear, {tot['edge']} edge, {tot['err']} not read -> {out / 'report.md'}")


if __name__ == "__main__":
    main(sys.argv[1:])
