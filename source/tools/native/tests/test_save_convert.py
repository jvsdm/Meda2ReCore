"""Mods, Task 2: the big save (64 KB file) and the 8 KB save converted on open.

Usage: py -3.12 tools/native/tests/test_save_convert.py <tree>   (a tree built with --big-save --mod-slots)
Next to <tree>: native_exp/ (the 8 KB build, the "old" one) and wide_test/ (t.sav, kboot.txt: Continue to the field).
(a) the port's conversion (--save-convert IN OUT) equals ../Medabots/tools/save_convert.py --big-save-to, byte by byte;
(b) old build + t.sav and new build + another copy of t.sav reach the field by kboot.txt; their RAM (--dump) has the
    same money / name / counts, Medals, team (bare Tinpet N -> N in each build), inventory id by id, field state; the
    new build's slot file is 65536 bytes (+ 36 KB of Medal slots 30 on) and the 8 KB original is kept as <save>.8k."""
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

MEDABOTS = Path(__file__).resolve().parents[4] / "Medabots"
FRAMES = 4500


def symbols(tree):
    out = {}
    for m in re.finditer(r"^\s+0x([0-9a-f]{8})\s+(\w+)(?:\s*=.*)?$", (tree / "medabots_rokusho.map").read_text(), re.M):
        out.setdefault(m.group(2), int(m.group(1), 16))
    return out


def flags(tree):
    for line in (tree / "Makefile").read_text().splitlines():
        if line.startswith("CPPFLAGS") and ":=" in line:
            return dict(re.findall(r"-D(\w+)=(\w+)", line))
    return {}


def run(exe, save, dump, keys, extra=()):
    r = subprocess.run([str(exe), "--hidden", "--mute", "--save", str(save), "--keys", str(keys), "--frames",
                        str(FRAMES), "--dump", str(dump), *extra], cwd=exe.parent, capture_output=True, text=True,
                       timeout=600)
    return r.returncode


def ram(dump):
    """addr -> byte reader over a --dump file (EWRAM, IWRAM)."""
    b = dump.read_bytes()
    body = b[b.index(b"\n", 8) + 1:]
    ew = body[0x400 + 0x400 + 0x18000 + 0x400:][:0x40000]
    iw = body[0x400 + 0x400 + 0x18000 + 0x400 + 0x40000:][:0x8000]

    def get(a, n):
        if 0x02000000 <= a < 0x02040000:
            return ew[a - 0x02000000:a - 0x02000000 + n]
        return iw[a - 0x03000000:a - 0x03000000 + n]
    return get


