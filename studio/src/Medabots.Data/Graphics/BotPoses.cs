using System.Buffers.Binary;

namespace Medabots.Data.Graphics;

/// <summary>Each skeleton node's state in a pose: rotation (0x10000 a turn, + clockwise) and offset (8.8, down / right).</summary>
public sealed class PoseFrame
{
    public const int Nodes = 0x40;
    public readonly ushort[] Rot = new ushort[Nodes];
    public readonly short[] Down = new short[Nodes], Right = new short[Nodes];

    public PoseFrame Clone()
    {
        var c = new PoseFrame();
        Rot.CopyTo(c.Rot, 0);
        Down.CopyTo(c.Down, 0);
        Right.CopyTo(c.Right, 0);
        return c;
    }
}

/// <summary>
/// The battle poses of the Medabots, as the game plays them (src/engine/interpolate.c, common.c
/// medabot_pose_anim_step): a pose script is keyframes (gPoseKeyframeEnds: frames each), each with an angle and an
/// offset per skeleton node; each frame every node goes a share of the way to the keyframe. A move script
/// (gBattleSeqScripts, by technique) asks, with actor_pose, for an animation line per attacking part; the line and the
/// legs' column (gLegPartPoseSets) give the pose script (gPoseAnimIds). Rokusho US addresses.
/// </summary>
public sealed class BotPoses
{
    private const int Gba = 0x08000000, AnimIds = 0x7E77C, LegSets = 0x3CABF8;
    private const int Angles = 0x3D1CC0, Offsets = 0x3D1DAC, EndsTable = 0x3D1E98, SeqTable = 0x3CDFE4, SeqCounts = 0x3CE1F4;

    /// <summary>Pose scripts of the game; animation lines; move scripts (techniques 0-59, Medaforce 80-131).</summary>
    public const int PoseScripts = 59, Lines = 47, Moves = 132;

    private readonly byte[] _rom;

    // the pose tables: ends per script; angle and offset (down, right) per script, node 1-63, keyframe
    private readonly int[][] _ends;
    private readonly short[][][] _angles;
    private readonly (sbyte Down, sbyte Right)[][][] _offsets;
    private readonly int[][] _animIds;
    private readonly Dictionary<string, int> _mod = []; // a mod's poses: key -> script, after the game's

    /// <summary>The poses and moves of the Rokusho US ROM (its tables have nodes 1-49; 50-63 stay still).</summary>
    public BotPoses(byte[] rom)
    {
        _rom = rom;
        _ends = new int[PoseScripts][];
        _angles = new short[PoseScripts][][];
        _offsets = new (sbyte, sbyte)[PoseScripts][][];
        for (var s = 0; s < PoseScripts; s++)
        {
            var at = U32(EndsTable + 4 * s) - Gba;
            var n = 0;
            while (rom[at + n] != 0)
            {
                n++;
            }

            _ends[s] = rom.AsSpan(at, n).ToArray().Select(b => (int)b).ToArray();
            var (ang, off) = (U32(Angles + 4 * s) - Gba, U32(Offsets + 4 * s) - Gba);
            _angles[s] = new short[PoseFrame.Nodes][];
            _offsets[s] = new (sbyte, sbyte)[PoseFrame.Nodes][];
            for (var node = 1; node < PoseFrame.Nodes; node++)
            {
                _angles[s][node] = new short[n];
                _offsets[s][node] = new (sbyte, sbyte)[n];
                for (var k = 0; node <= 49 && k < n; k++)
                {
                    var o = ((node - 1) * n + k) * 2;
                    _angles[s][node][k] = BinaryPrimitives.ReadInt16LittleEndian(rom.AsSpan(ang + o));
                    _offsets[s][node][k] = ((sbyte)rom[off + o], (sbyte)rom[off + o + 1]);
                }
            }
        }

        _animIds = Enumerable.Range(0, Lines).Select(l => Enumerable.Range(0, 7).Select(c => U32(AnimIds + (l * 7 + c) * 4)).ToArray()).ToArray();
    }

