"""Robattles in mods: battles/NNN.json over the game's battle NNN, only in the mod's rulesets.

Usage: py -3.12 tools/native/tests/test_mod_battles.py <tree>
A mod with a ruleset, a bot (bots/starfinch.json) and battles/005.json: two opponents, the mod's bot at level 42 and
game bot 7 with game bot 12's head and Medal 3, the message 9. --playtest in the mod's ruleset, --battle 5 and a RAM
dump: gBattleWork's first 0x28 bytes are the file's over the game's record (the mod bot in its slot, the fixed-parts
flag on, the AI rotation of the game's opponent kept). The same battle in 2core: the game's record. --mod-check says
"battles: 1"; a broken file names itself and stops the mod."""
import json
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import test_save_convert as T  # noqa: E402  (symbols, ram, flags)

BATTLE, AT, FRAMES = 5, 800, 1100
T_OPCODES = Path(__import__("os").environ.get("MEDABOTS_DIR", HERE.parents[3] / "Medabots")) / "data/events/_opcodes.json"


def play(exe, tmp, mods, ruleset, tag, battle=BATTLE, extra=(), frames=FRAMES):
    slots = tmp / f"slots_{tag}"
    slots.mkdir()
    dump = tmp / f"{tag}.dmp"
    r = subprocess.run([str(exe), "--hidden", "--mute", "--slots", str(slots) + "/", "--mods", str(mods),
                        "--playtest", f"{ruleset}@2,3,3", "--battle", f"{battle}@{AT}", "--frames", str(frames),
                        "--dump", str(dump), *extra], cwd=exe.parent, capture_output=True, text=True, timeout=600)
    return r, dump


def check(exe, mod_dir):
    r = subprocess.run([str(exe), "--mod-check", str(mod_dir)], cwd=exe.parent, capture_output=True, text=True,
                       timeout=120)
    return [l.strip() for l in r.stdout.splitlines() if l.startswith(("ok", "error", "battles"))]


