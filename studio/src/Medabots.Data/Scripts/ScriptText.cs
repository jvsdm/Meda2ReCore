using System.Globalization;
using System.Text;
using System.Text.Json.Nodes;

namespace Medabots.Data.Scripts;

/// <summary>A command of the map script language (Catalog/script_commands.json, generated from the decomp).</summary>
public sealed record ScriptCommand(int Op, string Name, int Size, string? Kind, int? Target, IReadOnlyList<ScriptArg>? Args = null);

/// <summary>An argument of a command: its name, what it is (flag, message, area, walk...) and its width (2 = big endian).</summary>
public sealed record ScriptArg(string Name, string Kind, int Bytes);

/// <summary>
/// Map scripts as text, one command per line, branches by label:
/// <code>
/// L_0012:                          a label (any name; the disassembler names them by offset)
/// message 19, 102, 3               a command and its argument bytes
/// jump_unless_has_medal 4, @L_0012 a branch: its target argument is a label
/// switch_event_counter @L_1, @L_2  the jump table of the event counter
/// .db 0x00, 0xFF                   bytes no command reaches (padding, data)
/// ; comment
/// </code>
/// Branch arguments count from the byte after the opcode: 1 byte forward ("branch8", yes/no), 16 bits big endian
/// ("jump16", wraps around), the switch table as long as its smallest offset.
/// </summary>
public static class ScriptText
{
    private static readonly Lazy<ScriptCommand[]> Table = new(() =>
    {
        using var s = typeof(ScriptText).Assembly.GetManifestResourceStream("Medabots.Data.Catalog.script_commands.json")!;
        return JsonNode.Parse(s)!["commands"]!.AsArray().Select(c => new ScriptCommand(
            (int)c!["op"]!, (string)c["name"]!, (int)c["size"]!, (string?)c["kind"], (int?)c["target"],
            c["args"]?.AsArray().Select(a => new ScriptArg((string)a!["name"]!, (string)a["kind"]!, (int)a["bytes"]!)).ToArray())).ToArray();
    });

    public static IReadOnlyList<ScriptCommand> Commands => Table.Value;

    private static Dictionary<string, ScriptCommand>? _byName;

    public static ScriptCommand? ByName(string name) =>
        (_byName ??= Table.Value.ToDictionary(c => c.Name)).GetValueOrDefault(name);

    private sealed record Decoded(int At, ScriptCommand Command, byte[] Args, int[] Targets, int Length);

    private static Decoded? Decode(byte[] data, int at)
    {
        if (at >= data.Length || data[at] >= Table.Value.Length)
        {
            return null;
        }

        var cmd = Table.Value[data[at]];
        var start = at + 1;
        if (cmd.Kind == "switch")
        {
            var targets = new List<int>();
            var min = int.MaxValue;
            for (var k = 0; k < min && start + k < data.Length; k++)
            {
                var v = data[start + k];
                min = Math.Min(min, v);
                targets.Add(start + v);
            }

            return new Decoded(at, cmd, data[start..(start + targets.Count)], [.. targets], 1 + targets.Count);
        }

        if (start + cmd.Size > data.Length)
        {
            return null;
        }

        var args = data[start..(start + cmd.Size)];
        int[] t = cmd.Kind switch
        {
            "branch8" or "yesno" => [start + args[cmd.Target!.Value]],
            "jump16" => [(start + (args[cmd.Target!.Value] << 8 | args[cmd.Target.Value + 1])) & 0xFFFF],
            _ => [],
        };
        return new Decoded(at, cmd, args, t, 1 + cmd.Size);
    }

