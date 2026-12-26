using System.Buffers.Binary;
using System.Text;
using System.Text.Json.Nodes;

namespace Medabots.Data.Graphics;

/// <summary>
/// One command of a move script: a battle_seq_cmd_* name without the prefix (or "label") and its operands. A pose command
/// may name a pose of the mod (anim/poses) in the place of a line: <paramref name="Poses"/>[k] then stands for Args[k].
/// </summary>
public sealed record MoveCommand(string Name, int[] Args, string?[]? Poses = null)
{
    /// <summary>The commands whose operands 1-6 are poses.</summary>
    public static bool TakesPoses(string name) => name is "actor_pose" or "target_pose" or "actor_pose_loop" or "target_pose_loop";

    public string? PoseName(int k) => Poses is not null && k < Poses.Length ? Poses[k] : null;

    private string Operand(int k) => PoseName(k) ?? Args[k].ToString(System.Globalization.CultureInfo.InvariantCulture);

    public IEnumerable<string> Operands() => Enumerable.Range(0, Args.Length).Select(Operand);

    public bool Equals(MoveCommand? o) => o is not null && Name == o.Name && Operands().SequenceEqual(o.Operands());

    public override int GetHashCode() => HashCode.Combine(Name, Args.Length);

    public override string ToString() => Args.Length == 0 ? Name : $"{Name} {string.Join(", ", Operands())}";
}

/// <summary>
/// A battle move script (gBattleSeqScripts; a mod's anim/seq/&lt;name&gt;.json in the format of
/// ../Medabots/data/anim/seq, tools/anim_seq.py): commands in order, labels as ("label", N). The checks are Meda2
/// ReCore's (platform/pc/port_mod_seq.c), with the same messages.
/// </summary>
public sealed class MoveScript
{
    private const int Gba = 0x08000000, SeqTable = 0x3CDFE4;

    /// <summary>The commands by opcode (gBattleSeqCommands) and their operand counts (gBattleSeqOperandCounts).</summary>
    public static readonly string[] Names =
    [
        "nop", "end", "goto", "branch", "test_missed", "test_reaction", "test_nullified", "test_absorbed", "actor_pose",
        "yield", "target_pose", "actor_dash", "wait_pose", "bg_effect", "wait_frames", "sound", "leg_sound", "actor_move",
        "test_evaded", "bg_effect_fixed", "actor_home", "camera_track", "wait_camera", "load_effect_gfx", "spawn_effect",
        "wait_sprite_x", "clear_sprites", "play_anim", "camera_track_all", "bg0_wide", "bg_sweep", "bg_effect_at",
        "bg_effect_end", "actor_pose_loop", "target_pose_loop", "bg_sweep_stop", "trail", "sprite_motion", "sprite_flip",
        "palette_fade", "backup_bot_palettes", "spawn_effect_wave", "backup_palette", "clear_trails", "bg_effect_keep",
        "spawn_orbit", "spawn_effect_set", "load_effect_gfx_ewram", "spawn_effect_tiles", "set_tile_anim", "load_skill_gfx",
        "load_effect_gfx_at", "scale_sprite", "spawn_ring", "armor_panel", "wait_armor_panel", "bg_effect_clear",
        "bg_effect_noflip", "show_rolls",
    ];

    public static readonly int[] Counts =
    [
        0, 0, 1, 4, 0, 0, 0, 0, 7, 0, 7, 1, 1, 8, 1, 5, 5, 3, 0, 8, 0, 5, 0, 1, 8, 2, 2, 5, 5, 0, 8, 8, 0, 7, 7, 0, 7, 3,
        3, 5, 0, 8, 2, 0, 8, 8, 4, 1, 8, 2, 0, 2, 6, 4, 2, 0, 0, 8, 0,
    ];

    /// <summary>The labels a jump may land on: 128-255 whose operand count is 0 (any other would skip entries).</summary>
    public static readonly int[] SafeLabels =
    [
        128, 129, 130, 131, 132, 133, 134, 135, 136, 137, 138, 139, 140, 141, 142, 143, 144, 145, 146, 147, 148, 149, 150,
        151, 152, 153, 154, 155, 158, 159, 160, 161, 165, 166, 167, 168, 171, 175, 176, 177, 178, 181, 182, 183, 187, 191,
        192, 195, 197, 199, 200, 201, 205, 209, 210, 213, 215, 217, 218, 219, 220, 223, 227, 228, 229, 230, 233, 237, 238,
        239, 240, 243, 247, 248, 249, 250, 253,
    ];

