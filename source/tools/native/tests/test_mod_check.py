"""Mods, Task 4: medabots.exe --mod-check <mod folder> on each fixture of tools/native/tests/mods, and (Task 10) on
the sample mods shipped in the package (mods_example/sample_bot, example_ruleset: a mod ruleset).

Usage: py -3.12 tools/native/tests/test_mod_check.py <tree>   (a tree built with --mod-slots)"""
import json
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

FIXTURES = Path(__file__).resolve().parent / "mods"
SAMPLE = Path(__file__).resolve().parents[3] / "mods_example/sample_bot"
RULESET = Path(__file__).resolve().parents[3] / "mods_example/example_ruleset"
EXPECT = {
    "ok_basic": (0, "ok: 1 bot"),
    "bad_json": (1, "bots/broken.json: invalid JSON at line 3"),
    "bad_base": (1, 'bots/test_bot.json: base "NOT A BOT" is not a bot of the game'),
    "bad_range": (1, "bots/test_bot.json: head.technique 99 out of range 0-70"),
    "dup_key": (1, "bots/big_bot.json: key repeated"),
    "bad_manifest": (1, "manifest.json: version missing"),
    "bad_char": (1, 'bots/test_bot.json: "★" is not in the pt-BR font'),
    "bad_long": (1, "bots/test_bot.json: names.en-US.head is longer than 14 characters"),
    "bad_stats_type": (1, "bots/test_bot.json: head.stats must be an object"),
    "bad_parts_type": (1, "bots/test_bot.json: parts must be an object"),
    "bad_names_type": (1, "bots/test_bot.json: names.pt-BR must be an object"),
    "bad_shop_float": (1, "bots/test_bot.json: shop 3.7 is not a whole number"),
    "bad_area": (1, "bots/test_bot.json: encounters.area 70000 out of range 0-65534"),
    "bad_filename": (1, "bots/a_very_long_file_name_for_one_bot.json: the file name is longer than 31 characters"),
    "ok_bom": (0, "ok: 1 bot"),
    str(SAMPLE): (0, "ok: 1 bot"),
    "bad_ruleset_bot": (1, 'manifest.json: ruleset x: bot "binario/nobody" is not in the Expanded\'s plan'),
    "bad_ruleset_base": (1, "manifest.json: ruleset x: base must be 2core, shingata, navi or none"),
    "none_test": (0, "ok: 0 bots, 1 ruleset"),
    "start_test": (0, 'start: area 2 (7,5) south, name entry, name "Henry", sheet 1, scene 205, team 2, medals 2, parts 2,'),
    str(RULESET): (0, "ok: 0 bots, 1 ruleset"),
}


# start_test with one field of "start" changed: (the change, the error expected)
BAD_START = [
    ({"map": {"area": 70000, "x": 7, "y": 5}}, "start.map.area 70000 out of range 0-65534"),
    ({"map": {"area": 2, "x": 7, "y": 5, "dir": "up"}}, "start.map.dir must be north, south, west or east"),
    ({"player_name": "ABCDEFGHIJK"}, "start.player_name is longer than 10 characters"),
    ({"player_name": "H\u20ac"}, "start.player_name:"),
    ({"player_sprite": 65535}, "start.player_sprite 65535 out of range 0-65534"),
    ({"player_sprite": 255}, "start.player_sprite 255 ends a sprite list"),
    ({"player_sprite": 400}, "start.player_sprite 400: no sheets/ file of the mod is 400"),
    ({"player_sprite": 191}, "start.player_sprite 191: the game has no sheet 191"),
    ({"player_name": "Hen|ry"}, "start.player_name: only letters"),
    ({"scene": 1e20}, "start.scene 100000000000000000000 out of range 0-65535"),
    ({"scene": 70000}, "start.scene 70000 out of range 0-65535"),
    ({"colour": 1}, 'start: "colour" is not a start field'),
    ({"team": [{"bot": 43, "medal": 0}] * 4}, "start.team: at most 3"),
    ({"team": [{"bot": "NOBODY", "medal": 0}]}, 'start.team[0].bot: "NOBODY" is not a bot'),
    ({"team": [{"bot": 43}]}, "start.team[0].medal missing"),
    ({"team": [{"bot": 43, "medal": 30}]}, "start.team[0].medal 30: the mod has no medals/030.json"),
    ({"team": [{"bot": 43, "medal": 594}]}, "start.team[0].medal 594 out of range 0-593"),
    ({"team": [{"head": 43, "medal": 0}]}, 'start.team[0]: "bot" or all four of head'),
    ({"medals": ["NOMEDAL"]}, 'start.medals[0]: "NOMEDAL" is not a Medal'),
    ({"team": [{"bot": 43, "medal": "kabuto"}, {"bot": 42, "medal": 1}]}, "start.team[1].medal: Medal 1 is on another"),
    ({"team": [{"head": 49, "right_arm": 43, "left_arm": 43, "legs": 43, "medal": 0}]},
     "start.team[0]: the parts' genders differ"),
    ({"parts": ["42/arm"]}, "start.parts[0]: part must be head, right_arm, left_arm or legs"),
]

