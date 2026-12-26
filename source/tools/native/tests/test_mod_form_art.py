"""A mod bot's own picture of its Medachange form (docs/MODS.md, Art: form_<part>_<n>.png).

Usage: py -3.12 tools/native/tests/test_mod_form_art.py <tree>
The mod's bot (medachange form 1) is the player's, by key in the ruleset's start team; in battle 5 --medachange 0@F
asks for the form as choosing Medachange on the MF cross does (the game carries it out at the bot's Charge MF, which
the A presses pick). Without art the form is the game's; with bots/starfinch/art/form_legs_0.png all in
colour 1 of the form's legs (read from --rig-dump), the battle's frames have more of that colour. A piece of the form
of the wrong size, and form art on a bot with no medachange, are refused."""
import json
import shutil
import struct
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path

AT, MC_AT, FRAMES = 800, 1100, 4600


def png(path, w, h, rgba):
    raw = b"".join(b"\0" + bytes(rgba) * w for _ in range(h))
    chunk = lambda t, d: struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)) +
                     chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))


def bmp_count(path, rgb):
    b = path.read_bytes()
    off = struct.unpack_from("<I", b, 10)[0]
    w, h = struct.unpack_from("<ii", b, 18)
    step = struct.unpack_from("<H", b, 28)[0] // 8
    stride = (w * step + 3) & ~3
    n = 0
    for y in range(abs(h)):
        row = off + y * stride
        for x in range(w):
            i = row + x * step
            if (b[i + 2] >> 3, b[i + 1] >> 3, b[i] >> 3) == (rgb[0] >> 3, rgb[1] >> 3, rgb[2] >> 3):  # 5 bits, as the GBA
                n += 1
    return n


def make_mod(root, medachange=True):
    mod = root / "fa_mod"
    (mod / "bots").mkdir(parents=True)
    (mod / "battles").mkdir()
    (mod / "manifest.json").write_text(json.dumps({
        "id": "fa_mod", "name": "Form art", "version": "1.0", "api": 1,
        "rulesets": [{"key": "fa", "base": "none", "name": {"en-US": "FA"}, "description": {"en-US": "Form art"},
                      "start": {"map": {"area": 2, "x": 3, "y": 3}, "player_name": "Tester",
                                "team": [{"bot": "starfinch", "medal": 1}]}}]}), encoding="utf-8")
    bot = {"base": 1, "names": {"en-US": {"bot": "Starfinch", "head": "Star Head", "right_arm": "Star Arm",
                                          "left_arm": "Star Arm", "legs": "Star Legs"}},
           # armour to last until it acts: a broken part cancels the Medachange (bot_can_medachange)
           "parts": {k: {"stats": {"armor": 250}} for k in ("head", "right_arm", "left_arm", "legs")}}
    if medachange:
        bot["medachange"] = {"form": 1}
    (mod / "bots/starfinch.json").write_text(json.dumps(bot), encoding="utf-8")
    (mod / "battles/005.json").write_text(json.dumps({"opponents": [{"bot": 43, "level": 5}]}),
                                          encoding="utf-8")
    return mod


def check(exe, mod):
    r = subprocess.run([str(exe), "--mod-check", str(mod)], cwd=exe.parent, capture_output=True, text=True,
                       encoding="utf-8", errors="replace", timeout=120)
    return r.returncode, r.stdout + r.stderr


