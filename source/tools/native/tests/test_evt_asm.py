"""Map scripts in text (.evt), the exe's assembler (platform/pc/port_evt.c): medabots.exe --evt-asm DIR OUT assembles
every .evt of DIR with DIR/_opcodes.json, and the bytes must be the ones ../Medabots/tools/events_text.py's asm()
writes:
- every .evt of the Medabots data/events (the game's scripts in text);
- every draft of the M1 remake (../Medabots-Remake/data/events_draft, the m1core mod's scripts), if present;
- bank=mod becomes the byte 0xE0 here (the mod's numbered lines);
- a broken file names the file and the line: an unknown command, a label that does not exist, a short jump out of
  range, an argument out of order.
No game data in the repository: the scripts are read from the sibling folders at run time.

Usage: py -3.12 tools/native/tests/test_evt_asm.py <tree>"""
import json
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

MEDABOTS = Path(os.environ.get("MEDABOTS_DIR", Path(__file__).resolve().parents[4] / "Medabots"))
REMAKE = MEDABOTS.parent / "Medabots-Remake"
sys.path.insert(0, str(MEDABOTS / "tools"))
from events_text import asm, load_ops  # noqa: E402

EVENTS = MEDABOTS / "data/events"
BROKEN = [
    ("Not_A_Command 1\n", "x.evt:1: unknown command Not_A_Command"),
    ("End\nRelative_Long_Jump jump=@nowhere\n", "x.evt:2: label nowhere does not exist"),
    ("L:\n" + "End\n" * 300 + "Yes_or_No_Box jump=@L\n", "x.evt:302: short jump out of range (-301); use Relative_Long_Jump"),
    ("Show_Message_A id=1, bank=0\n", "x.evt:1: argument id out of order (expected bank)"),
    ("Show_Message_A bank=0\n", "x.evt:1: Show_Message_A needs 2 arguments, got 1"),
]


def exe_asm(exe, src, out):
    out.mkdir(parents=True, exist_ok=True)
    r = subprocess.run([str(exe), "--evt-asm", str(src), str(out)], cwd=exe.parent, capture_output=True, text=True,
                       encoding="utf-8", errors="replace", timeout=600)
    return r.stdout.strip()


def compare(exe, src, tmp, tag, ops, by_name):
    out = tmp / f"out_{tag}"
    msg = exe_asm(exe, src, out)
    if not msg.startswith("ok"):
        return f"{tag}: the exe said {msg!r}"
    bad, n = [], 0
    for evt in sorted(src.glob("*.evt")):
        want = asm(evt.read_text(encoding="utf-8"), ops, by_name, evt.name)
        got = (out / (evt.stem + ".bin")).read_bytes()
        n += 1
        if got != want:
            k = next((i for i in range(min(len(got), len(want))) if got[i] != want[i]), min(len(got), len(want)))
            bad.append(f"{evt.name} differs at byte {k} (exe {len(got)} B, Python {len(want)} B)")
    if bad:
        return f"{tag}: {len(bad)} of {n} differ: " + "; ".join(bad[:5])
    print(f"  {tag}: {n} scripts, the same bytes")
    return None


def main(tree):
    exe = Path(tree).resolve() / "build_native/medabots.exe"
    ops, by_name = load_ops(EVENTS)
    fails = []
    with tempfile.TemporaryDirectory() as t:
        tmp = Path(t)
        e = compare(exe, EVENTS, tmp, "data/events", ops, by_name)
        if e:
            fails.append(e)
        drafts = REMAKE / "data/events_draft"
        if drafts.exists():
            d = tmp / "drafts"
            d.mkdir()
            for f in drafts.glob("*.evt"):
                shutil.copy2(f, d / f.name)
            shutil.copy2(EVENTS / "_opcodes.json", d / "_opcodes.json")
            e = compare(exe, d, tmp, "remake drafts", ops, by_name)
            if e:
                fails.append(e)
        else:
            print("  (no Medabots-Remake: the drafts skipped)")
        m = tmp / "mod"
        m.mkdir()
        shutil.copy2(EVENTS / "_opcodes.json", m / "_opcodes.json")
        (m / "0001.evt").write_text("Show_Message_A bank=mod, id=7\nEnd\n", encoding="utf-8")
        msg = exe_asm(exe, m, tmp / "out_mod")
        got = (tmp / "out_mod/0001.bin").read_bytes() if msg.startswith("ok") else b""
        want = bytes([by_name["Show_Message_A"], 0xE0, 0, 7, by_name["End"]])
        if got != want:
            fails.append(f"bank=mod: {got.hex()} ({msg}), expected {want.hex()}")
        # a table of other names (the Studio's): the switch and the warps known by opcode, branches by type
        # Label / Label16, TextBank the raw byte (and "mod"), "@0x0005" a position in the script
        o = tmp / "other"
        o.mkdir()
        (o / "_opcodes.json").write_text(json.dumps({"opcodes": {
            "0x01": {"name": "message", "args": [{"name": "bank", "type": "TextBank"}, {"name": "id", "type": "Short"}]},
            "0x06": {"name": "end", "args": []},
            "0x0B": {"name": "warp", "args": [{"name": "area", "type": "Byte"}, {"name": "c0", "type": "Byte"},
                                               {"name": "c1", "type": "Byte"}, {"name": "x", "type": "Byte"},
                                               {"name": "y", "type": "Byte"}]},
            "0x2F": {"name": "switch_event_counter", "args": []},
            "0x30": {"name": "jump", "args": [{"name": "to", "type": "Label16"}]},
            "0x31": {"name": "yes_no", "args": [{"name": "no", "type": "Label"}]},
        }}), encoding="utf-8")
        (o / "0002.evt").write_text(
            "switch_event_counter @a, @b\na:\nmessage 2, 300\nyes_no @b\nmessage mod, 1\njump @0x0003\n"
            "b:\nwarp 300, 0, 0, 4, 5\nend\n", encoding="utf-8")
        msg = exe_asm(exe, o, tmp / "out_other")
        got = (tmp / "out_other/0002.bin").read_bytes() if msg.startswith("ok") else b""
        want = bytes([0x2F, 2, 15, 0x01, 2, 1, 44, 0x31, 8, 0x01, 0xE0, 0, 1, 0x30, 0xFF, 0xF5,
                      0x0B, 44, 0xFE, 1, 4, 5, 0x06])
        if got != want:
            fails.append(f"other names: {got.hex()} ({msg}), expected {want.hex()}")
        for i, (text, err) in enumerate(BROKEN):
            b = tmp / f"broken{i}"
            b.mkdir()
            shutil.copy2(EVENTS / "_opcodes.json", b / "_opcodes.json")
            (b / "x.evt").write_text(text, encoding="utf-8")
            msg = exe_asm(exe, b, tmp / f"out_b{i}")
            if msg != f"error: {err}":
                fails.append(f"broken {i}: {msg!r}, expected 'error: {err}'")
    if fails:
        print("FAIL:\n  " + "\n  ".join(fails))
        return 1
    print("ok: the exe assembles every .evt as events_text.py; bank=mod; a table of other names; errors name the file and line")
    print("PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1] if len(sys.argv) > 1 else "."))
