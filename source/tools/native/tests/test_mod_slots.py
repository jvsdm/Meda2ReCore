"""Mods, Task 6: mod bots in the reserved slots, the slot map in the save, names per language.

Usage: py -3.12 tools/native/tests/test_mod_slots.py <tree>   (a tree built with --mod-slots; wide_test/t.sav)
With ok_basic (1 bot) and ok_two (2 bots: alpha without es names, beta):
(a) --mods-dump lists 3 slots from NUM_GAME_MEDABOTS on;
(b) the mods' folders renamed so they are read in the other order: with the save's map, the same slots;
(c) without ok_two its slots stay in the map, not present, its parts (given with --give-part, then saved in game)
    hidden in RAM, and still there after a save without it; back, the parts are in the inventory;
(d) --lang pt-BR / es: the names of that language, es missing -> en-US."""
import shutil
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import test_save_convert as T  # noqa: E402

import subprocess  # noqa: E402

FIX = Path(__file__).resolve().parent / "mods"
BOOT = [(2100, 8), (2106, 0), (2500, 8), (2506, 0), (2600, 1), (2606, 0)]                     # Continue
SAVE = [(3700, 2), (3706, 0), (4100, 0x80), (4106, 0), (4130, 0x80), (4136, 0), (4160, 0x80), (4166, 0),
        (4200, 1), (4206, 0), (4500, 0x40), (4506, 0), (4530, 1), (4536, 0), (4900, 0x40), (4906, 0),
        (4930, 1), (4936, 0)]                                                                   # field menu, SAVE, Yes
SAVE_END = 5800


def mods_dir(tmp, name, folders):
    d = tmp / name
    d.mkdir()
    for folder, fixture in folders:
        shutil.copytree(FIX / fixture, d / folder)
    return d


def run(exe, tmp, tag, save, mods, frames, keys=(), extra=()):
    kf = tmp / f"{tag}.keys"
    kf.write_text("".join(f"{a} {b:x}\n" for a, b in keys) or "0 0\n")
    dump, md = tmp / f"{tag}.dmp", tmp / f"{tag}.mods"
    r = subprocess.run([str(exe), "--hidden", "--mute", "--save", str(save), "--ruleset", "custom", "--mods", str(mods), "--keys", str(kf),
                        "--frames", str(frames), "--dump", str(dump), "--mods-dump", str(md), *extra],
                       cwd=exe.parent, capture_output=True, text=True, timeout=600)
    if r.returncode or not md.exists():
        raise SystemExit(f"run {tag}: exit {r.returncode}, no --mods-dump")
    rows = {}
    for line in md.read_text(encoding="utf-8").splitlines():
        slot, mod, key, base, present, name = line.split(" ", 5)
        rows[int(slot)] = (mod, key, int(base), int(present), name)
    return rows, dump


def main(tree):
    tree = Path(tree).resolve()
    f = T.flags(tree)
    game = int(f["NUM_GAME_MEDABOTS"])
    n = int(f["NUM_MEDABOTS"])
    exe = tree / "build_native/medabots.exe"
    inv = T.symbols(tree)["gMedapartInventory"]
    stride = ((n + 3) & ~3) * 2
    tmp = Path(tempfile.mkdtemp(prefix="mb_slots_"))
    try:
        a = mods_dir(tmp, "A", [("a_basic", "ok_basic"), ("b_two", "ok_two")])
        b = mods_dir(tmp, "B", [("a_two", "ok_two"), ("b_basic", "ok_basic")])
        c = mods_dir(tmp, "C", [("a_basic", "ok_basic")])
        save = tmp / "s.sav"
        shutil.copy(tree.parent / "wide_test/t.sav", save)
        alpha = game + 1
        # (a) first run: map made, alpha's parts given, saved in game
        d1, _ = run(exe, tmp, "a", save, a, SAVE_END, BOOT + [(3500, 0)] + SAVE, ["--give-part", f"{alpha}@3500"])
        want = {game: ("ok_basic", "test_bot"), game + 1: ("ok_two", "alpha"), game + 2: ("ok_two", "beta")}
        if {s: r[:2] for s, r in d1.items()} != want:
            return f"(a) slots {d1}, expected {want}"
        if any(not r[3] for r in d1.values()):
            return "(a) a slot is not present"
        if save.stat().st_size != 0x10000 + 0x9000:
            return "(a) the game did not save"
        # (b) other folder order, same map
        d2, _ = run(exe, tmp, "b", save, b, 10)
        if {s: r[:2] for s, r in d2.items()} != want:
            return f"(b) with the folders in the other order the slots are {d2}"
        # (c) without ok_two: reserved, hidden, kept through a save
        d3, dump3 = run(exe, tmp, "c", save, c, SAVE_END, BOOT + SAVE)
        if {s: r[:2] for s, r in d3.items()} != want or d3[alpha][3] or d3[alpha + 1][3] or not d3[game][3]:
            return f"(c) without ok_two: {d3}"
        g = T.ram(dump3)
        if any(g(inv + k * stride + 2 * alpha, 1)[0] for k in range(4)):
            return "(c) alpha's parts are not hidden without ok_two"
        d4, dump4 = run(exe, tmp, "c2", save, a, 3000, BOOT)
        g = T.ram(dump4)
        got = [g(inv + k * stride + 2 * alpha, 1)[0] for k in range(4)]
        if got != [1, 1, 1, 1]:
            return f"(c) ok_two back: alpha's parts {got}, expected one of each"
        # (d) names per language
        for lang, names in (("pt-BR", {game: "TESTEBAT", alpha: "ALFA", alpha + 1: "BETA PT"}),
                            ("es", {game: "PRUEBABAT", alpha: "ALPHA", alpha + 1: "BETA ES"})):
            d5, _ = run(exe, tmp, "d" + lang, save, a, 10, (), ["--lang", lang])
            got = {s: r[4] for s, r in d5.items()}
            if got != names:
                return f"(d) {lang}: names {got}, expected {names}"
        print(f"slots {game}-{game + 2}: map kept, absent mod hidden and back, names in 3 languages")
        return None
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    err = main(sys.argv[1])
    print("FAIL: " + err if err else "PASS")
    sys.exit(1 if err else 0)
