"""A mod ruleset's start (docs/MODS.md, "start"): tools/native/tests/mods/start_test.

Usage: py -3.12 tools/native/tests/test_mod_start.py <tree>
No saves; the fixture in the mods folder. START twice, A (NEW GAME), A (slot 01: the RULES list), DOWN (CUSTOM),
DOWN (START TEST), A. Checked:
- map: with name_entry off, the game starts in area 2 at tile 7,5 facing south (the exe's "port: start" line and
  the --dump's area), and the start's scene 205 runs the mod's line (the script log: 01 f0 00 00);
- name entry first: with the fixture as written, the name entry opens before the field ("port: start: name entry
  first"), START (to END) and A accept the offered "Henry", and the field starts with that name (08 1f 28 2c 33);
- player_sprite: the field's first OBJ sheet slot (the player's, VRAM 0x06010000) and OBJ palette 0 differ from a
  run without player_sprite, and the exe logs "port: player sheet 1";
- a soft reset during the start's name entry, then CONTINUE of another save (slot 01, Expanded): a name entry there
  (--name-entry 0) ends back in that save's field, not in a new game (the dump's area is the save's, not the lab);
- team, medals, parts: the game holds the fixture's team ("port: start team", read back from gTeamSlots / gMedals:
  slot 0 the whole bot 43 with Kabuto, slot 1 the mixed bot with Medal 0, both Medals set in a Medabot; Kuwagata and
  Medal 5 owned once, not set) and the parts in the inventory (the --dump: in-use byte of each team part, Peppercat's
  four and one more 42 head);
- the game's rulesets: UP x3 (2CORE) instead starts in the lab (area 23), with no "port: start" line."""
import json
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
UP, DOWN, A = 0x40, 0x80, 1
BOOT = [(2100, 8), (2500, 8), (2600, A), (2900, A)]
MOD_RS = BOOT + [(3000, DOWN), (3030, DOWN), (3100, A)]
START = 8
NAME_RS = MOD_RS + [(3800, START), (3860, A)]
# a save in slot 01: the title menu starts on CONTINUE, so DOWN for NEW GAME and DOWN for the empty slot 02
RESET_RS = [(2100, 8), (2500, 8), (2600, DOWN), (2700, A), (2900, DOWN), (2950, A), (3100, DOWN), (3130, DOWN),
            (3200, A), (3600, (0xF, 40)),            # the start's name entry open: A+B+SELECT+START
            (6900, START), (7100, A), (7300, A),       # back at the title: CONTINUE, slot 01
            (8300, START), (8360, A)]                  # the name entry --name-entry opens: END
CORE_RS = BOOT + [(3000, UP), (3030, UP), (3060, UP), (3100, A)]
FRAMES = 9200


def run(exe, tmp, name, keys, start_change=None, extra=(), slot01=None):
    mods = tmp / f"mods_{name}"
    shutil.copytree(HERE / "mods/start_test", mods / "start_test")
    if start_change is not None:
        man = json.loads((mods / "start_test/manifest.json").read_text(encoding="utf-8"))
        st = man["rulesets"][0]["start"]
        for k, v in start_change.items():
            if v is None:
                st.pop(k, None)
            else:
                st[k] = v
        (mods / "start_test/manifest.json").write_text(json.dumps(man), encoding="utf-8")
    sl = tmp / f"sl_{name}"
    sl.mkdir()
    if slot01:
        subprocess.run([str(exe), "--hidden", "--mute", "--frames", "1", "--save-convert", str(slot01),
                        str(sl / "slot01.sav")], cwd=exe.parent, timeout=120)
        (sl / "slot01.ini").write_text("ruleset = expanded\ntime = 1000\n")
    ev = []
    for a, k in keys:  # (frame, mask) pressed 6 frames; (frame, mask, hold) held that long
        ev += [(a, k[0] if isinstance(k, tuple) else k), (a + (k[1] if isinstance(k, tuple) else 6), 0)]
    (tmp / "k.txt").write_text("".join(f"{a} {k:x}\n" for a, k in sorted(ev)))
    dump, slog = tmp / f"{name}.bin", tmp / f"{name}_s.txt"
    r = subprocess.run([str(exe), "--hidden", "--mute", "--options", str(tmp / "o.ini"), "--slots", str(sl) + "/",
                        "--mods", str(mods), "--lang", "en-US", "--keys", str(tmp / "k.txt"), "--frames",
                        str(FRAMES), "--dump", str(dump), "--script-log", str(slog), *extra],
                       cwd=exe.parent, capture_output=True, text=True, encoding="utf-8", errors="replace",
                       timeout=300)
    area = None
    if dump.exists():
        m = re.search(rb"area=(\d+)", dump.read_bytes()[:200])
        area = int(m.group(1)) if m else None
    if dump.exists():
        (tmp / f"{name}.last").write_bytes(dump.read_bytes())
    return r.stderr, area, slog.read_text(encoding="utf-8", errors="replace") if slog.exists() else ""


def player_slot(path):
    """The dump's (dump_state) OBJ palette 0 and first OBJ sheet slot."""
    b = path.read_bytes()
    head = b.index(b"\n", b.index(b"\n") + 1) + 1
    pal = head + 0x400
    vram = pal + 0x400
    return b[pal + 0x200:pal + 0x220] + b[vram + 0x10000:vram + 0x10900]


def script_bytes(slog, script):
    """The bytes the engine read of a script, in order (--script-log lines "SSSS PPPP BB")."""
    out = []
    for line in slog.splitlines():
        f = line.split()
        if len(f) == 3 and int(f[0], 16) == script:
            out.append(f[2].lower())
    return " ".join(out)


