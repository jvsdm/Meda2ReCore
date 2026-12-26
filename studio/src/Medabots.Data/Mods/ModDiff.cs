using System.Text.Json.Nodes;

namespace Medabots.Data.Mods;

/// <summary>What one file of a mod became in the other: Added, Removed or Changed, with what changed inside it.</summary>
public sealed record ModChange(string Group, string File, string Kind, List<string> Details);

/// <summary>
/// The difference between two mod folders (docs/PLANO_FERRAMENTAS.md, "Diferença entre dois mods"), to review a
/// contribution or a new version: file by file, grouped by the mod's folders (bots, battles, maps, lang, …); inside a
/// .json each key that changed ("opponents[0].level: 7 → 9"), inside lang/*/messages.txt each line, the rest (pictures,
/// songs, scripts' bytes) by their bytes.
/// </summary>
public static class ModDiff
{
    public const int MaxDetails = 40;

    public static List<ModChange> Compare(string before, string after)
    {
        var a = Files(before);
        var b = Files(after);
        var list = new List<ModChange>();
        foreach (var rel in a.Keys.Union(b.Keys).Order(StringComparer.OrdinalIgnoreCase))
        {
            var group = rel.Contains('/') ? rel[..rel.IndexOf('/')] : "(the mod's folder)";
            if (!b.ContainsKey(rel))
            {
                list.Add(new ModChange(group, rel, "Removed", []));
                continue;
            }

            if (!a.ContainsKey(rel))
            {
                list.Add(new ModChange(group, rel, "Added", []));
                continue;
            }

            var (x, y) = (File.ReadAllBytes(a[rel]), File.ReadAllBytes(b[rel]));
            if (x.AsSpan().SequenceEqual(y))
            {
                continue;
            }

            var details = rel.EndsWith(".json", StringComparison.OrdinalIgnoreCase) ? JsonChanges(x, y)
                : rel.EndsWith("messages.txt", StringComparison.OrdinalIgnoreCase) ? LineChanges(a[rel], b[rel])
                : [$"{x.Length} → {y.Length} bytes"];
            if (details.Count == 0)
            {
                details.Add("only spacing or order");
            }

            if (details.Count > MaxDetails)
            {
                var more = details.Count - MaxDetails;
                details = [.. details.Take(MaxDetails), $"… and {more} more"];
            }

            list.Add(new ModChange(group, rel, "Changed", details));
        }

        return list;
    }

    private static Dictionary<string, string> Files(string root) =>
        Directory.EnumerateFiles(root, "*", SearchOption.AllDirectories)
            .Select(f => (Rel: Path.GetRelativePath(root, f).Replace('\\', '/'), Full: f))
            .Where(f => !f.Rel.Split('/').Any(p => p.StartsWith('.')))
            .ToDictionary(f => f.Rel, f => f.Full, StringComparer.OrdinalIgnoreCase);

    public static List<string> JsonChanges(byte[] x, byte[] y)
    {
        Dictionary<string, string> Flat(byte[] bytes)
        {
            var d = new Dictionary<string, string>();
            try
            {
                Walk(JsonNode.Parse(bytes), "", d);
            }
            catch (System.Text.Json.JsonException)
            {
                d["(not JSON)"] = $"{bytes.Length} bytes";
            }

            return d;
        }

        var (a, b) = (Flat(x), Flat(y));
        var list = new List<string>();
        foreach (var k in a.Keys.Union(b.Keys))
        {
            var (had, has) = (a.GetValueOrDefault(k), b.GetValueOrDefault(k));
            if (had == has)
            {
                continue;
            }

            list.Add(had is null ? $"{k}: + {has}" : has is null ? $"{k}: − {had}" : $"{k}: {had} → {has}");
        }

        return list;
    }

    /// <summary>The leaves of a JSON document by path ("opponents[1].bot"); a list of numbers stays one leaf.</summary>
    private static void Walk(JsonNode? n, string path, Dictionary<string, string> d)
    {
        switch (n)
        {
            case JsonObject o:
                foreach (var (k, v) in o)
                {
                    Walk(v, path.Length == 0 ? k : $"{path}.{k}", d);
                }

                break;
            case JsonArray arr when arr.All(e => e is JsonValue):
                d[path] = arr.ToJsonString();
                break;
            case JsonArray arr:
                for (var i = 0; i < arr.Count; i++)
                {
                    Walk(arr[i], $"{path}[{i}]", d);
                }

                break;
            default:
                d[path] = n?.ToJsonString() ?? "null";
                break;
        }
    }

    private static List<string> LineChanges(string a, string b)
    {
        var (x, y) = (ModMessageFile.Load(a), ModMessageFile.Load(b));
        var list = new List<string>();
        foreach (var k in x.Keys.Union(y.Keys))
        {
            var (had, has) = (x.Get(k), y.Get(k));
            if (had == has)
            {
                continue;
            }

            list.Add(had is null ? $"{k}: + {has}" : has is null ? $"{k}: − {had}" : $"{k}: {had} → {has}");
        }

        return list;
    }
}
