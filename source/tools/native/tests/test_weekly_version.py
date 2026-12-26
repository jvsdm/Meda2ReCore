"""The Medabots Weekly lecture builds the version's Medabot: Metabee (0x2B) in a KABUTO slot, Rokusho (0x2A) else.

Usage: py -3.12 tools/native/tests/test_weekly_version.py <tree>   (a tree built with --version-rulesets;
wide_test/t.sav and kboot.txt next to it, as test_mod_world.py).
A slot (slot01.ini) of each ruleset continues to the field (kboot.txt, then A through the slot list), goes to Ikki's
room (area 17), and runs the TV's script 154 with its counter back at 0 (--event-counter), A pressed every 40 frames.
The Metabee EU ROM's lecture (weekly_show_lecture, weekly_lecture_show_medabot / start_pose / run_pose) differs from
the Rokusho's in the parts that drop in (frames 0x504-0x507, 0x50D for 0x500-0x503, 0x50C), the Medabot (0x2B), its
pose (0x2C for 0x2D), the pose's sounds and the parts' colours (OBJ palettes 12-15 from gWeeklyObjPalettes[0x40]
for [0]; checked in a --dump at frame PARTS[-1]: palette RAM 0x380-0x3FF). The parts dropping in (frames PARTS) and the finished Medabot (frames
FINISHED; the picture's left part) are the same in 2core and kuwagata and others in kabuto; the lecture's empty frame
(START, before any part) is the same in all three."""
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from test_mod_palette import bmp_pixels  # noqa: E402
import test_save_convert as T  # noqa: E402  (symbols)

START = 5500             # the lecture's empty frame on its stage
PARTS = (5875, 6250)     # the parts dropping in (head; head, arms and legs)
FINISHED = (6625, 6750)  # the finished Medabot (its pose, after the flash)
BOT = (0, 8, 120, 110)   # x0, y0, x1, y1: the Medabot's part of the 240x160 picture


def keys(tree):
    out = []
    for line in (tree.parent / "wide_test/kboot.txt").read_text().split("\n"):
        w = line.split()
        if len(w) == 2 and w[0].isdigit():  # (the file may end in a line that is not keys)
            out.append((int(w[0]), int(w[1], 16)))

    def pulse(a, b):
        return [(f, 1 if (f // 20) % 2 == 0 else 0) for f in range(a, b, 20)] + [(b, 0)]
    return out + pulse(3000, 3600) + pulse(4000, 7000)


def run(exe, tmp, rs, k):
    d = tmp / f"slots_{rs}"
    d.mkdir()
    shutil.copy(exe.parents[2] / "wide_test/t.sav", d / "slot01.sav")
    (d / "slot01.ini").write_text(f"ruleset = {rs}\n")
    kf, shots = tmp / "k.txt", tmp / f"shots_{rs}"
    kf.write_text("".join(f"{a} {b:x}\n" for a, b in k))
    shots.mkdir()
    (tmp / "no_mods").mkdir(exist_ok=True)
    r = subprocess.run([str(exe), "--hidden", "--mute", "--slots", str(d) + "/", "--mods", str(tmp / "no_mods"),
                        "--keys", str(kf), "--frames", str(FINISHED[-1] + 1), "--goto", "17,3,2@3700",
                        "--run-script", "154@3900", "--event-counter", "154=0", "--shot-every", "125",
                        str(shots / "s")], cwd=exe.parent, capture_output=True, text=True, timeout=900)
    if r.returncode:
        raise RuntimeError(f"{rs}: exit {r.returncode}\n{r.stderr[-400:]}")

    def region(frame):
        f = shots / f"s_{frame:05d}.bmp"
        if not f.exists():
            raise RuntimeError(f"{rs}: no picture of frame {frame}")
        _, _, px = bmp_pixels(f)
        return [px(x, y) for y in range(BOT[1], BOT[3]) for x in range(BOT[0], BOT[2])]
    got = {fr: region(fr) for fr in (START,) + PARTS + FINISHED}
    # the palettes while the parts drop in: a run that stops there (--dump: io 0x400, then palette RAM 0x400)
    dump = tmp / f"{rs}.dmp"
    r = subprocess.run([str(exe), "--hidden", "--mute", "--slots", str(d) + "/", "--mods", str(tmp / "no_mods"),
                        "--keys", str(kf), "--frames", str(PARTS[-1] + 1), "--goto", "17,3,2@3700",
                        "--run-script", "154@3900", "--event-counter", "154=0", "--dump", str(dump)],
                       cwd=exe.parent, capture_output=True, text=True, timeout=900)
    if r.returncode or not dump.exists():
        raise RuntimeError(f"{rs}: exit {r.returncode}, no dump\n{r.stderr[-400:]}")
    b = dump.read_bytes()
    body = b[b.index(b"\n", 8) + 1:]
    got["obj12"] = body[0x400 + 0x380:0x400 + 0x400]
    return got


def main(tree):
    tree = Path(tree).resolve()
    exe = tree / "build_native/medabots.exe"
    tmp = Path(tempfile.mkdtemp(prefix="mb_weekly_"))
    try:
        k = keys(tree)
        got = {rs: run(exe, tmp, rs, k) for rs in ("2core", "kuwagata", "kabuto")}
        for rs in ("kuwagata", "kabuto"):
            if got[rs][START] != got["2core"][START]:
                return f"{rs}: the lecture's empty frame (frame {START}) is not 2core's: the scene is out of step"
        for fr in PARTS + FINISHED:
            what = "the parts dropping in" if fr in PARTS else "the finished Medabot"
            if got["kuwagata"][fr] != got["2core"][fr]:
                return f"kuwagata: {what} (frame {fr}) are not 2core's Rokusho"
            if got["kabuto"][fr] == got["2core"][fr]:
                return f"kabuto: {what} (frame {fr}) are 2core's Rokusho, not Metabee"
        rom = (tree / "medabots_rokusho.gba").read_bytes()
        pal = T.symbols(tree)["gWeeklyObjPalettes"] - 0x08000000
        def far(a, b):  # the colours' distance, component by component (the scene's light dims them a little)
            ca, cb = struct.unpack("<64H", a), struct.unpack("<64H", b)
            return sum(abs((x >> s & 31) - (y >> s & 31)) for x, y in zip(ca, cb) for s in (0, 5, 10))
        for rs in ("2core", "kuwagata", "kabuto"):
            near = min(range(0, 0x100, 0x10), key=lambda k: far(got[rs]["obj12"], rom[pal + 2 * k:pal + 2 * k + 0x80]))
            want = 0x40 if rs == "kabuto" else 0
            if near != want:
                return (f"{rs}: OBJ palettes 12-15 while the parts drop in are gWeeklyObjPalettes[{near:#x}], "
                        f"not [{want:#x}]")
        print("the lecture drops in and builds Rokusho in 2core and kuwagata, Metabee in kabuto")
        return None
    except RuntimeError as e:
        return str(e)
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    err = main(sys.argv[1])
    print("FAIL: " + err if err else "PASS")
    sys.exit(1 if err else 0)