def encode(tree, text):
    exe = Path(tree).resolve() / "build_native/medabots.exe"
    f = Path(tempfile.mkdtemp(prefix="mb_enc_")) / "t.txt"
    f.write_text(text, encoding="utf-8")
    r = subprocess.run([str(exe), "--hidden", "--mute", "--frames", "1", "--text-encode", str(f)], cwd=exe.parent,
                       capture_output=True, text=True)
    shutil.rmtree(f.parent, ignore_errors=True)
    hexes = r.stdout.split()
    return "".join(hexes[:-2]).lower()  # without the FF 00 end


def team_check(tree, dump, log):
    sys.path.insert(0, str(HERE))
    import test_save_convert as T
    line = next((l for l in log.splitlines() if l.startswith("port: start team")), "")
    # 43 Metabee, 42 Rokusho, 49 Peppercat (../Medabots/data/core_bots.txt); Metal Beetle: the plan's, past the core
    want = "[3 1 43 43 43 43] [3 0 43 42 42 "
    if want not in line:
        return f"{line!r} does not hold {want!r}"
    legs = int(line.split(want, 1)[1].split("]")[0])
    if legs <= 120:
        return f"the second Medabot's legs are bot {legs}, not binario/metalbeetle (an Expanded bot)"
    meds = dict(m.split(":", 1) for m in line.split("medals", 1)[1].split())
    if sorted(meds) != sorted(["1*", "0*", "5"]):
        return f"medals {sorted(meds)}: Kabuto (1) and Medal 0 set, Medal 5 owned, each once"
    # a Medal given by the start has its default name, as the game's new-Medal name entry offers (Kabuto: Metabee)
    enc = encode(tree, "Metabee"), encode(tree, "METABEE")
    if meds["1*"] not in enc:
        return f"Kabuto's name {meds['1*']!r}: the default name Metabee ({enc}) expected"
    if any(not v for v in meds.values()):
        return f"a Medal with no name: {meds}"
    n = int(T.flags(Path(tree).resolve())["NUM_MEDABOTS"])
    stride = ((n + 3) & ~3) * 2
    inv = T.symbols(Path(tree).resolve())["gMedapartInventory"]
    g = T.ram(dump)
    have = lambda bot, kind: tuple(g(inv + kind * stride + bot * 2, 2))  # noqa: E731  (spare, in use)
    # (owned, in use): a team part is owned and in use, as the game counts them (spare = owned - in use)
    if [have(43, k) for k in range(4)] != [(2, 2), (1, 1), (1, 1), (1, 1)]:  # its head is on both Medabots
        return f"bot 43's parts {[have(43, k) for k in range(4)]}, head (2, 2), the others (1, 1) expected"
    if have(42, 0) != (1, 0) or have(42, 1) != (1, 1) or have(42, 2) != (1, 1):
        return f"bot 42: head {have(42, 0)} (1 owned from parts), arms {have(42, 1)} {have(42, 2)} (1, 1)"
    if any(have(49, k)[0] != 1 for k in range(4)):
        return f"Peppercat's parts {[have(49, k) for k in range(4)]}, one spare each expected"
    return None


def main(tree):
    exe = Path(tree).resolve() / "build_native/medabots.exe"
    tmp = Path(tempfile.mkdtemp(prefix="mb_start_"))
    try:
        (tmp / "o.ini").write_text("hd_text = 1\ntext_speed = 3\n")
        log, area, slog = run(exe, tmp, "map", MOD_RS, {"name_entry": None})
        line = next((l for l in log.splitlines() if l.startswith("port: start mod:")), None)
        if not line or "area 2 tile 7,5 px 112,80 south" not in line:
            return f"map: no start line with area 2 tile 7,5 px 112,80 south (got {line!r}, area {area})"
        if area != 2:
            return f"map: the dump's area is {area}, 2 expected"
        if not script_bytes(slog, 205).startswith("01 f0 00 00"):
            return "map: the start's scene 205 did not play the mod's line (01 f0 00 00 not in the script log)"
        log, area, _ = run(exe, tmp, "name", NAME_RS)
        if "port: start: name entry first" not in log:
            return "name: the name entry did not open first"
        line = next((l for l in log.splitlines() if l.startswith("port: start mod:")), None)
        if not line or "name 08 1f 28 2c 33," not in line or area != 2:
            return f"name: the field did not start with Henry in area 2 (got {line!r}, area {area})"
        err = team_check(tree, tmp / "name.last", log)
        if err:
            return "team: " + err
        if "port: player sheet 1" not in log:
            return "sprite: no 'port: player sheet 1' line"
        run(exe, tmp, "nosprite", MOD_RS, {"name_entry": None, "player_sprite": None})
        if player_slot(tmp / "map.last") == player_slot(tmp / "nosprite.last"):
            return "sprite: the player's sheet slot and palette are the same with and without player_sprite"
        save = Path(tree).resolve().parent / "wide_test/veh.sav"
        log, area, _ = run(exe, tmp, "reset", RESET_RS, extra=("--name-entry", "0@8000"), slot01=save)
        if "port: frame 8000: name entry 0" not in log:
            return f"reset: the name entry was not opened in the continued save\n{log[-400:]}"
        if area in (None, 2, 23):
            return f"reset: after the name entry of the continued save the game is in area {area} (a new game)"
        log, area, _ = run(exe, tmp, "core", CORE_RS)
        if any(l.startswith("port: start ") for l in log.splitlines()):
            return "2CORE: a start line in a game ruleset"
        if area != 23:
            return f"2CORE: the game starts in area {area}, the lab (23) expected"
        print("ok: the start's map and scene, its name entry first with Henry; 2CORE starts in the lab")
        return None
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    err = main(sys.argv[1])
    print("FAIL: " + err if err else "PASS")
    sys.exit(1 if err else 0)