    public string Name { get; set; } = "";

    public List<MoveCommand> Commands { get; } = [];

    /// <summary>The game's move <paramref name="move"/> (0-131) from the Rokusho US ROM.</summary>
    public static MoveScript FromRom(byte[] rom, int move)
    {
        var s = new MoveScript { Name = $"MOVE {move}" };
        var at = BinaryPrimitives.ReadInt32LittleEndian(rom.AsSpan(SeqTable + 4 * move)) - Gba;
        // a script may have several ends (a branch's own): it goes to where the next one starts
        var stop = Enumerable.Range(0, BotPoses.Moves).Select(m => BinaryPrimitives.ReadInt32LittleEndian(rom.AsSpan(SeqTable + 4 * m)) - Gba)
            .Append(SeqTable).Where(o => o > at).DefaultIfEmpty(rom.Length).Min();
        while (at >= 0 && at + 2 <= stop)
        {
            int v = BinaryPrimitives.ReadInt16LittleEndian(rom.AsSpan(at));
            if (v >= 0x80)
            {
                s.Commands.Add(new MoveCommand("label", [v]));
                at += 2;
                continue;
            }

            if (v < 0 || v >= Names.Length)
            {
                break;
            }

            var args = Enumerable.Range(0, Counts[v]).Select(k => (int)BinaryPrimitives.ReadInt16LittleEndian(rom.AsSpan(at + 2 * (1 + k)))).ToArray();
            s.Commands.Add(new MoveCommand(Names[v], args));
            at += 2 * (1 + Counts[v]);
        }

        return s;
    }

    /// <summary>A mod's anim/seq file. Throws FormatException naming the first wrong command (ops[N]).</summary>
    /// <param name="poses">the mod's own poses (anim/poses keys): a move naming any other is wrong; null: not checked</param>
    public static MoveScript FromJson(string json, IReadOnlyCollection<string>? poses = null)
    {
        var j = JsonNode.Parse(json) as JsonObject ?? throw new FormatException("a move is an object");
        var s = new MoveScript { Name = (string?)j["name"] ?? "" };
        if (j["ops"] is not JsonArray ops || ops.Count == 0)
        {
            throw new FormatException("\"ops\" must be a list of commands");
        }

        for (var i = 0; i < ops.Count; i++)
        {
            if (ops[i] is not JsonArray op || op.Count == 0 || op[0]?.GetValueKind() != System.Text.Json.JsonValueKind.String)
            {
                throw new FormatException($"ops[{i}] must be [\"command\", operands...]");
            }

            var args = op.Skip(1).Select(v => v?.GetValueKind() == System.Text.Json.JsonValueKind.Number ? (int)(double)v : int.MinValue).ToArray();
            var names = op.Skip(1).Select(v => v?.GetValueKind() == System.Text.Json.JsonValueKind.String ? (string)v! : null).ToArray();
            var name = (string)op[0]!;
            if (name == "op" && args.Length > 0 && args[0] >= 0 && args[0] < Names.Length)
            {
                (name, args, names) = (Names[args[0]], args[1..], names[1..]);
            }

            s.Commands.Add(new MoveCommand(name, args, names.All(n => n is null) ? null : names));
        }

        s.Check(poses);
        return s;
    }

