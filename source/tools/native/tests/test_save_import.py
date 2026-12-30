"""The first-run screen's IMPORT SAVE finds the save inside the file (platform/pc/port_save.c, port_save_find): the plain
8 KB and 64 KB files, and what emulators put around them (128 KB with the save first, 136 KB with the
EEPROM after a Flash; .srm). What is not a save is refused. (Issue 1: a 128 KB save of Expanded beta 5 was refused by its size.)
Usage: test_save_import.py <tree>"""
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from test_first_run import ROKUSHO_US, package, run  # noqa: E402


def main(tree):
    tree = Path(tree).resolve()
    tmp = Path(tempfile.mkdtemp(prefix="mb_import_"))
    try:
        exe = package(tree, tmp / "a")
        old = (tree.parent / "wide_test/t.sav").read_bytes()
        subprocess.run([str(exe), "--save-convert", str(tree.parent / "wide_test/t.sav"), str(tmp / "big.bin")],
                       cwd=exe.parent, capture_output=True, timeout=60)
        big = (tmp / "big.bin").read_bytes()
        if len(old) != 0x2000 or len(big) != 0x10000:
            return f"the test's saves: {len(old)} and {len(big)} bytes"
        files = [("plain.sav", old, old), ("ra_ff.srm", old.ljust(0x20000, b"\xff"), old),
                 ("ra_00.sav", old.ljust(0x20000, b"\0"), old), ("vba.srm", b"\xff" * 0x20000 + old, old),
                 ("rtc.sav", old + bytes(16), old), ("big.sav", big, big), ("big_128k.sav", big.ljust(0x20000, b"\xff"), big),
                 ("slot.sav", big + b"\xff" * 0x9000, big + b"\xff" * 0x9000),
                 ("junk8.sav", bytes(0x2000), None), ("junk128.sav", b"\xff" * 0x20000, None), ("short.sav", old[:4096], None)]
        lines = [f"drop {ROKUSHO_US}"]
        for name, data, _ in files:
            (tmp / name).write_bytes(data)
            lines.append(f"{'drop' if name in ('ra_ff.srm', 'plain.sav') else 'save'} {tmp / name}")
        r = run(exe, lines + ["quit"], tmp=tmp)
        got = [p.read_bytes() for p in sorted((exe.parent / "saves").glob("slot*.sav"))]
        want = [(n, w) for n, _, w in files if w]
        bad = [n for (n, w), g in zip(want, got) if g != w]
        if len(got) != len(want) or bad:
            return f"{len(got)} saves brought in, expected {len(want)}; not the save: {bad}; {r.stderr[-200:]}"
        # a slot file that is the emulator's whole 128 KB (put there by hand) opens as its save
        (tmp / "s").mkdir()
        (tmp / "s/x.sav").write_bytes(files[1][1])
        subprocess.run([str(exe), "--save-convert", str(tmp / "s/x.sav"), str(tmp / "s/x.bin")], cwd=exe.parent,
                       capture_output=True, timeout=60)
        if not (tmp / "s/x.bin").exists() or (tmp / "s/x.bin").read_bytes() != big:
            return "a 128 KB file does not open as its save"
        print(f"{len(want)} kinds of file brought in, {len(files) - len(want)} refused")
        return None
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    err = main(sys.argv[1])
    print("FAIL: " + err if err else "PASS")
    sys.exit(1 if err else 0)