def main(tree):
    tree = Path(tree).resolve()
    exe = tree / "build_native/medabots.exe"
    first_mod = int(T.flags(tree).get("NUM_GAME_MEDABOTS", T.flags(tree).get("NUM_MEDABOTS", "120")))
    tmp = Path(tempfile.mkdtemp(prefix="mb_battles_"))
    try:
        mods = tmp / "mods"
        mod = mods / "bt_mod"
        (mod / "bots").mkdir(parents=True)
        (mod / "battles").mkdir()
        (mod / "manifest.json").write_text(json.dumps({
            "id": "bt_mod", "name": "Battles", "version": "1.0", "api": 1,
            "rulesets": [{"key": "bt", "base": "none", "name": {"en-US": "BT"}, "description": {"en-US": "Battles"},
                          "start": {"map": {"area": 2, "x": 3, "y": 3}, "player_name": "Tester",
                                    "team": [{"bot": 1, "medal": 1}]}}]}), encoding="utf-8")
        (mod / "bots/starfinch.json").write_text(json.dumps({
            "base": 1, "names": {"en-US": {"bot": "Starfinch", "head": "Star Head", "right_arm": "Star Arm",
                                           "left_arm": "Star Arm", "legs": "Star Legs"}}}), encoding="utf-8")
        (mod / "battles/005.json").write_text(json.dumps({
            "message": 9,
            "opponents": [{"bot": "starfinch", "level": 42}, {"bot": 7, "head": 12, "medal": 3,
                                                                    "rotation": ["head", "head", "charge", 5], "rotation_loop": 2}]}), encoding="utf-8")

        said = check(exe, mod)
        if not said or not said[0].startswith("ok") or "battles: 1" not in said:
            return f"--mod-check: {said}"

        r, dump = play(exe, tmp, mods, "mod:bt_mod:bt", "mod")
        if r.returncode or not dump.exists():
            return f"mod run: exit {r.returncode}\n{r.stderr[-500:]}"
        if "port: battles mod:bt_mod:bt: 1" not in r.stderr:
            return f"the mod's battles were not applied:\n{r.stderr[-500:]}"
        r2, dump2 = play(exe, tmp, mods, "2core", "game")
        if r2.returncode or not dump2.exists():
            return f"2core run: exit {r2.returncode}\n{r2.stderr[-500:]}"

        sym = T.symbols(tree)["gBattleWork"]
        got, game = T.ram(dump)(sym, 0x28), T.ram(dump2)(sym, 0x28)
        if game[0] == 9 and game[2] == 2:
            return "the game's battle 5 already looks like the mod's (pick another battle for the test)"
        o0, o1 = got[4:16], got[16:28]
        g0 = game[4:16]
        bot = o0[0] | o0[11] << 8
        problems = []
        if got[0] != 9:
            problems.append(f"message {got[0]}, expected 9")
        if got[2] != 2 or got[3] != 1:
            problems.append(f"count {got[2]} / fixed {got[3]}, expected 2 / 1")
        if len(set(o0[:4])) != 1 or bot < first_mod:
            problems.append(f"opponent 0 is bot {bot} (parts {list(o0[:4])}), expected the mod's (from {first_mod})")
        if o0[5] != 42:
            problems.append(f"opponent 0 level {o0[5]}, expected 42")
        if o0[6:11] != g0[6:11]:
            problems.append("opponent 0's AI rotation is not the game's")
        if list(o1[:4]) != [12, 7, 7, 7] or o1[4] != 3 or o1[11] != 0:
            problems.append(f"opponent 1 parts {list(o1[:4])} medal {o1[4]} high {o1[11]}, expected [12, 7, 7, 7] / 3 / 0")
        if list(o1[6:11]) != [0x11, 0x45, 0, 0, 2]:
            problems.append(f"opponent 1 rotation {o1[6:11].hex()}, expected 1145000002")
        if problems:
            return "; ".join(problems) + f"\n mod  {got.hex()}\n game {game.hex()}"

        # a new battle (246-255): nothing of the game's under it (line 4 when the file gives none)
        # with a line of the mod: its key in lang/en-US/messages.txt, Koji's portrait (4), face 1
        (mod / "lang/en-US").mkdir(parents=True)
        (mod / "lang/en-US/messages.txt").write_text("rival_hi = We meet at last!|Get ready!\nrival_bye = Not bad...\nrival_name = Rival Ace\n"
            "long_name = Abcdefghijklmnopqr\n", encoding="utf-8")
        (mod / "battles/250.json").write_text(json.dumps({"speaker": {"portrait": 4, "face": 1, "name": "rival_name",
                                                                      "before": "rival_hi", "after": "rival_bye"},
                                                          "opponents": [{"bot": 7, "level": 5}]}), encoding="utf-8")
        said = check(exe, mod)
        if not said or not said[0].startswith("ok"):
            return f"--mod-check with a battle line: {said}"
        shot = tmp / "line.bmp"
        r3, dump3 = play(exe, tmp, mods, "mod:bt_mod:bt", "new", 250, ["--shot", str(shot)])
        if r3.returncode or not dump3.exists():
            return f"new battle run: exit {r3.returncode}\n{r3.stderr[-500:]}"
        if "is not a line of the mod" in r3.stderr:
            return f"the battle's line was not found:\n{r3.stderr[-500:]}"
        if len(sys.argv) > 2:
            shutil.copy(shot, sys.argv[2])
        new = T.ram(dump3)(sym, 0x28)
        want = bytes([4, 0, 1, 1] + [7, 7, 7, 7, 0, 5, 0, 0, 0, 0, 0, 0] + [0] * 24)
        if new != want:
            return f"new battle 250:\n got  {new.hex()}\n want {want.hex()}"
        (mod / "battles/250.json").write_text(json.dumps({"speaker": {"before": "nope", "portrait": 4},
                                                          "opponents": [{"bot": 7}]}), encoding="utf-8")
        said = check(exe, mod)
        if not said or "battles/250.json: speaker line \"nope\" is not in the mod's" not in said[0]:
            return f"a line the mod does not have: {said}"
        (mod / "battles/250.json").write_text(json.dumps({"speaker": {"before": "rival_hi"}, "opponents": [{"bot": 7}]}),
                                              encoding="utf-8")
        said = check(exe, mod)
        if not said or "a line needs a portrait" not in said[0]:
            return f"a line without a portrait: {said}"
        (mod / "battles/250.json").write_text(json.dumps({"speaker": {"name": "long_name"}, "opponents": [{"bot": 7}]}),
                                              encoding="utf-8")
        said = check(exe, mod)
        if not said or "speaker name \"long_name\": 1 to 17 characters" not in said[0]:
            return f"a name of 18 characters: {said}"
        (mod / "battles/250.json").write_text(json.dumps({"message": 4}), encoding="utf-8")
        said = check(exe, mod)
        if not said or "battles/250.json: a new battle (246-65535) needs its opponents" not in said[0]:
            return f"a new battle without opponents: {said}"
        (mod / "battles/250.json").write_text(json.dumps({"message": 96, "opponents": [{"bot": 7}]}), encoding="utf-8")
        said = check(exe, mod)
        if not said or "battles/250.json" not in said[0] or "message" not in said[0]:
            return f"line 96 (the game has 0-95): {said}"
        (mod / "battles/250.json").write_text(json.dumps({"opponents": [{"level": 5}]}), encoding="utf-8")
        said = check(exe, mod)
        if not said or "battles/250.json: opponents[0] needs a bot" not in said[0]:
            return f"a new battle's opponent without a bot: {said}"
        (mod / "battles/250.json").unlink()

        # past 255 (the game's byte): battles/300.json, started by --battle 300 (the port's wide id)
        # its 2nd opponent carries the mod's new Medal 300 (like Snake): past the record's byte
        (mod / "battles/300.json").write_text(json.dumps({"opponents": [{"bot": 7, "level": 9}, {"bot": 12, "medal": 301}]}),
                                              encoding="utf-8")
        said = check(exe, mod)
        if not said or "opponents[1].medal 301: the mod has no medals/301.json" not in said[0]:
            return f"an opponent's new Medal the mod does not have: {said}"
        (mod / "medals").mkdir()
        (mod / "medals/300.json").write_text(json.dumps({"names": {"en-US": "CHAOS"}, "like": 6}), encoding="utf-8")
        (mod / "battles/300.json").write_text(json.dumps({"opponents": [{"bot": 7, "level": 9}, {"bot": 12, "medal": 300}]}),
                                              encoding="utf-8")
        said = check(exe, mod)
        if not said or not said[0].startswith("ok") or "battles: 2" not in said:
            return f"--mod-check with battle 300: {said}"
        # A every second from the battle on: the team comes in and the opponents' Medals are made (init_enemy_bot_medal)
        (tmp / "k.txt").write_text("".join(f"{a} 1\n{a + 6} 0\n" for a in range(AT + 100, 2900, 60)), encoding="utf-8")
        r4, dump4 = play(exe, tmp, mods, "mod:bt_mod:bt", "wide", 300, ["--keys", str(tmp / "k.txt")], 3000)
        if r4.returncode or not dump4.exists():
            return f"battle 300 run: exit {r4.returncode}\n{r4.stderr[-500:]}"
        wide = T.ram(dump4)(sym, 0x28)
        if list(wide[:4]) != [4, 0, 2, 1] or list(wide[4:8]) != [7] * 4 or wide[9] != 9 or list(wide[16:20]) != [12] * 4:
            return f"battle 300: {wide.hex()}"
        # opponent 1's Medal record (gBattleBots[4]; a BattleBot is larger on PC: found by its owned flag and id)
        bots = T.ram(dump4)(T.symbols(tree)["gBattleBots"], 0x800)
        foe = next((bots[k:k + 0x40] for k in range(0x200, 0x800 - 0x40, 4)
                    if bots[k] & 0x80 and bots[k + 1] == 300 & 0xFF and bots[k + 0x30] == 300 >> 8), None)
        if wide[20] != 300 & 0xFF or foe is None or foe[4] != 6:
            return f"battle 300's 2nd opponent: record Medal byte {wide[20]}, its Medal record " \
                   f"{foe.hex() if foe else 'not found'}, expected 300 like Snake (attribute 6)"
        (mod / "battles/0300.json").write_text("{}", encoding="utf-8")
        said = check(exe, mod)
        if not said or "battles/0300.json: the name is the battle" not in said[0]:
            return f"a name with a leading zero past 3 digits: {said}"
        (mod / "battles/0300.json").unlink()

        # an area's random battles as a list with their own chances: area 2 picks battle 300 at 100%
        area = mod / "maps/area_002"
        area.mkdir(parents=True)
        (area / "area.json").write_text(json.dumps({"encounter_groups": [{"battle": 300, "chance": 100}]}),
                                        encoding="utf-8")
        said = check(exe, mod)
        if not said or not said[0].startswith("ok"):
            return f"--mod-check with area 2's list: {said}"
        slots = tmp / "slots_enc"
        slots.mkdir()
        dump6 = tmp / "enc.dmp"
        r6 = subprocess.run([str(exe), "--hidden", "--mute", "--slots", str(slots) + "/", "--mods", str(mods),
                             "--playtest", "mod:bt_mod:bt@2,3,3", "--encounter", str(AT), "--frames", str(FRAMES),
                             "--dump", str(dump6)], cwd=exe.parent, capture_output=True, text=True, timeout=600)
        if r6.returncode or not dump6.exists():
            return f"random battle run: exit {r6.returncode}\n{r6.stderr[-500:]}"
        enc = T.ram(dump6)(sym, 0x28)
        if list(enc[4:8]) != [7] * 4 or enc[9] != 9 or list(enc[16:20]) != [12] * 4:
            return f"area 2's random battle (battle 300 at 100%): {enc.hex()}"
        for groups, want in (([{"battle": 300, "chance": 60}, {"battle": 5, "chance": 30}], "add up to 90, not 100"),
                             ([{"battle": 301, "chance": 100}], "battle 301 is not the game's (0-245)"),
                             ([{"battle": 70000, "chance": 100}], "\"battle\" is 0-65535")):
            (area / "area.json").write_text(json.dumps({"encounter_groups": groups}), encoding="utf-8")
            said = check(exe, mod)
            if not said or want not in said[0]:
                return f"encounter_groups {groups}: {said}"
        shutil.rmtree(mod / "maps")

        # a script's Start_Battle past 255 is the port's 0x89: 2-byte battle, then the flags
        evt = tmp / "evt"
        evt.mkdir()
        shutil.copy2(T_OPCODES, evt / "_opcodes.json")
        (evt / "0001.evt").write_text("Start_Battle battle=300, battle_mode_flags=1, post_battle_mode_flags=0\n"
                                      "Start_Battle 5, 1, 0\nEnd\n", encoding="utf-8")
        out = tmp / "evt_out"
        out.mkdir()
        r5 = subprocess.run([str(exe), "--evt-asm", str(evt), str(out)], cwd=exe.parent, capture_output=True,
                            text=True, timeout=60)
        got5 = (out / "0001.bin").read_bytes() if (out / "0001.bin").exists() else b""
        if not got5.startswith(bytes([0x89, 0x01, 0x2C, 1, 0, 0x33, 5, 1, 0])):
            return f"Start_Battle 300 assembled as {got5.hex()} ({r5.stdout.strip()})"

        (mod / "battles/006.json").write_text(json.dumps({"opponents": [{"bot": "nobody"}]}), encoding="utf-8")
        said = check(exe, mod)
        if not said or "battles/006.json: opponents[0].bot \"nobody\" is not a bot" not in said[0]:
            return f"a broken battle: {said}"
        (mod / "battles/006.json").write_text(json.dumps({"opponents": [{"bot": 7, "rotation": ["jump"]}]}),
                                              encoding="utf-8")
        said = check(exe, mod)
        if not said or "battles/006.json: opponents[0].rotation[0]: 0-7 or random" not in said[0]:
            return f"a broken rotation: {said}"
        print(f"battle {BATTLE}: the mod's message, 2 opponents (bot {bot} of the mod at level 42; 7 with 12's head, "
              f"Medal 3, rotation head head charge MF1 looping from 3rd), the game's AI kept for the first; new battle 250 "
              f"whole from the file, with the mod's own line; battle 300 (its 2nd opponent with the mod's new Medal 300) (--battle, Start_Battle 300 and area 2's random list at 100%); 2core keeps the game's; a broken file stops the mod")
        return None
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    err = main(sys.argv[1])
    if err:
        print("FAIL:", err)
        sys.exit(1)
    print("ok")
    print("PASS")