    /// <summary>
    /// The poses of Meda2 ReCore's <c>--poses-dump</c> (the game as the exe has it: the Navi's molds 50-63 move too),
    /// with the moves (and legs' columns) of the Rokusho ROM.
    /// </summary>
    public BotPoses(byte[] rom, string posesDump) : this(rom)
    {
        var j = System.Text.Json.Nodes.JsonNode.Parse(posesDump)!.AsObject();
        _animIds = j["anim_ids"]!.AsArray().Select(r => r!.AsArray().Select(v => (int)v!).ToArray()).ToArray();
        var scripts = j["scripts"]!.AsArray();
        _ends = new int[scripts.Count][];
        _angles = new short[scripts.Count][][];
        _offsets = new (sbyte, sbyte)[scripts.Count][][];
        for (var s = 0; s < scripts.Count; s++)
        {
            var sc = scripts[s]!;
            _ends[s] = sc["ends"]!.AsArray().Select(v => (int)v!).ToArray();
            _angles[s] = new short[PoseFrame.Nodes][];
            _offsets[s] = new (sbyte, sbyte)[PoseFrame.Nodes][];
            var (angs, offs) = (sc["angles"]!.AsArray(), sc["offsets"]!.AsArray());
            for (var node = 1; node < PoseFrame.Nodes; node++)
            {
                _angles[s][node] = angs[node - 1]!.AsArray().Select(v => (short)(int)v!).ToArray();
                _offsets[s][node] = offs[node - 1]!.AsArray().Select(p => ((sbyte)(int)p![0]!, (sbyte)(int)p[1]!)).ToArray();
            }
        }
    }

    private BotPoses(BotPoses game, IReadOnlyCollection<(string Key, PoseScript Pose)> own)
    {
        (_rom, _animIds) = (game._rom, game._animIds);
        var n = game._ends.Length;
        _ends = [.. game._ends, .. own.Select(p => p.Pose.Ends.ToArray())];
        _angles = [.. game._angles, .. own.Select(p => Enumerable.Range(0, PoseFrame.Nodes).Select(p.Pose.Angles).ToArray())];
        _offsets = [.. game._offsets, .. own.Select(p => Enumerable.Range(0, PoseFrame.Nodes).Select(p.Pose.Offsets).ToArray())];
        foreach (var (key, _) in own)
        {
            _mod[key.ToLowerInvariant()] = n++;
        }
    }

    /// <summary>These poses and a mod's own (anim/poses), which its moves name.</summary>
    public BotPoses WithMod(IReadOnlyCollection<(string Key, PoseScript Pose)> own) => new(this, own);

    /// <summary>The script of the mod's pose <paramref name="key"/>, -1 none.</summary>
    public int ModScript(string key) => _mod.GetValueOrDefault(key.ToLowerInvariant(), -1);

    /// <summary>Pose script <paramref name="script"/> as a mod's file holds it, to start one from.</summary>
    public PoseScript Script(int script)
    {
        var p = new PoseScript();
        p.Ends.AddRange(_ends[script]);
        for (var node = 1; node < PoseFrame.Nodes; node++)
        {
            for (var k = 0; k < p.Ends.Count; k++)
            {
                var (down, right) = _offsets[script][node][k];
                p.Set(node, k, _angles[script][node][k], down, right);
            }
        }

        return p;
    }

    private int U32(int at) => BinaryPrimitives.ReadInt32LittleEndian(_rom.AsSpan(at));

    /// <summary>Pose scripts in these tables.</summary>
    public int ScriptCount => _ends.Length;

    /// <summary>How many frames each keyframe of pose script <paramref name="script"/> takes.</summary>
    public int[] Ends(int script) => _ends[script];

    /// <summary>The pose script's frames, from <paramref name="from"/> (the pose before it; null: the neutral skeleton).</summary>
    public IEnumerable<PoseFrame> Play(int script, PoseFrame? from)
    {
        var ends = _ends[script];
        var s = from?.Clone() ?? new PoseFrame();
        for (var key = 0; key < ends.Length; key++)
        {
            for (var frame = 1; ; frame++)
            {
                var arrived = Step(s, script, key, ends[key], frame);
                yield return s.Clone();
                if (arrived)
                {
                    break;
                }
            }
        }
    }

