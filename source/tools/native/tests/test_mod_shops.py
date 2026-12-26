"""Mods: shops/NN.json gives a shop's stock (docs/MODS.md, "Shops").

Usage: py -3.12 tools/native/tests/test_mod_shops.py <tree>   (the tree test_mod_world uses: wide_test/t.sav and
kboot.txt next to it). Shop files play only in the mod's rulesets, as its battles.
A mod with a ruleset, a bot (starfinch) and shops/00.json (6 rows: game bots 1-4, starfinch at 1234, bot 5) and shops/01.json
("game_stock": true, one row: bot 7 at 50).
(a) --playtest in the mod's ruleset, --shop 0, Buy, Head: the buy list (MENU_LIST_ADDR, 8 bytes an entry: id, ...; the price at + 4) is the
    file's 6 rows, starfinch at 1234 (the list scrolls). In 2core it is the game's.
(b) --shop 1: the game's rows first, then bot 7 at 50.
(c) --mod-check: a bad name, a price of 0, an unknown bot, game_stock on shop 20 and keeper 15 are errors; the mod
    is ok and says "shops: 3".
(d) shops/20.json, a new shop (keeper 3): --shop 20 sells bot 9 and starfinch."""
import json
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import test_save_convert as T  # noqa: E402
from test_mod_world import LIST, SHOP_KEYS  # noqa: E402

ROWS0 = [1, 2, 3, 4, {"bot": "starfinch", "price": 1234}, 5]
AT = 800
KEYS = [(f - 3700 + AT, k) for f, k in SHOP_KEYS]


def ids_prices(r, n):
    return [struct.unpack_from("<H", r(LIST + 8 * k, 2))[0] for k in range(n)], \
           [struct.unpack_from("<I", r(LIST + 8 * k + 4, 4))[0] for k in range(n)]


def check(exe, mod, files):
    shops = mod / "shops"
    shutil.rmtree(shops, ignore_errors=True)
    shops.mkdir()
    for name, body in files.items():
        (shops / name).write_text(json.dumps(body))
    r = subprocess.run([str(exe), "--mod-check", str(mod)], cwd=exe.parent, capture_output=True, text=True,
                       timeout=120)
    return r.stdout


def play(exe, tmp, mods, ruleset, tag, shop):
    slots, dump, kf = tmp / f"slots_{tag}", tmp / f"{tag}.dmp", tmp / f"{tag}.keys"
    slots.mkdir()
    kf.write_text("".join(f"{a} {b:x}\n" for a, b in KEYS))
    r = subprocess.run([str(exe), "--hidden", "--mute", "--slots", str(slots) + "/", "--mods", str(mods),
                        "--playtest", f"{ruleset}@2,3,3", "--shop", f"{shop}@{AT}", "--keys", str(kf),
                        "--frames", str(AT + 1100), "--dump", str(dump)], cwd=exe.parent, capture_output=True,
                       text=True, timeout=600)
    if r.returncode or not dump.exists():
        raise RuntimeError(f"run {tag}: exit {r.returncode}, no dump\n{r.stderr[-400:]}")
    return T.ram(dump), r.stderr


def main(tree):
    tree = Path(tree).resolve()
    exe = tree / "build_native/medabots.exe"
    tmp = Path(tempfile.mkdtemp(prefix="mb_shops_"))
    try:
        mods = tmp / "mods"
        mod = mods / "sh_mod"
        (mod / "bots").mkdir(parents=True)
        (mod / "manifest.json").write_text(json.dumps({
            "id": "sh_mod", "name": "Shops", "version": "1.0", "api": 1,
            "rulesets": [{"key": "sh", "base": "none", "name": {"en-US": "SH"}, "description": {"en-US": "Shops"},
                          "start": {"map": {"area": 2, "x": 3, "y": 3}, "player_name": "Tester",
                                    "team": [{"bot": 1, "medal": 1}]}}]}), encoding="utf-8")
        (mod / "bots/starfinch.json").write_text(json.dumps({
            "base": 1, "names": {"en-US": {"bot": "Starfinch", "head": "Star Head", "right_arm": "Star Arm",
                                           "left_arm": "Star Arm", "legs": "Star Legs"}}}), encoding="utf-8")
        # (c) first: the checks (the good files stay)
        for name, body in (("x3.json", {"stock": [1]}), ("00.json", {"stock": [{"bot": 1, "price": 0}]}),
                           ("03.json", {"stock": ["no_such_bot"]}), ("03.json", {"stock": []}),
                           ("20.json", {"stock": [1], "game_stock": True}), ("20.json", {"stock": [1], "keeper": 15})):
            out = check(exe, mod, {name: body})
            if not out.startswith("error:"):
                return f"--mod-check with shops/{name} {body}: {out.strip()!r}, not an error"
        out = check(exe, mod, {"00.json": {"stock": ROWS0},
                               "01.json": {"stock": [{"bot": 7, "price": 50}], "game_stock": True},
                               "20.json": {"stock": [9, "starfinch"], "keeper": 3}})
        if not out.startswith("ok") or "shops: 3" not in out:
            return f"--mod-check of the good mod: {out.strip()!r}"
        # (a) shop 0
        r, err = play(exe, tmp, mods, "mod:sh_mod:sh", "s0", 0)
        if "port: shops mod:sh_mod:sh: 3" not in err:
            return f"the mod's shops were not applied:\n{err[-400:]}"
        ids, prices = ids_prices(r, 6)
        star = ids[4]
        want = [1, 2, 3, 4, star, 5]
        if ids != want or star < 252:
            return f"shop 0's buy list is {ids}, not [1, 2, 3, 4, <starfinch>, 5]"
        if prices[4] != 1234:
            return f"starfinch's row costs {prices[4]}, not 1234"
        rx, _ = play(exe, tmp, mods, "2core", "s0x", 0)
        game0 = ids_prices(rx, 4)[0]
        if game0 == want[:4]:
            return "in 2core shop 0 has the mod's rows"
        # (b) shop 1: the game's rows, then the file's
        r1, _ = play(exe, tmp, mods, "mod:sh_mod:sh", "s1", 1)
        rg, _ = play(exe, tmp, mods, "2core", "s1x", 1)
        g = ids_prices(rg, 4)[0]
        c = ids_prices(r1, 5)[0]
        n = next((k for k in range(4) if c[k] != g[k]), 4)
        ids1, pr1 = ids_prices(r1, n + 1)
        if ids1[n] != 7 or pr1[n] != 50:
            return f"shop 1 row {n} (after the game's {g[:n]}) is bot {ids1[n]} at {pr1[n]}, not bot 7 at 50"
        # (d) a new shop: 20, with shop 3's shopkeeper
        r20, _ = play(exe, tmp, mods, "mod:sh_mod:sh", "s20", 20)
        if ids_prices(r20, 2)[0] != [9, star]:
            return f"new shop 20's buy list is {ids_prices(r20, 2)[0]}, not [9, {star}]"
        print(f"shop 20 (new) = [9, {star}]; shop 0 = {want} (starfinch 1234; 2core {game0}); shop 1 = the game's {n} rows + bot 7 at 50; "
              "the bad files are errors")
        return None
    except RuntimeError as e:
        return str(e)
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    err = main(sys.argv[1])
    print("FAIL: " + err if err else "PASS")
    sys.exit(1 if err else 0)
