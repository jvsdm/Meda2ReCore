using System.Globalization;
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;

namespace Medabots.Data.Graphics;

/// <summary>
/// A pose script: keyframes (how many frames each takes to arrive) with an angle and an offset for each skeleton node. A
/// mod's anim/poses/&lt;key&gt;.json, in the format of ../Medabots/data/anim/poses (Medabots-Native docs/MODS.md
/// "Poses"); the checks are Meda2 ReCore's (platform/pc/port_mod_seq.c), with the same messages.
/// </summary>
public sealed class PoseScript
{
    public const int MaxKeys = 64;

    private readonly Dictionary<int, List<(short Angle, sbyte Down, sbyte Right)>> _rows = [];

    /// <summary>The frames each keyframe takes (1-255).</summary>
    public List<int> Ends { get; } = [];

    // what the Navi's molds (50-63) move as when the file leaves them out: the game's mold with the same row in every pose
    private static readonly Dictionary<int, int> NaviLike = new() { [50] = 11, [51] = 12, [54] = 30, [55] = 13, [56] = 30, [60] = 30 };

    private static readonly int[][] Alike = [[7, 9, 11], [8, 10, 12], [20, 31, 36], [21, 32, 37], [22, 33, 38], [23, 34, 39], [24, 35, 40]];

    /// <summary>The molds that do node <paramref name="node"/>'s job in the other kinds of head or legs (itself included): the game moves them alike.</summary>
    public static int[] SameJob(int node) => Alike.FirstOrDefault(g => g.Contains(node)) ?? [node];

    public (short Angle, sbyte Down, sbyte Right) At(int node, int key) => _rows.TryGetValue(node, out var r) ? r[key] : default;

    public void Set(int node, int key, int angle, int down, int right)
    {
        var v = ((short)angle, (sbyte)Math.Clamp(down, -128, 127), (sbyte)Math.Clamp(right, -128, 127));
        if (!_rows.TryGetValue(node, out var row))
        {
            if (v == default)
            {
                return;
            }

            _rows[node] = row = [.. new (short, sbyte, sbyte)[Ends.Count]];
        }

        row[key] = v;
    }

    private int Source(int node) => !_rows.ContainsKey(node) && NaviLike.TryGetValue(node, out var like) ? like : node;

    /// <summary>Node <paramref name="node"/>'s angles, one per keyframe, as the game plays them.</summary>
    public short[] Angles(int node) => Enumerable.Range(0, Ends.Count).Select(k => At(Source(node), k).Angle).ToArray();

    public (sbyte Down, sbyte Right)[] Offsets(int node) =>
        Enumerable.Range(0, Ends.Count).Select(k => At(Source(node), k)).Select(v => (v.Down, v.Right)).ToArray();

    /// <summary>The whole skeleton at a keyframe, arrived.</summary>
    public PoseFrame Frame(int key)
    {
        var f = new PoseFrame();
        for (var n = 1; n < PoseFrame.Nodes; n++)
        {
            var (a, d, r) = At(Source(n), key);
            (f.Rot[n], f.Down[n], f.Right[n]) = ((ushort)a, (short)(d << 8), (short)(r << 8));
        }

        return f;
    }

    /// <summary>A copy of keyframe <paramref name="key"/> right after it.</summary>
    public void Duplicate(int key)
    {
        Ends.Insert(key + 1, Ends[key]);
        foreach (var r in _rows.Values)
        {
            r.Insert(key + 1, r[key]);
        }
    }

    public void Remove(int key)
    {
        Ends.RemoveAt(key);
        foreach (var r in _rows.Values)
        {
            r.RemoveAt(key);
        }
    }

    public void Swap(int a, int b)
    {
        (Ends[a], Ends[b]) = (Ends[b], Ends[a]);
        foreach (var r in _rows.Values)
        {
            (r[a], r[b]) = (r[b], r[a]);
        }
    }