    private bool Step(PoseFrame s, int script, int key, int end, int frame)
    {
        for (var i = 1; i < PoseFrame.Nodes; i++)
        {
            int target = _angles[script][i][key];
            var (tv, th) = ((int)_offsets[script][i][key].Down, (int)_offsets[script][i][key].Right);
            if (frame < end)
            {
                var rem = end - frame;
                int cur = (short)s.Rot[i];
                int c0 = target - cur, c1 = target - (cur - 0x10000), c2 = target - (cur + 0x10000);
                int a0 = Math.Abs(c0), a1 = Math.Abs(c1), a2 = Math.Abs(c2);
                var delta = a0 > a1 ? (a1 > a2 ? c2 : c1) : (a0 > a2 ? c2 : c0);
                s.Rot[i] = (ushort)(cur + delta / rem);
                s.Down[i] = (short)(s.Down[i] + ((tv << 8) - s.Down[i]) / rem);
                s.Right[i] = (short)(s.Right[i] + ((th << 8) - s.Right[i]) / rem);
            }
            else
            {
                s.Rot[i] = (ushort)target;
                (s.Down[i], s.Right[i]) = ((short)(tv << 8), (short)(th << 8));
            }
        }

        return frame >= end;
    }

    /// <summary>The pose script of animation <paramref name="line"/> for a Medabot whose legs are part <paramref name="legs"/>.</summary>
    public int PoseScript(int line, int legs) => PoseScriptOfColumn(line, _rom[LegSets + legs]);

    /// <summary>The pose script of animation <paramref name="line"/> in legs' column <paramref name="column"/> (a rig's LegsColumn).</summary>
    public int PoseScriptOfColumn(int line, int column) => line >= 0 && line < _animIds.Length && column is >= 0 and < 7 ? _animIds[line][column] : -1;

    /// <summary>
    /// The animation lines move <paramref name="move"/> plays for the attacking part <paramref name="slot"/> (0 head,
    /// 1 right arm, 2 left arm), left side, in order: its actor_pose commands before the move tests its outcome.
    /// </summary>
    public int[] MoveLines(int move, int slot)
    {
        var at = U32(SeqTable + 4 * move) - Gba;
        var lines = new List<int>();
        for (var guard = 0; guard < 512 && at > 0 && at + 2 <= _rom.Length; guard++)
        {
            int op = BinaryPrimitives.ReadInt16LittleEndian(_rom.AsSpan(at));
            if (op is < 0 or > 0xFF)
            {
                break;
            }

            var count = _rom[SeqCounts + op];
            if (op == 1 || op is 4 or 5 or 6 or 7 or 18)
            {
                break; // end, or a test of the outcome
            }

            if (op == 8)
            {
                lines.Add(BinaryPrimitives.ReadInt16LittleEndian(_rom.AsSpan(at + 2 * (2 + slot))));
            }

            at += 2 * (1 + count);
        }

        return lines.ToArray();
    }

    /// <summary>A move's frames for one Medabot (legs <paramref name="legs"/>): its poses one after the other, each from the last.</summary>
    public List<PoseFrame> MoveFrames(int move, int slot, int legs) => MoveFramesOfColumn(move, slot, _rom[LegSets + legs]);

    /// <summary>A move's frames for a Medabot whose legs' pose column is <paramref name="column"/>.</summary>
    public List<PoseFrame> MoveFramesOfColumn(int move, int slot, int column)
    {
        var frames = new List<PoseFrame>();
        foreach (var line in MoveLines(move, slot))
        {
            var script = PoseScriptOfColumn(line, column);
            if (script >= 0 && script < _ends.Length)
            {
                frames.AddRange(Play(script, frames.Count > 0 ? frames[^1] : null));
            }
        }

        return frames;
    }
}