    /// <summary>The first problem of the script (the messages of Meda2 ReCore's --mod-check), or throws none.</summary>
    public void Check(IReadOnlyCollection<string>? poses = null)
    {
        var labels = Commands.Where(c => c.Name == "label" && c.Args.Length == 1).Select(c => c.Args[0]).ToHashSet();
        for (var i = 0; i < Commands.Count; i++)
        {
            var c = Commands[i];
            if (c.Name == "label")
            {
                if (c.Args.Length != 1 || !SafeLabels.Contains(c.Args[0]))
                {
                    throw new FormatException($"ops[{i}]: label {(c.Args.Length > 0 ? c.Args[0] : -1)} is not one of the safe labels (128-255 that skip nothing)");
                }

                continue;
            }

            var op = Array.IndexOf(Names, c.Name);
            if (op < 0)
            {
                throw new FormatException($"ops[{i}]: \"{c.Name}\" is not a command");
            }

            if (c.Args.Length != Counts[op])
            {
                throw new FormatException($"ops[{i}]: {c.Name} takes {Counts[op]} operand{(Counts[op] == 1 ? "" : "s")}, not {c.Args.Length}");
            }

            for (var k = 0; k < c.Args.Length; k++)
            {
                var a = c.Args[k];
                var pose = MoveCommand.TakesPoses(c.Name) && k > 0;
                if (c.PoseName(k) is { } named)
                {
                    if (!pose)
                    {
                        throw new FormatException($"ops[{i}]: {c.Name} takes numbers");
                    }

                    if (poses is not null && !poses.Contains(named.ToLowerInvariant()))
                    {
                        throw new FormatException($"ops[{i}]: the mod has no anim/poses/{named}.json");
                    }

                    continue;
                }

                if (pose && a != int.MinValue && (a < 0 || a >= BotPoses.Lines))
                {
                    throw new FormatException($"ops[{i}]: pose {a} out of range 0-{BotPoses.Lines - 1}");
                }

                if (a is < -32768 or > 32767)
                {
                    throw new FormatException($"ops[{i}]: operand {(a == int.MinValue ? "?" : a.ToString())} out of range -32768 to 32767");
                }

                if (op is 2 or 3 && !labels.Contains(a))
                {
                    throw new FormatException($"ops[{i}]: {c.Name} {a}: the script has no label {a}");
                }
            }
        }

        if (Commands.Count == 0 || Commands[^1].Name != "end")
        {
            throw new FormatException("the last command must be end");
        }
    }

    /// <summary>
    /// The editor's text: one command per line, "name a, b, c" ("label 128"); empty lines and lines starting with //
    /// are skipped. Throws FormatException with the line ("line 4: ...").
    /// </summary>
    public static MoveScript FromText(string name, string text, IReadOnlyCollection<string>? poses = null)
    {
        var s = new MoveScript { Name = name };
        var lines = new List<int>();
        var all = text.Replace("\r", "").Split('\n');
        for (var i = 0; i < all.Length; i++)
        {
            var line = all[i].Trim();
            if (line.Length == 0 || line.StartsWith("//", StringComparison.Ordinal))
            {
                continue;
            }

            var sp = line.IndexOfAny([' ', '\t']);
            var cmd = sp < 0 ? line : line[..sp];
            var args = new List<int>();
            var names = new List<string?>();
            foreach (var a in (sp < 0 ? "" : line[sp..]).Split(',', StringSplitOptions.TrimEntries | StringSplitOptions.RemoveEmptyEntries))
            {
                var named = !int.TryParse(a, out var v);
                if (named && !(args.Count > 0 && MoveCommand.TakesPoses(cmd)))
                {
                    throw new FormatException($"line {i + 1}: \"{a}\" is not a number");
                }

                args.Add(v);
                names.Add(named ? a : null);
            }

            s.Commands.Add(new MoveCommand(cmd, args.ToArray(), names.All(n => n is null) ? null : names.ToArray()));
            lines.Add(i + 1);
        }

        try
        {
            s.Check(poses);
        }
        catch (FormatException e) when (System.Text.RegularExpressions.Regex.Match(e.Message, @"^ops\[(\d+)\]: ") is { Success: true } m)
        {
            throw new FormatException($"line {lines[int.Parse(m.Groups[1].Value)]}: {e.Message[m.Length..]}");
        }

        return s;
    }

    /// <summary>The editor's text (FromText reads it back).</summary>
    public string ToText() => string.Concat(Commands.Select(c => c + "\n"));

    /// <summary>The anim/seq file: one command per line, as the game's moves are written.</summary>
    public string ToJson()
    {
        var sb = new StringBuilder();
        sb.Append("{\n \"name\": ").Append(JsonValue.Create(Name).ToJsonString()).Append(",\n \"ops\": [\n");
        for (var i = 0; i < Commands.Count; i++)
        {
            var c = Commands[i];
            sb.Append("  [\"").Append(c.Name).Append('"');
            for (var k = 0; k < c.Args.Length; k++)
            {
                sb.Append(", ").Append(c.PoseName(k) is { } named ? JsonValue.Create(named).ToJsonString() : c.Args[k]);
            }

            sb.Append(']').Append(i + 1 < Commands.Count ? ",\n" : "\n");
        }

        return sb.Append(" ]\n}\n").ToString();
    }
}

/// <summary>A frame of a move for one Medabot: its pose and where it is, in pixels from home (X toward the opponent, Y down).</summary>
public sealed record MoveFrame(PoseFrame Pose, int X, int Y);

