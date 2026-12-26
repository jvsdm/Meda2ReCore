using System.Text;
using System.Text.Json.Nodes;
using Medabots.Data.Database;
using Medabots.Data.Mods;
using Medabots.Data.Project;

namespace Medabots.Data.Rom;

/// <summary>
/// The difference between two Rokusho (USA) ROMs (docs/PLANO_FERRAMENTAS.md, "Diferença entre duas ROMs"), to see
/// what a hack or a build changed: what the game's tables say (Medabots, Robattles, lines) and, under it all, the
/// bytes that changed, by the name of the ROM they fall in (RomSymbols). Shown like the mods' (ModChange).
/// </summary>
public static class RomDiff
{
    /// <summary>Byte runs that differ, joined when less than <paramref name="gap"/> equal bytes lie between.</summary>
    public static List<(int Start, int End)> Ranges(ReadOnlySpan<byte> a, ReadOnlySpan<byte> b, int gap = 8)
    {
        var list = new List<(int, int)>();
        var n = Math.Min(a.Length, b.Length);
        var i = 0;
        while (i < n)
        {
            // whole words first: most of an 8-16 MiB ROM is the same
            if (i + 8 <= n && a.Slice(i, 8).SequenceEqual(b.Slice(i, 8)))
            {
                i += 8;
                continue;
            }

            if (a[i] == b[i])
            {
                i++;
                continue;
            }

            var start = i;
            var end = i + 1;
            for (var j = i + 1; j < n && j - end < gap; j++)
            {
                if (a[j] != b[j])
                {
                    end = j + 1;
                }
            }

            list.Add((start, end));
            i = end;
        }

        return list;
    }

    public static List<ModChange> Compare(byte[] a, byte[] b, RomSymbols? syms = null)
    {
        syms ??= RomSymbols.RokushoUs;
        var list = new List<ModChange>();
        if (a.Length != b.Length)
        {
            list.Add(new ModChange("Size", "the ROM", "Changed", [$"{a.Length:N0} → {b.Length:N0} bytes"]));
        }

        Tables(a, b, list);

        var ranges = Ranges(a, b);
        foreach (var group in ranges.GroupBy(r => syms.At(r.Start)?.Name ?? "(before the first name)"))
        {
            var details = new List<string>();
            foreach (var (s, e) in group)
            {
                var n = e - s;
                details.Add(n <= 8
                    ? $"0x{s:X6} ({syms.Describe(s)}): {Convert.ToHexString(a, s, n)} → {Convert.ToHexString(b, s, n)}"
                    : $"0x{s:X6}-0x{e - 1:X6} ({syms.Describe(s)}): {n:N0} bytes");
            }

            list.Add(new ModChange("Bytes, by the name they fall in", group.Key, "Changed", Cap(details)));
        }

        if (b.Length > a.Length)
        {
            list.Add(new ModChange("Bytes, by the name they fall in", "past the end of the first ROM", "Added", [$"0x{a.Length:X6}-0x{b.Length - 1:X6}"]));
        }

        return list;
    }

    private static List<string> Cap(List<string> d) =>
        d.Count <= ModDiff.MaxDetails ? d : [.. d.Take(ModDiff.MaxDetails), $"… and {d.Count - ModDiff.MaxDetails} more"];

    /// <summary>What the game's tables say changed: each Medabot's json, each battle's fields, each line's text.</summary>
    private static void Tables(byte[] a, byte[] b, List<ModChange> list)
    {
        static byte[] Bytes(JsonNode n) => Encoding.UTF8.GetBytes(n.ToJsonString());

        try
        {
            var (da, db) = (MedabotDatabase.Extract(a), MedabotDatabase.Extract(b));
            for (var id = 0; id < MedabotDatabase.Models; id++)
            {
                var changes = ModDiff.JsonChanges(Bytes(da.ToJson(id)), Bytes(db.ToJson(id)));
                if (changes.Count > 0)
                {
                    list.Add(new ModChange("Medabots", $"{id:D3}  {da.BotNames.Text(id)}", "Changed", Cap(changes)));
                }
            }
        }
        catch (Exception e) when (e is ArgumentException or IndexOutOfRangeException or InvalidDataException)
        {
            list.Add(new ModChange("Medabots", "(could not be read)", "Changed", [e.Message]));
        }

        var (ga, gb) = (ModBattles.ReadGame(a), ModBattles.ReadGame(b));
        for (var id = 0; id < Math.Max(ga.Count, gb.Count); id++)
        {
            if (id >= ga.Count || id >= gb.Count)
            {
                list.Add(new ModChange("Robattles", $"{id:D3}", id >= ga.Count ? "Added" : "Removed", []));
                continue;
            }

            var changes = ModDiff.JsonChanges(Bytes(BattleJson(ga[id])), Bytes(BattleJson(gb[id])));
            if (changes.Count > 0)
            {
                list.Add(new ModChange("Robattles", $"{id:D3}", "Changed", Cap(changes)));
            }
        }

        try
        {
            var (sa, sb) = (ProjectStory.FromRom(a), ProjectStory.FromRom(b));
            foreach (var bank in sa.Text.Banks)
            {
                var scriptBank = bank.Index + 2;
                var changes = new List<string>();
                foreach (var e in bank.Entries.Where(e => e.Raw is null))
                {
                    var (x, y) = (sa.Message(scriptBank, e.Id), sb.Message(scriptBank, e.Id));
                    if (x != y)
                    {
                        changes.Add($"@{e.Id}: {Short(x)} → {Short(y)}");
                    }
                }

                if (changes.Count > 0)
                {
                    list.Add(new ModChange("Lines", $"bank {scriptBank}", "Changed", Cap(changes)));
                }
            }
        }
        catch (Exception e) when (e is ArgumentException or IndexOutOfRangeException or InvalidDataException or FormatException)
        {
            list.Add(new ModChange("Lines", "(could not be read)", "Changed", [e.Message]));
        }
    }

    private static string Short(string? s) => s is null ? "(none)" : s.Length > 60 ? $"\"{s[..60]}…\"" : $"\"{s}\"";

    /// <summary>A battle's record as the keys a mod's file uses (and count, the parts of each opponent).</summary>
    public static JsonObject BattleJson(GameBattle g)
    {
        var opps = new JsonArray();
        foreach (var o in g.Opponents.Take(Math.Clamp(g.Count, 1, 3)))
        {
            var op = new JsonObject();
            for (var k = 0; k < 4; k++)
            {
                op[ModBattles.PartKeys[k]] = o.Parts[k];
            }

            op["medal"] = o.Medal;
            op["level"] = o.Level;
            op["rotation"] = new JsonArray(o.Rotation.Select(r => (JsonNode)JsonValue.Create(r is >= 0 and <= 7 ? ModBattles.ActionKeys[r] : r.ToString())!).ToArray());
            op["rotation_loop"] = o.RotationLoop;
            opps.Add(op);
        }

        return new JsonObject
        {
            ["message"] = g.Message, ["rubberobo"] = g.Rubberobo, ["count"] = g.Count, ["fixed_parts"] = g.FixedParts, ["opponents"] = opps,
        };
    }
}
