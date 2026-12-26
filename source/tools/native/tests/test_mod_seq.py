"""A mod's own move scripts (docs/MODS.md, Moves): anim/seq/<name>.json, in the format of ../Medabots/data/anim/seq,
played by a part with "anim": "<name>" (or a game move by number).

Usage: py -3.12 tools/native/tests/test_mod_seq.py <tree>
--mod-check refuses broken scripts (an unknown command, a wrong operand count, a label that is not safe, a goto to a
label the script lacks, no end) and a part naming a script the mod lacks. Then a battle: the mod's bot (by key in the
ruleset's start team) attacks with a Hammer whose anim is "shoryuken" (on all three parts); --seq-log lists every command the
battle's move scripts run, and the shoryuken's own commands (its rise, its fall, the hop back) are there. Its blow is a
pose of the mod's own, anim/poses/uppercut.json (named in actor_pose): broken poses are refused too, and the log has the
pose played ("pose uppercut", with the rows it moves)."""
import json
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

AT, FRAMES = 800, 6000

# Strike: get ready, run to the opponent, the blow rising (up = direction 0), the target's reaction, back down to the
# ground (16), then the Strike moves' way out: hopping back (24), home.
SHORYUKEN = {"name": "SHORYUKEN", "ops": [
    ["actor_pose", 0, 0, 1, 2, 0, 2, 1],
    ["wait_pose", 0],
    ["sound", 0, 80, 70, 0, 1],
    ["actor_dash", 4],
    ["leg_sound", 2, 4, 0, 8, 7],
    ["wait_frames", 26],  # the dash: 100 px at 4 a frame (a move would cut it)
    ["wait_pose", 0],
    ["actor_pose", 0, "uppercut", "uppercut", "uppercut", 3, 5, 4],
    ["actor_move", 6, 0, 12],
    ["test_missed"],
    ["branch", 128, 129, 129, 129],
    ["label", 128],
    ["sound", 1, 2, 84, 0, 1],
    ["target_pose", 0, 32, 32, 32, 32, 32, 32],
    ["goto", 130],
    ["label", 129],
    ["target_pose", 0, 43, 43, 43, 43, 43, 43],
    ["label", 130],
    ["wait_frames", 14],
    ["actor_move", 6, 16, 12],
    ["wait_frames", 14],
    ["wait_pose", 0],
    ["actor_pose", 0, 42, 42, 42, 42, 42, 42],
    ["actor_move", 10, 24, 40],  # the Strike moves' way out: hopping back (Sword, Hammer)
    ["wait_frames", 6],
    ["wait_pose", 0],
    ["actor_home"],
    ["end"],
]}

# the blow: crouch, then the right arm's two pieces (molds 17 and 18) straight up
UPPERCUT = {"ends": [6, 4, 10], "angles": {"core/17": [4000, -20000, -20000], "core/18": [2000, 0, 0]},
            "offsets": {"core/01": [[4, 0], [-2, 3], [0, 0]]}}

BAD_POSES = [  # (pose, the error expected)
    ({"angles": {}}, 'anim/poses/uppercut.json: "ends" must be a list of 1-64 keyframes (frames each, 1-255)'),
    ({"ends": [4, 0]}, 'anim/poses/uppercut.json: "ends" must be a list of 1-64 keyframes (frames each, 1-255)'),
    ({"ends": [4], "angles": {"core/64": [1]}}, "anim/poses/uppercut.json: angles.core/64: not a mold (core/01-core/63)"),
    ({"ends": [4, 4], "angles": {"core/17": [1]}}, "anim/poses/uppercut.json: angles.core/17 needs 2 values, one per keyframe"),
    ({"ends": [4], "angles": {"core/17": [40000]}}, "anim/poses/uppercut.json: angles.core/17[0] out of range -32768 to 32767"),
    ({"ends": [4], "offsets": {"core/17": [[0, 200]]}}, "anim/poses/uppercut.json: offsets.core/17[0] must be [down, right], each -128 to 127"),
]

