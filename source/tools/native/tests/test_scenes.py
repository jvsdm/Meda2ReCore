"""Scenes in Lua, Task 3: a mod's scene runs in place of a game script, its commands carried out by the game's own C.

Usage: py -3.12 tools/native/tests/test_scenes.py <tree>   (wide_test/veh.sav and kboot.txt next to the tree, as
test_wide_vehicle.py: the save stands in the field at frame ~4000).

--run-script ID@FRAME starts script ID at that frame (as talking to someone does); --script-log FILE writes each byte
the engine reads (script id, read position, byte); --scene-test DIR loads DIR/main.lua (and DIR/messages.txt) as a
mod. A presses close the message boxes. Checked, with the fixtures of tests/scenes:
  s2       the game's script 2 as a scene: the same bytes read, the same last frame;
  s3       script 3 (a Switch_Event_Counter) with the counter read in Lua: the same bytes but the switch's, same frame;
  text     s:say("hello") reads a mod line: Show_Message_A with the mod's bank byte (F0), then End;
  err      an error after the first command: the scene ends with End, the error named with its line;
  flag_on / flag_off   s:set_flag then s:flag: the message of the branch the flag picks;
  warp     s:warp(24, 5, 4, "south"): Warp_A 24 0 0 5 4, Player_Face_Direction south, and the --dump's area 24;
  bad_warp s:warp(70000, ...): the scene ends, "area must be 0-65534" named;
  name     s:name_entry(): Run_Scene_Command_00 (0x71), the command scene 205 opens the name entry with;
  ask_yes / ask_no   s:ask() after a game line: Yes_or_No_Box, then the line of the answer (A = yes, B = no);
  battle   s:battle(51): Start_Battle 51 1 0;  wide_battle  s:battle(300): the port's Robattle 0x89, 2-byte battle;
  bad_battle  s:battle(70000): the scene ends, "the battle" named."""
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent / "scenes"
START = 4100
A_AT = (4300, 4500, 4700, 4900)
END = 5200


def run(exe, tmp, wt, name, script, scene=None, dump=None, presses=None):
    keys = [ln for ln in (wt / "kboot.txt").read_text().split("\n") if len(ln.split()) == 2]
    for f, k in (presses or [(f, 1) for f in A_AT]):
        keys += [f"{f} {k}", f"{f + 6} 0"]
    (tmp / "k.txt").write_text("\n".join(keys) + "\n")
    shutil.copy(wt / "veh.sav", tmp / "v.sav")
    log = tmp / f"{name}.log"
    shot = tmp / f"{name}.bmp"
    args = [str(exe), "--hidden", "--mute", "--save", str(tmp / "v.sav"), "--mods", str(tmp / "nm"), "--keys",
            str(tmp / "k.txt"), "--frames", str(END), "--scale", "1", "--shot", str(shot),
            "--run-script", f"{script}@{START}", "--script-log", str(log)]
    if scene:
        args += ["--scene-test", str(HERE / scene)]
    if dump:
        args += ["--dump", str(dump)]
    r = subprocess.run(args, cwd=exe.parent, capture_output=True, text=True, encoding="utf-8", errors="replace",
                       timeout=600)
    data = [ln.split() for ln in log.read_text().splitlines()] if log.exists() else []
    return r, [int(b, 16) for _, _, b in data], shot.read_bytes() if shot.exists() else b""


