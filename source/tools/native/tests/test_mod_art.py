"""A mod bot's own art (docs/MODS.md, Art): bots/<key>/art/head_0.png painted all in the bot's colour 1 (#FF00FF in
tests/mods/ok_basic) shows in the Medaparts list's Medabot art, more of that colour than without it; a piece of the
wrong size, a colour not among the bot's 16, a name that is no part and a piece the base does not have are refused by
--mod-check. Usage: test_mod_art.py <tree>"""
import re
import shutil
import subprocess
import sys
import tempfile
import zlib
import struct
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import test_save_convert as T  # noqa: E402  (flags)
from test_mod_palette import FIX, KEYS, FRAMES, magenta  # noqa: E402


def png(path, w, h, rgba):
    """A PNG of w x h, every pixel rgba."""
    raw = b"".join(b"\0" + bytes(rgba) * w for _ in range(h))
    chunk = lambda t, d: struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)) +
                     chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))


def check(exe, mod):
    r = subprocess.run([str(exe), "--mod-check", str(mod)], cwd=exe.parent, capture_output=True, text=True,
                       encoding="utf-8", errors="replace", timeout=300)
    return r.returncode, r.stdout + r.stderr


def main(tree):
    tree = Path(tree).resolve()
    first = int(T.flags(tree)["NUM_GAME_MEDABOTS"])
    exe = tree / "build_native/medabots.exe"
    tmp = Path(tempfile.mkdtemp(prefix="mb_art_"))
    try:
        def mod(name):
            m = tmp / name / "ok_basic"
            shutil.copytree(FIX / "ok_basic", m)
            return m

        # the piece's size, from the refusal of a 3x3 one
        m = mod("size")
        png(m / "bots/test_bot/art/head_0.png", 3, 3, (255, 0, 255, 255))
        rc, txt = check(exe, m)
        size = re.search(r"head_0\.png: must be (\d+)x(\d+)", txt)
        if not rc or not size:
            return f"a 3x3 head_0: rc {rc}, {txt[-300:]!r}"
        w, h = int(size[1]), int(size[2])
        for name, file, wh, colour, want in (
                ("colour", "head_0.png", (w, h), (1, 2, 3, 255), "not one of the bot's 16 colours"),
                ("part", "arm_0.png", (w, h), (255, 0, 255, 255), "the name is <part>_<n>.png"),
                ("piece", "head_9.png", (w, h), (255, 0, 255, 255), "the base's head has")):
            m = mod(name)
            png(m / "bots/test_bot/art" / file, *wh, colour)
            rc, txt = check(exe, m)
            if not rc or want not in txt:
                return f"{name}: rc {rc}, {txt[-300:]!r} (want {want!r})"
        m = mod("ok")
        png(m / "bots/test_bot/art/head_0.png", w, h, (255, 0, 255, 255))
        rc, txt = check(exe, m)
        if rc:
            return f"a {w}x{h} head_0 in colour 1 refused: {txt[-300:]!r}"
        got = {}
        kf = tmp / "k.txt"
        kf.write_text("".join(f"{a} {b:x}\n" for a, b in KEYS))
        for tag, md in (("plain", FIX), ("art", m.parent)):
            sav, shot = tmp / f"{tag}.sav", tmp / f"{tag}.bmp"
            shutil.copy(tree.parent / "wide_test/t.sav", sav)
            mods = tmp / f"mods_{tag}"
            shutil.copytree(md / "ok_basic", mods / "ok_basic")
            r = subprocess.run([str(exe), "--hidden", "--mute", "--save", str(sav), "--ruleset", "custom", "--mods",
                                str(mods), "--keys", str(kf), "--give-part", f"{first}@3000", "--frames", str(FRAMES),
                                "--shot", str(shot)], cwd=exe.parent, capture_output=True, text=True, timeout=600)
            if r.returncode or not shot.exists():
                return f"run {tag}: exit {r.returncode}, no shot"
            got[tag] = magenta(shot)
        if got["art"] < got["plain"] + w * h // 2:
            return f"the art's colour: {got['art']} pixels with the art, {got['plain']} without ({w}x{h} piece)"
        print(f"head_0 {w}x{h}: {got['plain']} -> {got['art']} pixels of colour 1; 4 wrong pieces refused")
        return None
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    err = main(sys.argv[1])
    print("FAIL: " + err if err else "PASS")
    sys.exit(1 if err else 0)
