"""Scenes in Lua, Task 2: medabots.exe --text-encode FILE encodes a mod's line as the game's text codes, the same
bytes ../Medabots/tools/text_build.py writes for the project's own lines (| new line, || new box, <FB 00 44 00> raw
bytes, FF 00 at the end); a character the font does not have is an error naming it.

Usage: py -3.12 tools/native/tests/test_mod_text.py <tree>"""
import os
import subprocess
import sys
import tempfile
from pathlib import Path

MEDABOTS = Path(os.environ.get("MEDABOTS_DIR", Path(__file__).resolve().parents[4] / "Medabots"))
sys.path.insert(0, str(MEDABOTS / "tools"))
from text_build import encode  # noqa: E402

LINES = [
    "Hello there!",
    "Line one|line two",
    "Box one||box two",
    "<FB 00 44 00>Dr. Aki: hi",
    "Olá, você está bem? Ação!",
    "It costs $100.",
]


def run(exe, text):
    with tempfile.TemporaryDirectory() as tmp:
        f = Path(tmp) / "line.txt"
        f.write_text(text, encoding="utf-8")
        r = subprocess.run([str(exe), "--hidden", "--mute", "--frames", "1", "--text-encode", str(f)],
                           cwd=exe.parent, capture_output=True, text=True, encoding="utf-8", errors="replace",
                           timeout=60)
    return r.returncode, r.stdout.strip(), (r.stdout + r.stderr).strip()


def main(tree):
    exe = Path(tree).resolve() / "build_native/medabots.exe"
    for line in LINES:
        code, out, _ = run(exe, line)
        want = encode(line).hex(" ").upper()
        if code != 0 or out != want:
            return f"{line!r}: exit {code}, got {out[-200:]!r}; expected {want!r}"
    code, _, out = run(exe, "Star ★")
    if code != 1 or '"★" is not in the game\'s font' not in out:
        return f"bad character: exit {code}, output {out[-200:]!r}"
    print(f"ok: {len(LINES)} lines + 1 error")
    return None


if __name__ == "__main__":
    err = main(sys.argv[1])
    if err:
        print("FAIL:", err)
        sys.exit(1)