    /// <summary>Script bytes → text. Commands reachable from the start (and from every branch target) are decoded.</summary>
    public static string Disassemble(byte[] data)
    {
        var code = new SortedDictionary<int, Decoded>();
        var labels = new SortedSet<int>();
        var work = new Stack<int>();
        // per byte, the lowest start of a decoded command over it (-1: none): "inside a command" without a scan
        var covered = new int[data.Length];
        Array.Fill(covered, -1);
        work.Push(0);
        while (work.Count > 0)
        {
            var at = work.Pop();
            while (at < data.Length && !code.ContainsKey(at))
            {
                if (covered[at] is >= 0 and var c && c < at || Decode(data, at) is not { } d)
                {
                    break;
                }

                code[at] = d;
                for (var b = at; b < Math.Min(data.Length, at + d.Length); b++)
                {
                    covered[b] = covered[b] < 0 ? at : Math.Min(covered[b], at);
                }
                foreach (var t in d.Targets.Where(t => t < data.Length))
                {
                    labels.Add(t);
                    work.Push(t);
                }

                if (d.Command.Name is "end" or "jump")
                {
                    break;
                }

                at += d.Length;
            }
        }

        // a label only where a line starts (a command or a .db run that starts there)
        var sb = new StringBuilder();
        var pos = 0;
        var data8 = new List<byte>();

        void FlushData()
        {
            if (data8.Count > 0)
            {
                sb.Append(".db ").AppendJoin(", ", data8.Select(b => $"0x{b:X2}")).Append('\n');
                data8.Clear();
            }
        }

        while (pos < data.Length)
        {
            if (labels.Contains(pos))
            {
                FlushData();
                sb.Append($"L_{pos:X4}:\n");
            }

            if (code.TryGetValue(pos, out var d))
            {
                FlushData();
                sb.Append(d.Command.Name);
                var parts = new List<string>();
                if (d.Command.Kind == "switch")
                {
                    parts.AddRange(d.Targets.Select(Ref));
                }
                else if (d.Command.Args is { } spec)
                {
                    var k = 0;
                    foreach (var a in spec)
                    {
                        if (a.Kind == "label")
                        {
                            parts.Add(Ref(d.Targets[0]));
                        }
                        else
                        {
                            var v = a.Bytes == 2 ? d.Args[k] << 8 | d.Args[k + 1] : d.Args[k];
                            parts.Add(a.Kind == "walk" ? $"0x{v:X2}" : v.ToString(CultureInfo.InvariantCulture));
                        }

                        k += a.Bytes;
                    }
                }
                else
                {
                    for (var k = 0; k < d.Args.Length; k++)
                    {
                        if (d.Command.Kind is "branch8" or "yesno" && k == d.Command.Target)
                        {
                            parts.Add(Ref(d.Targets[0]));
                        }
                        else if (d.Command.Kind == "jump16" && k == d.Command.Target)
                        {
                            parts.Add(Ref(d.Targets[0]));
                            k++;
                        }
                        else
                        {
                            parts.Add(d.Args[k].ToString(CultureInfo.InvariantCulture));
                        }
                    }
                }

                if (parts.Count > 0)
                {
                    sb.Append(' ').AppendJoin(", ", parts);
                }

                sb.Append('\n');
                pos += d.Length;
                continue;
            }

            data8.Add(data[pos]);
            pos++;
            if (data8.Count == 16)
            {
                FlushData();
            }
        }

        FlushData();
        return sb.ToString();

        string Ref(int target) => target < data.Length && labels.Contains(target) && (code.ContainsKey(target) || !code.Keys.Any(k => k < target && k + code[k].Length > target))
            ? $"@L_{target:X4}"
            : $"@0x{target:X4}";
    }

