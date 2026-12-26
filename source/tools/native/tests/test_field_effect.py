"""A map script's Show_Effect plays the effect it names (src/field/scene_3d.c), not another one.

Usage: py -3.12 tools/native/tests/test_field_effect.py <tree>   (wide_test/t.sav and kboot.txt next to it).
The lab guard's kick (script 200, area 24: Show_Effect effect_id=21 at Ikki): field_effect_start keeps the id in
gFieldEffect.flags and field_effect_run reads it through struct SeqState, an overlay of the same memory. On the PC
(32-bit MinGW) FieldEffectState's double origin was aligned to 8, moving every field after it 4 bytes from SeqState's,
so the run read another word as the flags and played effect 1 (a blue spark and a dust cloud) for every effect. Checked in a --dump
at frame AT, while the kick shows: the effect's palette (OBJ palette 13, palette RAM 0x3A0) is
gFieldEffectObjPalettes[21], and gFieldEffect's script index (offset 0xF8 as on the GBA) is 21."""
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import test_save_convert as T  # noqa: E402  (symbols)

AT = 3725     # the kick's star on screen (the script starts at 3600, A every 40 frames from 3700)
EFFECT = 21


def main(tree):
    tree = Path(tree).resolve()
    exe = tree / "build_native/medabots.exe"
    tmp = Path(tempfile.mkdtemp(prefix="mb_fx_"))
    try:
        keys = []
        for line in (tree.parent / "wide_test/kboot.txt").read_text().split("\n"):
            w = line.split()
            if len(w) == 2 and w[0].isdigit():
                keys.append(f"{w[0]} {w[1]}")
        keys += [f"{f} {1 if (f // 20) % 2 == 0 else 0:x}" for f in range(3700, AT + 20, 20)]
        (tmp / "k.txt").write_text("\n".join(keys) + "\n")
        shutil.copy(tree.parent / "wide_test/t.sav", tmp / "t.sav")
        (tmp / "no_mods").mkdir()
        dump = tmp / "x.dmp"
        r = subprocess.run([str(exe), "--hidden", "--mute", "--save", str(tmp / "t.sav"), "--mods", str(tmp / "no_mods"),
                            "--keys", str(tmp / "k.txt"), "--frames", str(AT), "--goto", "24,5,4@3400",
                            "--run-script", "200@3600", "--dump", str(dump)], cwd=exe.parent, capture_output=True,
                           text=True, timeout=600)
        if r.returncode or not dump.exists():
            return f"exit {r.returncode}, no dump\n{r.stderr[-400:]}"
        b = dump.read_bytes()
        body = b[b.index(b"\n", 8) + 1:]
        pal13 = body[0x400 + 0x3A0:0x400 + 0x3C0]
        iw = body[0x400 + 0x400 + 0x18000 + 0x400 + 0x40000:][:0x8000]
        sym = T.symbols(tree)
        fx = sym["gFieldEffect"] - 0x03000000
        effect_id = struct.unpack_from("<i", iw, fx + 0xF8)[0]
        rom = (tree / "medabots_rokusho.gba").read_bytes()
        ptr = struct.unpack_from("<I", rom, sym["gFieldEffectObjPalettes"] - 0x08000000 + 4 * EFFECT)[0] - 0x08000000
        if effect_id != EFFECT:
            return f"the kick runs effect {effect_id}, not {EFFECT}"
        if pal13 != rom[ptr:ptr + 0x20]:
            return f"OBJ palette 13 during the kick is not effect {EFFECT}'s ({pal13.hex()[:32]}...)"
        print(f"script 200's kick plays effect {EFFECT} with its palette")
        return None
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    err = main(sys.argv[1])
    print("FAIL: " + err if err else "PASS")
    sys.exit(1 if err else 0)