def main(tree):
    tree = Path(tree).resolve()
    exe = tree / "build_native/medabots.exe"
    wt = exe.parents[2] / "wide_test"
    tmp = Path(tempfile.mkdtemp(prefix="mb_scene_"))
    try:
        (tmp / "nm").mkdir()
        r, orig2, shot2 = run(exe, tmp, wt, "o2", 2)
        if not orig2 or orig2[-1] != 0x06:
            return f"script 2 did not run to its End: {orig2[:16]} {r.stderr[-300:]}"
        r, sc2, sshot2 = run(exe, tmp, wt, "s2", 2, "s2")
        if sc2 != orig2:
            return f"s2: bytes {bytes(sc2).hex(' ')} != the game's {bytes(orig2).hex(' ')}\n{r.stderr[-300:]}"
        if sshot2 != shot2:
            return "s2: the last frame differs from the game's script"
        r, orig3, shot3 = run(exe, tmp, wt, "o3", 3)
        r, sc3, sshot3 = run(exe, tmp, wt, "s3", 3, "s3")
        # the switch reads its opcode and the one table entry the counter picks, then jumps
        if orig3[:1] != [0x2F] or sc3 != orig3[2:]:
            return f"s3: bytes {bytes(sc3).hex(' ')} != the game's after the switch {bytes(orig3).hex(' ')}"
        if sshot3 != shot3:
            return "s3: the last frame differs from the game's script"
        r, txt, _ = run(exe, tmp, wt, "text", 2, "text")
        if txt != [0x01, 0xF0, 0x00, 0x00, 0x06]:
            return f"text: bytes {bytes(txt).hex(' ')}, expected 01 f0 00 00 06\n{r.stderr[-300:]}"
        r, err, _ = run(exe, tmp, wt, "err", 2, "err")
        if err != [0x01, 0x02, 0x00, 0x33, 0x06] or "main.lua:4:" not in r.stderr or "boom" not in r.stderr:
            return f"err: bytes {bytes(err).hex(' ')}, stderr {r.stderr[-300:]!r}"
        for name, text in (("r_msg", "command 0x01"), ("r_race", "command 0x78"), ("r_yesno", "command 0x31"),
                           ("r_game_id", "no line 60000 in bank 0")):
            r, rb, _ = run(exe, tmp, wt, name, 2, name)
            if rb != [0x01, 0x02, 0x00, 0x33, 0x06] or text not in r.stderr:
                return f"{name}: bytes {bytes(rb).hex(' ')}, stderr {r.stderr[-300:]!r} (want {text!r})"
        for name, want in (("flag_on", 44), ("flag_off", 51)):
            r, fl, _ = run(exe, tmp, wt, name, 2, name)
            if fl != [0x01, 0x02, 0x00, want, 0x06]:
                return f"{name}: bytes {bytes(fl).hex(' ')}, expected message id {want}\n{r.stderr[-300:]}"
        r, wb, _ = run(exe, tmp, wt, "warp", 2, "warp", tmp / "warp.bin")
        m = re.search(rb"area=(\d+)", (tmp / "warp.bin").read_bytes()[:200]) if (tmp / "warp.bin").exists() else None
        if wb[:8] != [0x0B, 24, 0, 0, 5, 4, 0x0D, 1] or not m or int(m.group(1)) != 24:
            return f"warp: bytes {bytes(wb).hex(' ')}, area {m and m.group(1)}\n{r.stderr[-300:]}"
        r, bw, _ = run(exe, tmp, wt, "bad_warp", 2, "bad_warp")
        if bw != [0x01, 0x02, 0x00, 0x33, 0x06] or "area must be 0-65534" not in r.stderr:
            return f"bad_warp: bytes {bytes(bw).hex(' ')}, stderr {r.stderr[-300:]!r}"
        r, nb, _ = run(exe, tmp, wt, "name", 2, "name")
        if nb[:1] != [0x71] or "error" in r.stderr.lower():
            return f"name: bytes {bytes(nb).hex(' ')}, stderr {r.stderr[-300:]!r}"
        msg = [0x01, 0x02, 0x00]
        r, ay, _ = run(exe, tmp, wt, "ask_yes", 2, "ask_yes")
        if ay != msg + [150, 0x31, 0x10] + msg + [44, 0x06]:
            return f"ask_yes: bytes {bytes(ay).hex(' ')}\n{r.stderr[-300:]}"
        r, an, _ = run(exe, tmp, wt, "ask_no", 2, "ask_no", presses=[(4300, 1), (4500, 2), (4700, 1), (4900, 1)])
        if an != msg + [150, 0x31, 0x10] + msg + [51, 0x06]:
            return f"ask_no: bytes {bytes(an).hex(' ')}\n{r.stderr[-300:]}"
        r, bt, _ = run(exe, tmp, wt, "battle", 2, "battle")
        if bt[:4] != [0x33, 51, 1, 0]:
            return f"battle: bytes {bytes(bt).hex(' ')}\n{r.stderr[-300:]}"
        r, wb, _ = run(exe, tmp, wt, "wide_battle", 2, "wide_battle")
        if wb[:5] != [0x89, 1, 0x2C, 1, 0]:
            return f"wide_battle: bytes {bytes(wb).hex(' ')}\n{r.stderr[-300:]}"
        r, bb, _ = run(exe, tmp, wt, "bad_battle", 2, "bad_battle")
        if bb != msg + [51, 0x06] or "the battle must be" not in r.stderr:
            return f"bad_battle: bytes {bytes(bb).hex(' ')}, stderr {r.stderr[-300:]!r}"
        print("ok: s2 and s3 as the game's, mod text, error, refused commands, flag, warp, name entry, ask, battle (and past 255)")
        return None
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    err = main(sys.argv[1])
    if err:
        print("FAIL:", err)
        sys.exit(1)
