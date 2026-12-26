"""Scenes in Lua, Task 4: mods/<id>/main.lua (api 2) and mods/<id>/lang/<code>/messages.txt, from the mods folder.

Usage: py -3.12 tools/native/tests/test_mod_scenes.py <tree>   (wide_test/veh.sav and kboot.txt, as test_scenes.py)

--mod-check on the fixtures of tests/scene_mods; then in the game (--mods with some of them, --run-script, --script-log):
  a_hello (en-US and pt-BR lines): pt-BR shows its own line, es falls back to en-US's;
  the runs play CUSTOM (--ruleset custom); in 2CORE a_hello's scene 2 is the game's (the game's rulesets take no mods);
  b_kabuto (applies_to another mod's ruleset only): its scene 3 does not play in CUSTOM, the game's script does;
  a_hello + z_override, both on scene 2: the one loaded last (folder order) plays, both are warned;
  g_only_pt (pt-BR lines only): en-US shown, its pt-BR line."""
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent / "scene_mods"
START = 4100
END = 4300
CHECK = {
    "a_hello": (0, "ok: 0 bots, 0 rulesets, 1 scene, 2 lines"),
    "g_only_pt": (0, "ok: 0 bots, 0 rulesets, 1 scene, 1 line"),
    "c_syntax": (1, "main.lua:"),
    "d_badline": (1, "lang/en-US/messages.txt:2: a line is key = text"),
    "e_api1": (1, 'main.lua needs "api": 2'),
    "f_bad_applies": (1, 'applies_to: "MOON" is not a ruleset'),
    "h_game_applies": (1, 'applies_to: "KABUTO": the game\'s rulesets take no mods'),
}


def check(exe, name):
    r = subprocess.run([str(exe), "--hidden", "--mute", "--frames", "1", "--mod-check", str(HERE / name)],
                       cwd=exe.parent, capture_output=True, text=True, encoding="utf-8", errors="replace",
                       timeout=120)
    return r.returncode, (r.stdout + r.stderr).strip()


def run(exe, tmp, wt, mods, script, lang, ruleset="custom"):
    md = tmp / "m"
    shutil.rmtree(md, ignore_errors=True)
    md.mkdir()
    for m in mods:
        shutil.copytree(HERE / m, md / m)
    keys = [ln for ln in (wt / "kboot.txt").read_text().split("\n") if len(ln.split()) == 2]
    (tmp / "k.txt").write_text("\n".join(keys) + "\n")
    shutil.copy(wt / "veh.sav", tmp / "v.sav")
    log = tmp / "s.log"
    log.unlink(missing_ok=True)
    r = subprocess.run([str(exe), "--hidden", "--mute", "--save", str(tmp / "v.sav"), "--mods", str(md), "--keys",
                        str(tmp / "k.txt"), "--frames", str(END), "--lang", lang, "--ruleset", ruleset, "--run-script", f"{script}@{START}",
                        "--script-log", str(log)],
                       cwd=exe.parent, capture_output=True, text=True, encoding="utf-8", errors="replace",
                       timeout=600)
    data = [ln.split() for ln in log.read_text().splitlines()] if log.exists() else []
    return r, [int(b, 16) for _, _, b in data]


def main(tree):
    tree = Path(tree).resolve()
    exe = tree / "build_native/medabots.exe"
    for name, (code, text) in CHECK.items():
        c, out = check(exe, name)
        if c != code or text not in out:
            return f"--mod-check {name}: exit {c}, output {out[-200:]!r}; expected exit {code} and {text!r}"
    wt = exe.parents[2] / "wide_test"
    tmp = Path(tempfile.mkdtemp(prefix="mb_modsc_"))
    try:
        r, b = run(exe, tmp, wt, ["a_hello", "b_kabuto"], 2, "pt-BR")
        if b != [0x01, 0xF0, 0x00, 0x01, 0x06]:
            return f"a_hello in pt-BR: bytes {bytes(b).hex(' ')}, expected its pt-BR line (01 f0 00 01 06)\n{r.stderr[-300:]}"
        r, b = run(exe, tmp, wt, ["a_hello", "b_kabuto"], 2, "es")
        if b != [0x01, 0xF0, 0x00, 0x00, 0x06]:
            return f"a_hello in es: bytes {bytes(b).hex(' ')}, expected the en-US line (01 f0 00 00 06)"
        r, b = run(exe, tmp, wt, ["a_hello"], 2, "pt-BR", "2core")
        if b[:1] != [0x01] or b[1] == 0xF0:
            return f"a_hello in 2CORE: bytes {bytes(b).hex(' ')}, expected the game's script 2"
        r, b = run(exe, tmp, wt, ["a_hello", "b_kabuto"], 3, "en-US")
        if b[:1] != [0x2F]:
            return f"b_kabuto (another mod's ruleset only): bytes {bytes(b).hex(' ')}, expected the game's script 3 (2f ...)"
        r, b = run(exe, tmp, wt, ["a_hello", "z_override"], 2, "en-US")
        if b != [0x01, 0x02, 0x00, 0x2C, 0x06]:
            return f"two mods on scene 2: bytes {bytes(b).hex(' ')}, expected z_override's (01 02 00 2c 06)"
        for a, o in (("a_hello", "z_override"), ("z_override", "a_hello")):
            if f"mod {a}: scene 2 is also replaced by {o}" not in r.stderr:
                return f"two mods on scene 2: no warning for {a}\n{r.stderr[-400:]}"
        r, b = run(exe, tmp, wt, ["g_only_pt"], 2, "en-US")
        if b != [0x01, 0xF0, 0x00, 0x00, 0x06]:
            return f"g_only_pt in en-US: bytes {bytes(b).hex(' ')}, expected its pt-BR line (01 f0 00 00 06)"
        print(f"ok: {len(CHECK)} checks, languages, applies_to, 2CORE without mods, two mods on one scene")
        return None
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    err = main(sys.argv[1])
    if err:
        print("FAIL:", err)
        sys.exit(1)