BAD = [  # (script, the error expected)
    ({"ops": [["jump_around", 1], ["end"]]}, 'anim/seq/bad.json: ops[0]: "jump_around" is not a command'),
    ({"ops": [["actor_move", 6, 0], ["end"]]}, "anim/seq/bad.json: ops[0]: actor_move takes 3 operands, not 2"),
    ({"ops": [["label", 156], ["end"]]}, "anim/seq/bad.json: ops[0]: label 156 is not one of the safe labels"),
    ({"ops": [["goto", 140], ["end"]]}, "anim/seq/bad.json: ops[0]: goto 140: the script has no label 140"),
    ({"ops": [["wait_frames", 6]]}, "anim/seq/bad.json: the last command must be end"),
    ({"ops": [["wait_frames", 70000], ["end"]]}, "anim/seq/bad.json: ops[0]: operand 70000 out of range"),
    ({"ops": [["actor_pose", 0, "nope", 1, 1, 1, 1, 1], ["end"]]},
     "anim/seq/bad.json: ops[0]: the mod has no anim/poses/nope.json"),
    ({"ops": [["actor_pose", 0, 47, 1, 1, 1, 1, 1], ["end"]]}, "anim/seq/bad.json: ops[0]: pose 47 out of range 0-46"),
    ({"ops": [["wait_frames", "uppercut"], ["end"]]}, "anim/seq/bad.json: ops[0]: wait_frames takes numbers"),
]


def make_mod(root, anim="shoryuken", seq=SHORYUKEN, name="shoryuken", pose=UPPERCUT):
    mod = root / "seq_mod"
    (mod / "bots").mkdir(parents=True)
    (mod / "battles").mkdir()
    (mod / "anim/seq").mkdir(parents=True)
    (mod / "anim/poses").mkdir()
    (mod / "anim/poses/uppercut.json").write_text(json.dumps(pose), encoding="utf-8")
    (mod / "manifest.json").write_text(json.dumps({
        "id": "seq_mod", "name": "Moves", "version": "1.0", "api": 1,
        "rulesets": [{"key": "sq", "base": "none", "name": {"en-US": "SQ"}, "description": {"en-US": "Moves"},
                      "start": {"map": {"area": 2, "x": 3, "y": 3}, "player_name": "Tester",
                                "team": [{"bot": "striker", "medal": 1}]}}]}), encoding="utf-8")
    arm = {"stats": {"armor": 250, "technique": 1, "success": 99, "power": 10}}  # a Hammer (Strike)
    if anim is not None:
        arm["anim"] = anim
    bot = {"base": 1, "names": {"en-US": {"bot": "Striker", "head": "Str Head", "right_arm": "Str Fist",
                                          "left_arm": "Str Arm", "legs": "Str Legs"}},
           "parts": {"head": dict(arm), "right_arm": arm, "left_arm": dict(arm), "legs": {"stats": {"armor": 250}}}}
    (mod / "bots/striker.json").write_text(json.dumps(bot), encoding="utf-8")
    (mod / f"anim/seq/{name}.json").write_text(json.dumps(seq), encoding="utf-8")
    (mod / "battles/005.json").write_text(json.dumps({"opponents": [{"bot": 43, "level": 5}]}), encoding="utf-8")
    return mod


def check(exe, mod):
    r = subprocess.run([str(exe), "--mod-check", str(mod)], cwd=exe.parent, capture_output=True, text=True,
                       encoding="utf-8", errors="replace", timeout=120)
    return r.returncode, r.stdout + r.stderr