# ok_basic with one more language in "names": (the code, the bot's name, exit code, the text expected)
LANG_NAMES = [
    ("ja", "\u30e1\u30bf\u30d3\u30fc", 0, "ok: 1 bot"),
    ("ja", "\u30e1" * 12, 0, "ok: 1 bot"),
    ("ja", "\u30e1" * 13, 1, "names.ja.bot is too long"),
    ("ja", "\u2605", 1, "is not in the ja font"),
    ("fr", "\u00c9TOILE", 0, "ok: 1 bot"),
    ("ru", "\u0417\u0412\u0415\u0417\u0414\u0410", 0, "ok: 1 bot"),    # no Russian in the game: kept, not checked
    ("ru", "\u0417" * 15, 1, "names.ru.bot is longer than 14 characters"),
    ("zh-Hant", "STAR", 0, "ok: 1 bot"),
    ("francais", "STAR", 1, "names.francais is not a language code"),
]


def check(exe, folder):
    r = subprocess.run([str(exe), "--hidden", "--mute", "--frames", "1", "--mod-check", str(folder)],
                       cwd=exe.parent, capture_output=True, text=True, encoding="utf-8", timeout=120)
    return r.returncode, (r.stdout + r.stderr).strip()


def main(tree):
    exe = Path(tree).resolve() / "build_native/medabots.exe"
    for name, (code, text) in EXPECT.items():
        rc, out = check(exe, FIXTURES / name)
        if rc != code or text not in out:
            return f"{name}: exit {rc}, output {out[-160:]!r}; expected exit {code} and {text!r}"
    tmp = Path(tempfile.mkdtemp(prefix="mb_start_"))
    try:
        for i, (change, text) in enumerate(BAD_START):
            d = tmp / f"s{i}"
            shutil.copytree(FIXTURES / "start_test", d)
            man = json.loads((d / "manifest.json").read_text(encoding="utf-8"))
            man["rulesets"][0]["start"].update(change)
            (d / "manifest.json").write_text(json.dumps(man), encoding="utf-8")
            if i == 0:  # a "team" key twice: cJSON keeps both (read once each, they add up)
                txt = (FIXTURES / "start_test/manifest.json").read_text(encoding="utf-8")
                team = json.dumps([{"bot": 43, "medal": k} for k in (2, 3)])
                (tmp / "dup").mkdir()
                shutil.copytree(FIXTURES / "start_test", tmp / "dup/m")
                (tmp / "dup/m/manifest.json").write_text(txt.replace('"start": {', '"start": {"team": ' + team +
                                                                     ', "team": ' + team + ', ', 1), encoding="utf-8")
                rc, out = check(exe, tmp / "dup/m")
                if rc != 1 or "start.team: at most 3" not in out:
                    return f"a repeated team key: exit {rc}, output {out[-160:]!r}"
            rc, out = check(exe, d)
            if rc != 1 or text not in out:
                return f"start {change}: exit {rc}, output {out[-160:]!r}; expected exit 1 and {text!r}"
        for i, (lang, name, code, text) in enumerate(LANG_NAMES):
            d = tmp / f"l{i}"
            shutil.copytree(FIXTURES / "ok_basic", d)
            bot = d / "bots/test_bot.json"
            j = json.loads(bot.read_text(encoding="utf-8"))
            j["names"][lang] = {"bot": name}
            bot.write_text(json.dumps(j, ensure_ascii=False), encoding="utf-8")
            rc, out = check(exe, d)
            if rc != code or text not in out:
                return f"names.{lang} {name!r}: exit {rc}, output {out[-160:]!r}; expected exit {code} and {text!r}"
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
    print(f"{len(EXPECT)} fixtures, {len(BAD_START)} bad starts, {len(LANG_NAMES)} languages")
    return None


if __name__ == "__main__":
    err = main(sys.argv[1])
    print("FAIL: " + err if err else "PASS")
    sys.exit(1 if err else 0)
