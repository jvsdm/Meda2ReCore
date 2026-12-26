"""Mods, Task 8: a mod bot in a shop and in random encounters.

Usage: py -3.12 tools/native/tests/test_mod_world.py <tree>   (a tree built with --mod-slots --version-rulesets;
wide_test/t.sav and kboot.txt next to it: Continue to the field, area 0, story phase 9).
ok_basic's bot (slot NUM_GAME_MEDABOTS) has "shop": [0] and an encounter in area 0 from phase 0, level 7.
Mods play only in CUSTOM and in the mods' own rulesets: the game's six never have them.
(a) --shop 0, Buy, Head, in CUSTOM: the buy list (MENU_LIST_ADDR, 8 bytes an entry, the id first) has the game's 2
    parts of shop 0, then the mod bot; without the mod, or in EXPANDED with it, the third row is not it. The third row's icon is drawn with the mod's
    palette (#FF00FF pixels, none without the mod).
(b) --encounter with --mod-encounter-always (the mod's chance at 100%): the first opponent (gBattleWork + 4: parts,
    + 5 Medal level, + 11 the id's high byte) is the mod bot, at level 7; without the mod it is not.
(c) the same encounter in a CUSTOM NEW GAME+ (--slots, slot01.ini; the level is at least 7, the tier's floor may
    raise it); in slots played as EXPANDED and KABUTO the opponent is not the mod bot."""
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import test_save_convert as T  # noqa: E402  (symbols, ram, flags)
from test_mod_palette import bmp_pixels  # noqa: E402

FIX = Path(__file__).resolve().parent / "mods"
LIST = 0x02000000  # MENU_LIST_ADDR (0x02040000) is a mirror of it
SHOP_KEYS = [(4000, 1), (4006, 0), (4300, 1), (4306, 0), (4500, 0x40), (4506, 0), (4600, 1), (4606, 0)]
ENC_AT = 3700
ICON = (136, 100, 176, 132)  # x0, y0, x1, y1: the buy list's third row icon (240x160)


def boot_keys(tree):
    out = []
    for line in (tree.parent / "wide_test/kboot.txt").read_text().split("\n"):
        w = line.split()
        if len(w) == 2 and w[0].isdigit():  # (the file may end in a line that is not keys)
            out.append((int(w[0]), int(w[1], 16)))
    return out


def run(exe, tmp, tag, mods, keys, frames, extra, slots_ini=None):
    kf, dump = tmp / f"{tag}.keys", tmp / f"{tag}.dmp"
    kf.write_text("".join(f"{a} {b:x}\n" for a, b in keys))
    if slots_ini is None:
        save = tmp / f"{tag}.sav"
        shutil.copy(exe.parents[2] / "wide_test/t.sav", save)
        where = ["--save", str(save)]
    else:
        d = tmp / f"{tag}_slots"
        d.mkdir()
        shutil.copy(exe.parents[2] / "wide_test/t.sav", d / "slot01.sav")
        (d / "slot01.ini").write_text(slots_ini)
        where = ["--slots", str(d) + "/"]
    r = subprocess.run([str(exe), "--hidden", "--mute", *where, "--mods", str(mods), "--keys", str(kf), "--frames",
                        str(frames), "--dump", str(dump), *extra], cwd=exe.parent, capture_output=True, text=True,
                       timeout=600)
    if r.returncode or not dump.exists():
        raise RuntimeError(f"run {tag}: exit {r.returncode}, no dump\n{r.stderr[-400:]}")
    return T.ram(dump)


def main(tree):
    tree = Path(tree).resolve()
    first = int(T.flags(tree)["NUM_GAME_MEDABOTS"])
    exe = tree / "build_native/medabots.exe"
    bw = T.symbols(tree)["gBattleWork"]
    tmp = Path(tempfile.mkdtemp(prefix="mb_world_"))
    try:
        mods, empty = tmp / "mods", tmp / "empty"
        shutil.copytree(FIX / "ok_basic", mods / "ok_basic")
        empty.mkdir()
        boot = boot_keys(tree)
        # (a) the shop
        for tag, md, rs in (("shop", mods, "custom"), ("shop0", empty, "custom"), ("shopx", mods, "expanded")):
            r = run(exe, tmp, tag, md, boot + SHOP_KEYS, 4800, ["--ruleset", rs, "--shop", "0@3700", "--shot",
                                                                str(tmp / f"{tag}.bmp")])
            w, h, px = bmp_pixels(tmp / f"{tag}.bmp")
            pink = sum(1 for y in range(ICON[1], ICON[3]) for x in range(ICON[0], ICON[2])
                       if (lambda c: c[0] >= 240 and c[1] <= 8 and c[2] >= 240)(px(x, y)))
            if (tag == "shop") != (pink > 0):
                return f"{tag}: {pink} #FF00FF pixels in the third row's icon"
            ids = [struct.unpack_from("<H", r(LIST + 8 * k, 2))[0] for k in range(4)]
            if tag == "shop" and ids[2] != first:
                return f"shop 0's buy list is {ids[:4]}: the mod bot ({first}) is not the third row"
            if tag != "shop" and ids[2] == first:
                return f"{tag}: the shop list has the mod's slot (no mod, or EXPANDED)"
        # (b), (c) the encounter
        cases = [("enc", None), ("ngplus", "ruleset = custom\nngplus = 1\n")]
        none = [("enc0", None), ("expanded", "ruleset = expanded\n"), ("kabuto", "ruleset = kabuto\n")]
        for tag, ini in cases + none:
            r = run(exe, tmp, tag, empty if tag == "enc0" else mods, boot, ENC_AT + 400,
                    (["--ruleset", "custom"] if ini is None else []) +
                    ["--encounter", str(ENC_AT), "--mod-encounter-always"], ini)
            rec = r(bw + 4, 12)
            bot = rec[0] | rec[11] << 8
            if (tag, ini) in none:
                if bot == first:
                    return f"{tag}: the opponent is the mod's slot (no mod, or a ruleset of the game)"
                continue
            if list(rec[:4]) != [first & 0xFF] * 4 or rec[11] != first >> 8:
                return f"{tag}: the first opponent is parts {list(rec[:4])} (high byte {rec[11]}), not bot {first}"
            if (rec[5] != 7) if tag != "ngplus" else (rec[5] < 7):
                return f"{tag}: the mod bot's level is {rec[5]}, not 7"
        print(f"shop 0 row 3 and the encounter (CUSTOM, CUSTOM NEW GAME+) are bot {first}; not in EXPANDED, KABUTO")
        return None
    except RuntimeError as e:
        return str(e)
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    err = main(sys.argv[1])
    print("FAIL: " + err if err else "PASS")
    sys.exit(1 if err else 0)