def battle(exe, tmp, mods_dir):
    slots, log = tmp / "slots", tmp / "seq.txt"
    slots.mkdir()
    keys = tmp / "k.txt"
    # A through the opening; then each turn Medaparts > A > right (the right arm) > A, and A for the messages
    turns = [(t + d, k) for t in range(1400, FRAMES - 400, 400) for d, k in ((0, 1), (120, 0x10), (170, 1),
                                                                            (260, 1), (330, 1))]
    keys.write_text("".join(f"{f} {k:x}\n{f + 6} 0\n" for f, k in ((1100, 1), (1150, 1), *turns)))
    r = subprocess.run([str(exe), "--hidden", "--mute", "--slots", str(slots) + "/", "--mods", str(mods_dir),
                        "--playtest", "mod:seq_mod:sq@2,3,3", "--battle", f"5@{AT}", "--seq-log", str(log),
                        "--keys", str(keys), "--frames", str(FRAMES)],
                       cwd=exe.parent, capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=600)
    return r, log.read_text().splitlines() if log.exists() else []


def main(tree):
    exe = Path(tree).resolve() / "build_native/medabots.exe"
    tmp = Path(tempfile.mkdtemp(prefix="mb_seq_"))
    try:
        for i, (seq, want) in enumerate(BAD):
            rc, txt = check(exe, make_mod(tmp / f"bad{i}", seq=seq, name="bad", anim="bad"))
            if not rc or want not in txt:
                return f"bad script {i}: rc {rc}, {txt[-300:]!r}; want {want!r}"
        for i, (pose, want) in enumerate(BAD_POSES):
            rc, txt = check(exe, make_mod(tmp / f"pose{i}", pose=pose))
            if not rc or want not in txt:
                return f"bad pose {i}: rc {rc}, {txt[-300:]!r}; want {want!r}"
        rc, txt = check(exe, make_mod(tmp / "noname", anim="nothing"))
        want = "bots/striker.json: head.anim: the mod has no anim/seq/nothing.json"
        if not rc or want not in txt:
            return f"a part naming a missing script: rc {rc}, {txt[-300:]!r}; want {want!r}"
        rc, txt = check(exe, make_mod(tmp / "num", anim=200))
        if not rc or "head.anim 200 out of range 0-131" not in txt:
            return f"a number past the game's moves: rc {rc}, {txt[-300:]!r}"

        mod = make_mod(tmp / "ok")
        rc, txt = check(exe, mod)
        if rc or "moves: 1" not in txt or "poses: 1" not in txt:
            return f"the shoryuken mod: --mod-check rc {rc}, {txt[-300:]!r}"
        r, lines = battle(exe, tmp, mod.parent)
        if r.returncode:
            return f"battle: exit {r.returncode}\n{r.stderr[-600:]}"
        # "<move id> <offset> <command> <operands...>": the shoryuken's own moves, in order
        mod_move = lambda n: n >= 132 or 60 <= n <= 79  # the ids a mod's scripts get
        own = [[w for w in ln.split()[2:] if not w.startswith("@")] for ln in lines if ln.split() and ln.split()[0].isdigit() and mod_move(int(ln.split()[0]))]
        moves = [o for o in own if o[0] == "actor_move"]
        if moves[:3] != [["actor_move", "6", "0", "12"], ["actor_move", "6", "16", "12"], ["actor_move", "10", "24", "40"]]:
            return f"the shoryuken's moves in the log: {moves[:6]} (of {len(lines)} lines)\n{chr(10).join(lines[:20])}"
        # "pose <name> <keyframe> <angle of mold 17> @<frame>", each frame the pose plays
        blow = [ln.split() for ln in lines if ln.startswith("pose uppercut ")]
        if not {0, 1, 2} <= {int(b[2]) for b in blow} or -20000 not in {int(b[3]) for b in blow}:
            return f"the uppercut's frames in the log: {blow[:30]}"
        print(f"{len(BAD_POSES)} broken poses, {len(BAD)} broken scripts and 2 bad anims refused; the shoryuken ran ({len(own)} of its commands logged)")
        return None
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    err = main(sys.argv[1])
    print("FAIL: " + err if err else "PASS")
    sys.exit(1 if err else 0)
