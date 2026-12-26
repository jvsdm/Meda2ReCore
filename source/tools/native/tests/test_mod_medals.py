"""Medals in mods: medals/NNN.json over the game's Medal NNN, only in the mod's rulesets.

Usage: py -3.12 tools/native/tests/test_mod_medals.py <tree>
A mod with a ruleset whose start gives Medal 6 (Snake) and medals/006.json: name "Viper", Attribute 20, Aim 3,
compatibility 9, forms [5, null, null, null], 8 skill steps and Medaforces 50, 51, 0. --playtest in the mod's ruleset,
--image-dump and a RAM dump: gMedalRecords[6], gMedalMedaforceIds[18-20] and gMedalNames[6] (a name of the mod's
region) are the file's; the Medal the start gave has its Attribute, Aim, compatibility and the name "Viper". In 2core
the image keeps the game's bytes. --mod-check says "medals: 1"; a broken file names itself and stops the mod.
Pictures: medals/006_1.png (64x64, 4 colours) and 006_icon.png (16x16 in the game icons' colours): gMedalSpriteGfx[6][1]
points into the mods' region at a "Le" block that unpacks to the PNG's tiles, gMedalIconTiles[6] are the icon's tiles;
2core points back at the game's. An icon in colours of its own is taken (drawn in them); one of more than 15 colours,
a wrong size, a bad name and a form with no picture (Penguin, forms [30, 60, null, null]) are refused.
New Medals: medals/031.json ("like": 1, Kabuto) is given by the start: its record is Kabuto's with its own id, its
Medaforces and pictures Kabuto's, its name the file's; a new Medal without "names", with "like" on a game Medal, or
past 593 is refused."""
import json
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import test_save_convert as T  # noqa: E402  (symbols, ram)
sys.path.insert(0, str(Path(__file__).resolve().parents[4] / "Medabots/tools"))
from codecs_gba import malias_decompress  # noqa: E402
from PIL import Image  # noqa: E402

FRAMES = 900
SKILLS = [1, 2, 3, 4, 5, 6, 7, 8]
VIPER = bytes([0x16, 0x23, 0x2A, 0x1F, 0x2C, 0xFE])  # "Viper" in the game's codes (--text-encode)


def play(exe, tmp, mods, ruleset, tag):
    slots = tmp / f"slots_{tag}"
    slots.mkdir()
    dump, image = tmp / f"{tag}.dmp", tmp / f"{tag}.img"
    r = subprocess.run([str(exe), "--hidden", "--mute", "--slots", str(slots) + "/", "--mods", str(mods),
                        "--playtest", f"{ruleset}@2,3,3", "--frames", str(FRAMES), "--dump", str(dump),
                        "--image-dump", str(image)], cwd=exe.parent, capture_output=True, text=True, timeout=600)
    if r.returncode or not dump.exists() or not image.exists():
        raise RuntimeError(f"run {tag}: exit {r.returncode}\n{r.stderr[-500:]}")
    return medals(Path(str(image) + ".medals")), image.read_bytes() + \
        bytes(0x09800000 - 0x08000000 - image.stat().st_size) + \
        Path(str(image) + ".mods").read_bytes()  # the image, then the mods' region at its address


def medals(path):
    """--image-dump's <file>.medals (platform/pc/port_medals_wide.c port_medals_wide_dump): the PC's Medal tables"""
    b = path.read_bytes()
    n = struct.unpack_from("<I", b)[0]
    out, at = {"n": n}, 4
    for key, size in (("medals", 0x40), ("records", 16), ("medaforce", 3), ("gfx", 20), ("icons", 0x80),
                      ("names", 16)):
        out[key] = b[at:at + n * size]
        at += n * size
    out["gfx"] = struct.unpack(f"<{n * 5}I", out["gfx"])
    return out


def indexed(path, size, idx, colours):
    """An indexed PNG: idx(x, y) -> colour index; colours: [(r, g, b)] for 0, 1, ..."""
    im = Image.new("P", (size, size))
    im.putpalette([v for c in colours for v in c] + [0] * (768 - 3 * len(colours)))
    im.putdata([idx(x, y) for y in range(size) for x in range(size)])
    im.save(path)