def battle(exe, tmp, tag, mods_dir):
    slots, shots = tmp / f"slots_{tag}", tmp / f"shots_{tag}"
    slots.mkdir()
    shots.mkdir()
    keys = tmp / f"k_{tag}.txt"
    # A through the opening; then the ring to the MF cross (right), open it and confirm its first item: with the gauge
    # full (--medachange) that item is Medachange (robattle_command_commit)
    keys.write_text("".join(f"{f} {k:x}\n{f + 6} 0\n" for f, k in
                            ((1100, 1), (1150, 1), (1400, 0x10), (1450, 1), (1600, 1),
                             *((f, 1) for f in range(2700, FRAMES - 100, 60)))))  # then attacks: the form close up
    r = subprocess.run([str(exe), "--hidden", "--mute", "--slots", str(slots) + "/", "--mods", str(mods_dir),
                        "--playtest", "mod:fa_mod:fa@2,3,3", "--battle", f"5@{AT}", "--medachange", f"0@{MC_AT}",
                        "--keys", str(keys), "--frames", str(FRAMES), "--shot-every", "100", str(shots / "s")],
                       cwd=exe.parent, capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=600)
    return r, sorted(shots.glob("s_*.bmp"))


def main(tree):
    tree = Path(tree).resolve()
    exe = tree / "build_native/medabots.exe"
    tmp = Path(tempfile.mkdtemp(prefix="mb_formart_"))
    try:
        rig = tmp / "form1.json"
        subprocess.run([str(exe), "--rig-dump", "2002,2002,2002,2002", str(rig)], cwd=exe.parent, capture_output=True,
                       timeout=120)
        d = json.loads(rig.read_text())
        legs0 = d["lists"][3][0]
        mold = d["navi" if legs0["navi"] else "core"][str(legs0["node"])]
        div = mold["div"]
        h = mold["h"] // (div & 15) if (div & 15) > 1 else mold["h"]
        w = mold["w"] // (div >> 4) if (div >> 4) > 1 else mold["w"]
        keys = [f"{'navi' if e['navi'] else 'core'}/{e['node']}/{e['frame']}" for e in d["lists"][3]]
        pal = next(d["palettes"][k] for k in keys if k in d["palettes"])  # the legs' colours (the engine's check)
        c = pal[1]
        rgb = ((c & 31) << 3, (c >> 5 & 31) << 3, (c >> 10 & 31) << 3)

        # refused: a wrong size; form art with no medachange
        m = make_mod(tmp / "bad_size")
        png(m / "bots/starfinch/art/form_legs_0.png", 8, 8, (*rgb, 255))
        rc, txt = check(exe, m)
        if not rc or f"must be {w}x{h}" not in txt:
            return f"a wrong-size form piece: rc {rc}, {txt[-300:]!r} (want 'must be {w}x{h}')"
        m = make_mod(tmp / "bad_mc", medachange=False)
        png(m / "bots/starfinch/art/form_legs_0.png", w, h, (*rgb, 255))
        rc, txt = check(exe, m)
        if not rc or "has no medachange" not in txt:
            return f"form art without medachange: rc {rc}, {txt[-300:]!r}"

        counts = {}
        for tag, art in (("plain", False), ("art", True)):
            m = make_mod(tmp / tag)
            if art:
                png(m / "bots/starfinch/art/form_legs_0.png", w, h, (*rgb, 255))
            rc, txt = check(exe, m)
            if rc or "medachange: form 1" not in txt:
                return f"{tag}: --mod-check rc {rc}, {txt[-300:]!r}"
            r, shots = battle(exe, tmp, tag, m.parent)
            if r.returncode or "Medachange asked for battle bot 0" not in r.stderr or not shots:
                return f"{tag}: exit {r.returncode}, {len(shots)} shots\n{r.stderr[-600:]}"
            counts[tag] = max(bmp_count(s, rgb) for s in shots)
        if counts["art"] < counts["plain"] + (w * h) // 4:
            return f"the form's own picture: {counts['plain']} -> {counts['art']} pixels of #{bytes(rgb).hex()} ({w}x{h} piece)"
        print(f"form 1 legs piece 0 ({w}x{h}): {counts['plain']} -> {counts['art']} pixels of its colour 1; "
              f"2 wrong ones refused")
        return None
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    err = main(sys.argv[1])
    print("FAIL: " + err if err else "PASS")
    sys.exit(1 if err else 0)