/// <summary>
/// A move played for the acting Medabot alone, frame by frame, as battle_sequence.c does it: actor_pose (the part's
/// animation line → pose script for the legs' column), wait_pose, wait_frames, actor_dash (speed px a frame, about
/// 100 px: the game stops past x 0x18F from home 0x12C), actor_move (speed, direction, frames, by gSpriteMotionSteps),
/// actor_home, goto and branch (a dash and a move are one state of the actor's sprite: each ends the other); every test is taken as a hit (condition 0). The rest (sounds, effects, camera, the
/// target) only moves on.
/// </summary>
public sealed class MovePlayer(byte[] rom, BotPoses poses)
{
    private const int MotionSteps = 0x3C6DF8, DashLength = 0x190 - 0x12C, StandPose = 0x29, MaxFrames = 1200;

    /// <param name="slot">the acting part: 0 head, 1 right arm, 2 left arm</param>
    /// <param name="column">the legs' pose column (a rig's LegsColumn)</param>
    public List<MoveFrame> Play(MoveScript script, int slot, int column)
    {
        var frames = new List<MoveFrame>();
        var cmds = script.Commands;
        var pose = new PoseFrame();
        var queue = new List<PoseFrame>();
        int at = 0, x = 0, y = 0, wait = 0, cond = 0, guard = 0;
        int dash = 0, dashLeft = 0, moveTable = 0, moveRow = 0, moveLeft = 0, moveStep = 0;
        var waitPose = false;
        void Pose(int poseScript)
        {
            if (poseScript >= 0 && poseScript < poses.ScriptCount)
            {
                queue = poses.Play(poseScript, queue.Count > 0 ? queue[^1] : pose).ToList();
            }
        }

        int Find(int label) => cmds.FindIndex(c => c.Name == "label" && c.Args[0] == label);
        while (frames.Count < MaxFrames)
        {
            // the commands of this frame, up to one that waits
            while (wait == 0 && !waitPose && at < cmds.Count && guard++ < 100000)
            {
                var c = cmds[at++];
                switch (c.Name)
                {
                    case "end":
                        at = cmds.Count;
                        break;
                    case "goto":
                        at = Find(c.Args[0]) + 1;
                        break;
                    case "branch":
                        at = Find(c.Args[Math.Clamp(cond, 0, 3)]) + 1;
                        break;
                    case "test_missed" or "test_reaction" or "test_nullified" or "test_absorbed" or "test_evaded":
                        cond = 0;
                        break;
                    case "actor_pose" or "actor_pose_loop":
                        Pose(c.PoseName(1 + slot) is { } own ? poses.ModScript(own) : poses.PoseScriptOfColumn(c.Args[1 + slot], column));
                        break;
                    case "wait_pose" when c.Args[0] != 1:
                        waitPose = true;
                        break;
                    case "wait_frames":
                        wait = c.Args[0];
                        break;
                    case "actor_dash":
                        (dash, dashLeft, moveLeft) = (Math.Max(1, c.Args[0]), DashLength, 0); // sprite 3 state 8: ends a move
                        break;
                    case "actor_move":
                        (moveTable, moveRow, moveLeft, moveStep, dashLeft) = (c.Args[0], c.Args[1] & 31, c.Args[2], 0, 0); // state 9: ends a dash
                        break;
                    case "actor_home":
                        (x, y, dashLeft, moveLeft) = (0, 0, 0, 0);
                        queue.Clear();
                        Pose(StandPose);
                        break;
                }
            }

            var playing = queue.Count > 0 || wait > 0 || waitPose || dashLeft > 0 || moveLeft > 0;
            if (!playing && at >= cmds.Count)
            {
                break;
            }

            if (queue.Count > 0)
            {
                pose = queue[0];
                queue.RemoveAt(0);
            }
            else
            {
                waitPose = false;
            }

            if (dashLeft > 0)
            {
                var d = Math.Min(dash, dashLeft);
                x += d;
                dashLeft -= d;
            }

            if (moveLeft > 0 && moveTable is >= 1 and <= 31)
            {
                var o = MotionSteps + 2 * ((moveTable - 1) * 256 + moveRow * 8 + (moveStep & 3) * 2);
                y += BinaryPrimitives.ReadInt16LittleEndian(rom.AsSpan(o));
                x += BinaryPrimitives.ReadInt16LittleEndian(rom.AsSpan(o + 2));
                moveStep++;
                moveLeft--;
            }

            if (wait > 0)
            {
                wait--;
            }

            frames.Add(new MoveFrame(pose, x, y));
        }

        return frames;
    }
}