def tiles(idx, size):
    """4bpp tiles, row-major, of idx(x, y)"""
    out = bytearray()
    for t in range((size // 8) ** 2):
        ox, oy = (t % (size // 8)) * 8, (t // (size // 8)) * 8
        for y in range(8):
            for x in range(0, 8, 2):
                out.append(idx(ox + x, oy + y) | idx(ox + x + 1, oy + y) << 4)
    return bytes(out)


def rgb(c):
    return ((c & 31) << 3, (c >> 5 & 31) << 3, (c >> 10 & 31) << 3)


def check(exe, mod_dir):
    r = subprocess.run([str(exe), "--mod-check", str(mod_dir)], cwd=exe.parent, capture_output=True, text=True,
                       timeout=120)
    return [l.strip() for l in r.stdout.splitlines() if l.startswith(("ok", "error", "medals"))]


def evolve(exe, tmp):
    """"evolve" through --medal-level-up (the list's first Medal levels up as after a won Robattle, to level 2)"""
    mods = tmp / "evo_mods"
    mod = mods / "ev_mod"
    (mod / "medals").mkdir(parents=True)
    (mod / "medals/031.json").write_text(json.dumps({"names": {"en-US": "Caucasus"}, "like": 1}), encoding="utf-8")
    (mod / "medals/032.json").write_text(json.dumps({"names": {"en-US": "Atlas"}, "like": 2}), encoding="utf-8")
    rules = [{"to": 31, "level": 2, "skill": 0, "min": 100}, {"to": 32, "level": 2}]
    runs = ((rules, [], "Medal 6 -> 32, level 2, form 0, team Medal 32"),  # rule 1's skill short of 100: rule 2
            (rules[1:2] + rules[0:1], [], "Medal 6 -> 32"),  # both could hold: the first in the list
            (rules, [32], "Medal 6 -> 6, level 2, form 0, team Medal 6"),  # 32 owned: no rule holds
            ([{"to": 31, "level": 3}], [], "Medal 6 -> 6, level 2"))  # below the rule's level
    for n, (evo, medals, want) in enumerate(runs):
        (mod / "medals/006.json").write_text(json.dumps({"evolve": evo}), encoding="utf-8")
        start = {"map": {"area": 2, "x": 3, "y": 3}, "player_name": "Tester",
                 "team": [{"bot": "metabee", "medal": 6}], **({"medals": medals} if medals else {})}
        (mod / "manifest.json").write_text(json.dumps({
            "id": "ev_mod", "name": "Evolve", "version": "1.0", "api": 1,
            "rulesets": [{"key": "ev", "base": "none", "name": {"en-US": "EV"}, "description": {"en-US": "Evolve"},
                          "start": start}]}), encoding="utf-8")
        slots = tmp / f"evo_slots_{n}"
        slots.mkdir()
        r = subprocess.run([str(exe), "--hidden", "--mute", "--slots", str(slots) + "/", "--mods", str(mods),
                            "--playtest", "mod:ev_mod:ev@2,3,3", "--medal-level-up", "700", "--frames", "760"],
                           cwd=exe.parent, capture_output=True, text=True, timeout=600)
        said = [l for l in r.stderr.splitlines() if "medal level-up" in l]
        if r.returncode or not said or want not in said[0]:
            return f"evolve {evo} owning {medals}: exit {r.returncode} {said} (want {want})"
    return None


def main(tree):
    tree = Path(tree).resolve()
    exe = tree / "build_native/medabots.exe"
    sym = T.symbols(tree)
    names_at = sym["gMedalNames"] - 0x08000000  # the other Medal tables are the PC's (the .medals dump)
    tmp = Path(tempfile.mkdtemp(prefix="mb_medals_"))
    try:
        mods = tmp / "mods"
        mod = mods / "md_mod"
        (mod / "medals").mkdir(parents=True)
        (mod / "manifest.json").write_text(json.dumps({
            "id": "md_mod", "name": "Medals", "version": "1.0", "api": 1,
            "rulesets": [{"key": "md", "base": "none", "name": {"en-US": "MD"}, "description": {"en-US": "Medals"},
                          "start": {"map": {"area": 2, "x": 3, "y": 3}, "player_name": "Tester", "medals": [6, 31]}}]}),
            encoding="utf-8")
        (mod / "medals/006.json").write_text(json.dumps({
            "names": {"en-US": "Viper", "pt-BR": "Vibora"}, "attribute": 20, "aim": 3, "compatibility": 9,
            "forms": [5, None, None, None], "skills": SKILLS, "medaforce": [50, 51, 0]}), encoding="utf-8")
        (mod / "medals/031.json").write_text(json.dumps({"names": {"en-US": "Caucasus"}, "like": 1}), encoding="utf-8")
        art = lambda x, y: (x // 8 + y // 8 * 3 + x % 3) % 4  # noqa: E731
        indexed(mod / "medals/006_1.png", 64, art, [(0, 0, 0), (248, 0, 0), (0, 248, 0), (0, 0, 248)])
        rom = (tree / "baserom.gba").read_bytes()  # the USA ROM the build is made of; the icons' bank 6 where
        s = (tree / "data/data_08480000.s").read_text()  # gMedalsListBgPalette's .incbin takes it from
        pal_rom = int(s.split("gMedalsListBgPalette:")[1].split("\n")[1].split(",")[1], 16)
        game = struct.unpack_from("<16H", rom, pal_rom + 32 * 6)
        picks = [k for k in range(1, 16) if game[k] & 0x7FFF not in [game[j] & 0x7FFF for j in range(1, k)]][:3]
        icon = lambda x, y: (x + y) % 4  # noqa: E731
        indexed(mod / "medals/006_icon.png", 16, icon, [(0, 0, 0)] + [rgb(game[k]) for k in picks])
        want_icon = tiles(lambda x, y: ([0] + picks)[icon(x, y)], 16)
        said = check(exe, mod)
        if not said or not said[0].startswith("ok") or "medals: 2" not in said:
            return f"--mod-check: {said}"

        med, img = play(exe, tmp, mods, "mod:md_mod:md", "mod")
        rec = med["records"][16 * 6:16 * 7]
        if list(rec[:8]) != [6, 20, 3, 5, 0xFF, 0xFF, 0xFF, 9] or list(rec[8:]) != SKILLS:
            return f"Medal 6's record: {rec.hex(' ')}"
        if list(med["medaforce"][18:21]) != [50, 51, 0]:
            return f"Medal 6's Medaforces: {list(med['medaforce'][18:21])}"
        slot = struct.unpack_from("<I", img, names_at + 4 * 6)[0]
        if not 0x09800000 <= slot < 0x09C00000:
            return f"Medal 6's name is at {slot:#x}, not the mods' region"
        game_slot = struct.unpack_from("<I", img, names_at + 4 * 7)[0]
        for i in range(med["n"]):  # the Medal list: the one the start gave (graphicId 6)
            m = med["medals"][0x40 * i:0x40 * i + 0x40]
            if m[0] & 0x80 and m[1] == 6:
                break
        else:
            return "the start's Medal 6 is not in the Medal list"
        name = bytes(m[10:24])
        if (m[4], m[6], m[7]) != (20, 3, 9) or name[:6] != VIPER:
            return f"the Medal given: Attribute {m[4]}, Aim {m[6]}, compatibility {m[7]}, name {name.hex(' ')}"

        new = med["records"][16 * 31:16 * 32]
        if new[0] != 31 or new[1:] != med["records"][16 * 1 + 1:16 * 2]:
            return f"new Medal 31's record: {new.hex(' ')} (Kabuto's: {med['records'][16:32].hex(' ')})"
        if med["medaforce"][93:96] != med["medaforce"][3:6] or med["gfx"][31 * 5:31 * 5 + 5] != med["gfx"][5:10]:
            return "new Medal 31 has not Kabuto's Medaforces and pictures"
        if med["names"][16 * 31] == 0xFE or not any(m[0] & 0x80 and m[1] == 31 for m in
                                                     (med["medals"][64 * i:64 * i + 64] for i in range(med["n"]))):
            return "new Medal 31: no name, or not given"
        gfx = med["gfx"][6 * 5 + 1]
        if not 0x09800000 <= gfx < 0x09C00000:
            return f"gMedalSpriteGfx[6][1] is {gfx:#x}, not the mods' region"
        if len(img) < gfx - 0x08000000 + 0x900:
            return f"the image dump ({len(img):#x} bytes) does not reach {gfx:#x}"
        got = bytes(malias_decompress(img, gfx - 0x08000000)[0])
        if got != tiles(art, 64):
            return f"006_1.png unpacks to other tiles ({len(got)} bytes)"
        if med["icons"][0x80 * 6:0x80 * 7] != want_icon:
            return f"Medal 6's icon: {med['icons'][0x80 * 6:0x80 * 6 + 16].hex(' ')}"

        med2, img2 = play(exe, tmp, mods, "2core", "core")
        if med2["gfx"][6 * 5 + 1] >= 0x09800000:
            return "2core keeps the mod's picture of Medal 6"
        if med2["icons"][0x80 * 6:0x80 * 7] == want_icon:
            return "2core keeps the mod's icon of Medal 6"
        rec2 = med2["records"][16 * 6:16 * 7]
        if rec2 == rec or list(med2["medaforce"][18:21]) == [50, 51, 0]:
            return f"2core has the mod's Medal 6: {rec2.hex(' ')}"
        if struct.unpack_from("<I", img2, names_at + 4 * 6)[0] >= 0x09800000 and game_slot < 0x09800000:
            return "2core keeps the mod's name of Medal 6"

        for name, body, want in (("030.json", {}, "medals/030.json: a new Medal needs \"names\""),
                                 ("030.json", {"names": {"en-US": "Ant"}}, "needs \"like\" (a game Medal) or all"),
                                 ("006.json", {"like": 1}, "\"like\" is for a new Medal (030 on)"),
                                 ("594.json", {}, "medals/594.json: the name is a Medal, 000 to 593"),
                                 ("006.json", {"attribute": 27}, "medals/006.json: \"attribute\" is 0-26"),
                                 ("006.json", {"names": {"en-US": "Rattlesnake"}}, "names.en-US: 1 to 9 characters"),
                                 ("006.json", {"medaforce": [1, 2]}, "\"medaforce\" is 3 Medaforces 0-51"),
                                 ("006.json", {"forms": [0, 1, 2, 3]}, "\"forms\" is 4 levels 1-100"),
                                 # forms the game would skip: out of order, the same level twice, a level after a null
                                 ("006.json", {"forms": [60, 30, None, None]}, "each above the one before"),
                                 ("006.json", {"forms": [30, 30, None, None]}, "each above the one before"),
                                 ("006.json", {"forms": [30, None, 60, None]}, "each above the one before"),
                                 ("006.json", {"attribute": 3.7}, "medals/006.json: \"attribute\" is 0-26"),
                                 ("006.json", {"skills": [6, 0, 6, 0, 0, 0, 6.5, 0]}, "\"skills\" is 8 numbers 0-100"),
                                 ("006.json", {"atribute": 5}, "medals/006.json: \"atribute\" is not a Medal key"),
                                 ("006.json", {"evolve": []}, "\"evolve\" is a list of 1 to 4 rules"),
                                 ("006.json", {"evolve": [{"to": 6, "level": 5}]}, "evolve 1: \"to\" is another Medal"),
                                 ("006.json", {"evolve": [{"to": 7, "level": 0}]}, "evolve 1: \"level\" is 1-100"),
                                 ("006.json", {"evolve": [{"to": 7, "level": 5, "skill": 8, "min": 3}]},
                                  "evolve 1: \"skill\" is a skill type, 0-7"),
                                 ("006.json", {"evolve": [{"to": 7, "level": 5}, {"to": 8, "level": 5, "skill": 2}]},
                                  "evolve 2: \"skill\" and \"min\" (0-100) go together"),
                                 ("006.json", {"evolve": [{"to": 7, "lvl": 5}]}, "\"lvl\" is not a rule key"),
                                 ("006.json", {"evolve": [{"to": 40, "level": 5}]},
                                  "medals/006: evolve 1 goes to Medal 040, which the mod does not have")):
            keep = (mod / "medals/006.json").read_text()
            (mod / "medals" / name).write_text(json.dumps(body), encoding="utf-8")
            said = check(exe, mod)
            if name != "006.json":
                (mod / "medals" / name).unlink()
            else:
                (mod / "medals/006.json").write_text(keep, encoding="utf-8")
            if not said or want not in said[0]:
                return f"{name} {body}: {said}"
        pics = mod / "medals"
        keep = (pics / "006_icon.png").read_bytes()
        indexed(pics / "006_icon.png", 16, icon, [(0, 0, 0), (255, 0, 255), (128, 128, 128), (40, 40, 40)])
        said = check(exe, mod)
        (pics / "006_icon.png").write_bytes(keep)
        if not said or not said[0].startswith("ok"):
            return f"an icon in colours of its own: {said}"

        def many(p):  # 16 opaque colours: one too many
            from PIL import Image
            im = Image.new("RGBA", (16, 16), (0, 0, 0, 0))
            for k in range(16):
                im.putpixel((k, 0), (k * 16, 255 - k * 16, 128, 255))
            im.save(p)
        bad = [("006_icon.png", many, "more than 15 opaque colours"),
               ("006_2.png", lambda p: indexed(p, 32, art, [(0, 0, 0)] * 4), "must be 64x64, is 32x32"),
               ("06_1.png", lambda p: indexed(p, 64, art, [(0, 0, 0)] * 4), "a picture is NNN_F.png"),
               ("014.json", lambda p: p.write_text(json.dumps({"forms": [30, 60, None, None]})),
                "medals/014: form 2 (level 60) has no picture")]
        for name, make, want in bad:
            keep = (pics / name).read_bytes() if (pics / name).exists() else None
            make(pics / name)
            said = check(exe, mod)
            if keep is None:
                (pics / name).unlink()
            else:
                (pics / name).write_bytes(keep)
            if not said or want not in said[0]:
                return f"{name}: {said}"
        bad = evolve(exe, tmp)
        if bad:
            return bad
        print("Medal 6 of the mod: record, Medaforces and name in the mod's ruleset, the Medal given has them; "
              "2core keeps the game's; broken files stop the mod; \"evolve\" picks its first rule that holds, "
              "skips a Medal owned, and the team wears the new one")
        return None
    except RuntimeError as e:
        return str(e)
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    err = main(sys.argv[1])
    if err:
        print("FAIL:", err)
        sys.exit(1)
    print("ok")
    print("PASS")
