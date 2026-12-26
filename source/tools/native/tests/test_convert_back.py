"""Mods, Task 10: the way back, the Native's 64 KB save -> the Expanded's 8 KB EEPROM save (tools/native/save_to_8k.py).

Usage: py -3.12 tools/native/tests/test_convert_back.py <tree>   (a tree built with --big-save; wide_test/t.sav next
to it, an 8 KB save of the same bot list).
t.sav -> the port's own conversion (--save-convert) -> 64 KB; one part of the first mod slot (NUM_GAME_MEDABOTS) put in
its inventory; save_to_8k.py -> 8 KB. The 8 KB save's SaveData equals t.sav's byte for byte (the mod part dropped)
and the tool says it dropped a mod part."""
import shutil
import subprocess
import struct
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import test_save_convert as T  # noqa: E402  (flags, MEDABOTS)

sys.path.insert(0, str(T.MEDABOTS / "tools"))
import save_convert as SC  # noqa: E402


def main(tree):
    tree = Path(tree).resolve()
    first = int(T.flags(tree)["NUM_GAME_MEDABOTS"])
    exe = tree / "build_native/medabots.exe"
    tmp = Path(tempfile.mkdtemp(prefix="mb_back_"))
    try:
        a, big, back = tmp / "a.sav", tmp / "big.sav", tmp / "back.sav"
        shutil.copy(tree.parent / "wide_test/t.sav", a)
        r = subprocess.run([str(exe), "--hidden", "--mute", "--frames", "1", "--save-convert", str(a), str(big)],
                           cwd=exe.parent, capture_output=True, text=True, timeout=120)
        if r.returncode or not big.exists():
            return f"--save-convert: exit {r.returncode}"
        b = bytearray(big.read_bytes())
        i = SC.INV_A + 2 * first  # kind 0 (head), id first: count
        b[i] = 1
        struct.pack_into("<H", b, SC.CHECKSUM, SC.checksum(b, first, True))
        big.write_bytes(bytes(b))
        r = subprocess.run([sys.executable, str(HERE.parent / "save_to_8k.py"), str(big), "--tree", str(tree), "--out",
                            str(back)], capture_output=True, text=True, timeout=120)
        if r.returncode or not back.exists():
            return f"save_to_8k.py: exit {r.returncode}\n{r.stdout}{r.stderr}"
        if "mod" not in r.stdout.lower():
            return f"save_to_8k.py did not say it dropped the mod part:\n{r.stdout}"
        n = SC.size_of(first)
        old, new = SC.read_save(str(a), False)[:n], SC.read_save(str(back), False)[:n]
        if old != new:
            diff = [k for k in range(n) if old[k] != new[k]]
            return f"8 KB -> 64 KB -> 8 KB differs at {len(diff)} bytes, first {[hex(k) for k in diff[:8]]}"
        print(f"t.sav -> 64 KB (+ a mod part) -> 8 KB: SaveData identical ({n:#x} bytes), the mod part dropped with a note")
        return None
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    err = main(sys.argv[1])
    print("FAIL: " + err if err else "PASS")
    sys.exit(1 if err else 0)