    /// <summary>Text → script bytes (two passes: sizes and labels, then bytes).</summary>
    public static byte[] Assemble(string text, string where = "")
    {
        var lines = text.Replace("\r", "").Split('\n')
            .Select((l, i) => (Text: StripComment(l).Trim(), Line: i + 1)).Where(l => l.Text.Length > 0).ToList();
        var labels = new Dictionary<string, int>();
        var pos = 0;
        foreach (var (t, line) in lines)
        {
            if (t.EndsWith(':'))
            {
                labels[t[..^1]] = pos;
                continue;
            }

            pos += Size(t, where, line);
        }

        var outBytes = new List<byte>();
        foreach (var (t, line) in lines)
        {
            if (t.EndsWith(':'))
            {
                continue;
            }

            var (name, args) = Split(t);
            if (name == ".db")
            {
                outBytes.AddRange(args.Select(a => (byte)Number(a, where, line)));
                continue;
            }

            var cmd = ByName(name) ?? throw new FormatException($"{where}:{line}: unknown command '{name}'");
            var at = outBytes.Count;
            var start = at + 1;
            outBytes.Add((byte)cmd.Op);
            if (cmd.Kind == "switch")
            {
                foreach (var a in args)
                {
                    var off = Target(a, labels, where, line) - start;
                    if (off is < 0 or > 255)
                    {
                        throw new FormatException($"{where}:{line}: switch target out of reach ({off})");
                    }

                    outBytes.Add((byte)off);
                }

                continue;
            }

            var bytes = new List<byte>();
            if (cmd.Args is { } spec)
            {
                if (args.Count != spec.Count)
                {
                    throw new FormatException($"{where}:{line}: '{name}' takes {spec.Count} argument(s) ({string.Join(", ", spec.Select(x => x.Name))}), got {args.Count}");
                }

                for (var k = 0; k < spec.Count; k++)
                {
                    var a = args[k];
                    var target = a.StartsWith('@') ? Target(a, labels, where, line) : (int?)null;
                    var v = spec[k].Kind == "label"
                        ? (target ?? throw new FormatException($"{where}:{line}: '{spec[k].Name}' of '{name}' must be a label (@name)")) - start
                        : Number(a, where, line);
                    if (spec[k].Bytes == 2)
                    {
                        if (spec[k].Kind == "label")
                        {
                            v &= 0xFFFF;                // jump16 wraps around
                        }

                        if (v is < 0 or > 0xFFFF)
                        {
                            throw new FormatException($"{where}:{line}: '{spec[k].Name}' of '{name}' out of range ({v})");
                        }

                        bytes.Add((byte)(v >> 8));
                        bytes.Add((byte)v);
                    }
                    else
                    {
                        if (v is < 0 or > 255)
                        {
                            throw new FormatException(spec[k].Kind == "label"
                                ? $"{where}:{line}: '{name}' can only jump forward up to 255 bytes ({v})"
                                : $"{where}:{line}: '{spec[k].Name}' of '{name}' out of range ({v})");
                        }

                        bytes.Add((byte)v);
                    }
                }

                args = [];
            }

            for (var k = 0; k < args.Count; k++)
            {
                var a = args[k];
                if (a.StartsWith('@'))
                {
                    var target = Target(a, labels, where, line);
                    if (cmd.Kind == "jump16")
                    {
                        var off = (target - start) & 0xFFFF;
                        bytes.Add((byte)(off >> 8));
                        bytes.Add((byte)off);
                    }
                    else
                    {
                        var off = target - start;
                        if (off is < 0 or > 255)
                        {
                            throw new FormatException($"{where}:{line}: '{name}' can only jump forward up to 255 bytes ({off})");
                        }

                        bytes.Add((byte)off);
                    }
                }
                else
                {
                    bytes.Add((byte)Number(a, where, line));
                }
            }

            if (bytes.Count != cmd.Size)
            {
                throw new FormatException($"{where}:{line}: '{name}' takes {cmd.Size} byte(s), got {bytes.Count}");
            }

            outBytes.AddRange(bytes);
        }

        return [.. outBytes];
    }

    private static int Size(string t, string where, int line)
    {
        var (name, args) = Split(t);
        if (name == ".db")
        {
            return args.Count;
        }

        var cmd = ByName(name) ?? throw new FormatException($"{where}:{line}: unknown command '{name}'");
        return cmd.Kind == "switch" ? 1 + args.Count : 1 + cmd.Size;
    }

    private static (string Name, List<string> Args) Split(string t)
    {
        var space = t.IndexOf(' ');
        if (space < 0)
        {
            return (t, []);
        }

        return (t[..space], t[(space + 1)..].Split(',', StringSplitOptions.TrimEntries | StringSplitOptions.RemoveEmptyEntries).ToList());
    }

    private static int Target(string a, Dictionary<string, int> labels, string where, int line)
    {
        var name = a[1..];
        if (labels.TryGetValue(name, out var at))
        {
            return at;
        }

        return name.StartsWith("0x", StringComparison.OrdinalIgnoreCase) ? Convert.ToInt32(name, 16)
            : throw new FormatException($"{where}:{line}: unknown label '{name}'");
    }

    private static int Number(string a, string where, int line) =>
        a.StartsWith("0x", StringComparison.OrdinalIgnoreCase) ? Convert.ToInt32(a, 16)
        : int.TryParse(a, NumberStyles.Integer, CultureInfo.InvariantCulture, out var v) ? v
        : throw new FormatException($"{where}:{line}: '{a}' is not a number");

    private static string StripComment(string l)
    {
        var i = l.IndexOf(';');
        return i < 0 ? l : l[..i];
    }
}
