"""The PC's instant text (text_speed = 3): one A turns one page, not every page left.

Usage: py -3.12 tools/native/tests/test_text_pages.py <tree>   (wide_test/veh.sav and kboot.txt next to it).
scene_mods/p_pages replaces scene 205 with a mod line of three boxes and no portraits (the game's lines change the
portrait after each box, which stopped the print by chance), then a line of the game. One A press on the first
box: the scene must still be on its first command (the mod line) 40 frames later. Two A presses: the last page
shows and waits for its own A (the press that turned to it does not also end the line)."""
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
START, PRESS, END = 4100, 4300, 4340


def main(tree):
    return run(tree, [PRESS], "one A ended the three-box mod line") or \
        run(tree, [PRESS, PRESS + 60], "the A that turned to the last page also ended the line")


def run(tree, presses, what):
    exe = Path(tree).resolve() / "build_native/medabots.exe"
    wt = exe.parents[2] / "wide_test"
    tmp = Path(tempfile.mkdtemp(prefix="mb_pages_"))
    try:
        shutil.copytree(HERE / "scene_mods/p_pages", tmp / "m/p_pages")
        keys = [ln for ln in (wt / "kboot.txt").read_text().split("\n") if len(ln.split()) == 2]
        keys += ["2606 0"] + [f"{a} {k}" for p in presses for a, k in ((p, 1), (p + 6, 0))]  # boot's A let go
        (tmp / "k.txt").write_text("\n".join(keys) + "\n")
        (tmp / "o.ini").write_text("text_speed = 3\nhd_text = 0\n")
        shutil.copy(wt / "veh.sav", tmp / "v.sav")
        log = tmp / "s.log"
        r = subprocess.run([str(exe), "--hidden", "--mute", "--save", str(tmp / "v.sav"), "--mods", str(tmp / "m"),
                            "--options", str(tmp / "o.ini"), "--keys", str(tmp / "k.txt"), "--frames", str(presses[-1] + 40),
                            "--lang", "en-US", "--ruleset", "custom", "--script-log", str(log),
                            "--run-script", f"205@{START}"],
                           cwd=exe.parent, capture_output=True, text=True, encoding="utf-8", errors="replace",
                           timeout=600)
        if r.returncode or not log.exists():
            return f"run: exit {r.returncode}\n{r.stderr[-300:]}"
        b = [int(x.split()[2], 16) for x in log.read_text().splitlines()]
        if b[:2] != [0x01, 0xF0]:
            return f"the scene did not start with the mod line: {bytes(b).hex(' ')}"
        if len(b) > 4:
            return f"{what} (the scene read on: {bytes(b).hex(' ')})"
        print(f"{len(presses)} A at instant speed: the mod line is still on (page {len(presses) + 1} of 3)")
        return None
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    err = main(sys.argv[1])
    print("FAIL: " + err if err else "PASS")
    sys.exit(1 if err else 0)