def main(tree):
    tree = Path(tree).resolve()
    old_tree, wt = tree.parent / "native_exp", tree.parent / "wide_test"
    new_exe, old_exe = tree / "build_native/medabots.exe", old_tree / "build_native/medabots.exe"
    fn, fo = flags(tree), flags(old_tree)
    n_new, n_old = int(fn["NUM_MEDABOTS"]), int(fo["NUM_MEDABOTS"])
    if fo.get("EXP_BIG_SAVE") == "1":
        return "native_exp is not an 8 KB build"
    tmp = Path(tempfile.mkdtemp(prefix="mb_save_"))
    try:
        # (a) the converter
        src = tmp / "a.sav"
        shutil.copy(wt / "t.sav", src)
        ref = tmp / "ref.sav"
        ids = old_tree / "bot_ids.json"
        r = subprocess.run([sys.executable, str(MEDABOTS / "tools/save_convert.py"), str(src), "--from", str(ids), "--to",
                            str(ids), "--big-save-to", "--out", str(ref)], capture_output=True, text=True)
        if r.returncode:
            return "save_convert.py failed: " + r.stderr.strip()[-200:]
        mine = tmp / "mine.sav"
        subprocess.run([str(new_exe), "--hidden", "--mute", "--frames", "1", "--save-convert", str(src), str(mine)],
                       cwd=new_exe.parent, timeout=120, capture_output=True)
        if not mine.exists():
            return "--save-convert wrote nothing"
        a, b = ref.read_bytes(), mine.read_bytes()
        if a != b:
            diff = next(i for i in range(min(len(a), len(b))) if a[i] != b[i]) if len(a) == len(b) else -1
            return f"--save-convert differs from save_convert.py (sizes {len(b)} / {len(a)}, first diff {diff:#x})"
        # (b) the same save in both builds
        so, sn = tmp / "old.sav", tmp / "new.sav"
        shutil.copy(wt / "t.sav", so)
        shutil.copy(wt / "t.sav", sn)
        do, dn = tmp / "old.dmp", tmp / "new.dmp"
        if run(old_exe, so, do, wt / "kboot.txt") or run(new_exe, sn, dn, wt / "kboot.txt", ("--image-dump", str(tmp / "new.img"))):
            return "a build exited with an error"
        if sn.stat().st_size != 0x10000 + 0x9000:  # the Flash, then the Medal slots 30 on (PORT_SAVE_MEDALS_SIZE)
            return f"new build's save is {sn.stat().st_size} bytes, expected 102400"
        if not Path(str(sn) + ".8k").exists() or Path(str(sn) + ".8k").read_bytes() != (wt / "t.sav").read_bytes():
            return "the 8 KB original was not kept as .8k"
        go, gn = ram(do), ram(dn)
        so_, sn_ = symbols(old_tree), symbols(tree)

        def same(sym, n, what):
            x = go(so_[sym], n)
            # the new build's Medal list is the PC's (platform/pc/port_medals_wide.c): its --image-dump .medals
            y = (tmp / "new.img.medals").read_bytes()[4:4 + n] if sym == "gMedals" else gn(sn_[sym], n)
            if x != y:
                k = next(i for i in range(n) if x[i] != y[i])
                return f"{what} differs at +{k:#x}"
            return None
        for sym, n, what in (("gPlayerRecord", 0x18, "money / name / counts"), ("gMedals", 0x780, "Medals"),
                             ("gFieldWork", 0xCC0, "field state")):
            e = same(sym, n, what)
            if e:
                return e
        # team: 9 x 16 B, part ids at +4 (u16); bare Tinpet = N / N+1 of each build
        to, tn = go(so_["gTeamSlots"], 9 * 16), gn(sn_["gTeamSlots"], 9 * 16)
        for s in range(9):
            x, y = bytearray(to[16 * s:16 * s + 16]), bytearray(tn[16 * s:16 * s + 16])
            if y[2:4] == b"\xff\xff":  # the PC's "no Medal" (MEDAL_NONE, 2 bytes): the game's 30
                y[2] = 30
            y[3] = x[3]  # the game's padding byte is the PC's medalHi (0 after the load)
            for p in range(4):
                v = int.from_bytes(x[4 + 2 * p:6 + 2 * p], "little")
                if v in (n_old, n_old + 1):
                    x[4 + 2 * p:6 + 2 * p] = (v - n_old + n_new).to_bytes(2, "little")
            if x != y:
                return f"team slot {s} differs"
        # inventory, id by id
        st_o, st_n = ((n_old + 3) & ~3) * 2, ((n_new + 3) & ~3) * 2
        io, inn = go(so_["gMedapartInventory"], 4 * st_o), gn(sn_["gMedapartInventory"], 4 * st_n)
        for t in range(4):
            if io[t * st_o:t * st_o + st_o] != inn[t * st_n:t * st_n + st_o]:
                return f"inventory kind {t} differs"
            if any(inn[t * st_n + st_o:t * st_n + st_n]):
                return f"inventory kind {t}: reserved ids not empty"
        if not any(io):
            return "inventory empty: the save did not load"
        print(f"old {n_old} bots / 8 KB, new {n_new} bots / 64 KB: same player, Medals, team, inventory, field")
        return None
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    err = main(sys.argv[1])
    print("FAIL: " + err if err else "PASS")
    sys.exit(1 if err else 0)