    /// <summary>Throws FormatException with the first problem, in Meda2 ReCore's words.</summary>
    public static PoseScript FromJson(string json)
    {
        var j = JsonNode.Parse(json) as JsonObject ?? throw new FormatException("a pose is an object");
        var p = new PoseScript();
        if (j["ends"] is not JsonArray ends || ends.Count is < 1 or > MaxKeys || ends.Any(e => Int(e) is not (>= 1 and <= 255)))
        {
            throw new FormatException($"\"ends\" must be a list of 1-{MaxKeys} keyframes (frames each, 1-255)");
        }

        p.Ends.AddRange(ends.Select(e => Int(e)!.Value));
        foreach (var what in new[] { "angles", "offsets" })
        {
            if (j[what] is null)
            {
                continue;
            }

            foreach (var (name, v) in j[what] as JsonObject ?? throw new FormatException($"\"{what}\" must be an object of \"core/NN\" rows"))
            {
                if (!name.StartsWith("core/", StringComparison.Ordinal) || !int.TryParse(name.AsSpan(5), NumberStyles.None, CultureInfo.InvariantCulture, out var node) || node is < 1 or > 63)
                {
                    throw new FormatException($"{what}.{name}: not a mold (core/01-core/63)");
                }

                if (v is not JsonArray row || row.Count != p.Ends.Count)
                {
                    throw new FormatException($"{what}.{name} needs {p.Ends.Count} value{(p.Ends.Count == 1 ? "" : "s")}, one per keyframe");
                }

                if (!p._rows.ContainsKey(node))
                {
                    p._rows[node] = [.. new (short, sbyte, sbyte)[p.Ends.Count]]; // kept even all at zero: it says so
                }

                for (var k = 0; k < row.Count; k++)
                {
                    var old = p.At(node, k);
                    if (what == "angles")
                    {
                        var a = Int(row[k]) is { } n and >= short.MinValue and <= short.MaxValue ? n : throw new FormatException($"{what}.{name}[{k}] out of range -32768 to 32767");
                        p._rows[node][k] = ((short)a, old.Down, old.Right);
                    }
                    else
                    {
                        var ok = row[k] is JsonArray { Count: 2 } pair && pair.All(o => Int(o) is >= -128 and <= 127);
                        if (!ok)
                        {
                            throw new FormatException($"{what}.{name}[{k}] must be [down, right], each -128 to 127");
                        }

                        p._rows[node][k] = (old.Angle, (sbyte)Int(row[k]![0])!.Value, (sbyte)Int(row[k]![1])!.Value);
                    }
                }
            }
        }

        return p;
    }

    private static int? Int(JsonNode? v) => v?.GetValueKind() == JsonValueKind.Number && (double)v is var d && d == Math.Floor(d) && Math.Abs(d) < 1e6 ? (int)d : null;

    /// <summary>The file: a mold per line, as the game's poses are written.</summary>
    public string ToJson()
    {
        var sb = new StringBuilder("{\n \"ends\": [").AppendJoin(", ", Ends).Append(']');
        void Rows(string what, Func<(short Angle, sbyte Down, sbyte Right), string> text, Func<(short Angle, sbyte Down, sbyte Right), bool> any)
        {
            var rows = _rows.Where(r => r.Value.Any(any)).OrderBy(r => r.Key).ToList();
            if (what == "angles") // a Navi mold kept still on purpose stays in the file
            {
                rows = _rows.Where(r => r.Value.Any(any) || (NaviLike.ContainsKey(r.Key) && r.Value.All(v => v == default))).OrderBy(r => r.Key).ToList();
            }

            if (rows.Count > 0)
            {
                sb.Append(",\n \"").Append(what).Append("\": {\n");
                sb.AppendJoin(",\n", rows.Select(r => $"  \"core/{r.Key:D2}\": [{string.Join(", ", r.Value.Select(text))}]"));
                sb.Append("\n }");
            }
        }

        Rows("angles", v => v.Angle.ToString(CultureInfo.InvariantCulture), v => v.Angle != 0);
        Rows("offsets", v => $"[{v.Down}, {v.Right}]", v => v.Down != 0 || v.Right != 0);
        return sb.Append("\n}\n").ToString();
    }
}
