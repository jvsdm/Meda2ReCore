using System.Text.Json;
using System.Text.Json.Nodes;

namespace Medabots.Data.Mods;

/// <summary>
/// The languages of a mod's names (bots, Medals, rulesets): the four the game has, then any other the mod writes by
/// its code (Medabots-Native docs/MODS.md "names"). en-US is the one every other falls back on.
/// </summary>
public static class ModLangs
{
    public static readonly string[] Game = ["en-US", "pt-BR", "es", "ja"];

    /// <summary>What Meda2 ReCore takes (port_mod_lang): 2-3 letters, then parts of 2-8 letters or digits after '-'.</summary>
    public static bool Valid(string code)
    {
        var parts = code.Split('-');
        return code.Length < 12 && parts[0].Length is 2 or 3 && parts[0].All(char.IsAsciiLetter) &&
               parts.Skip(1).All(p => p.Length is >= 2 and <= 8 && p.All(char.IsAsciiLetterOrDigit));
    }

    /// <summary>The usual spelling: "PT-br" pt-BR, "zh-hant" zh-Hant.</summary>
    public static string Canon(string code) => string.Join('-', code.Trim().Replace('_', '-').Split('-').Select((p, i) =>
        i == 0 ? p.ToLowerInvariant() : p.Length == 2 ? p.ToUpperInvariant() :
        p.Length == 4 ? char.ToUpperInvariant(p[0]) + p[1..].ToLowerInvariant() : p));

    /// <summary>The game's languages, then the others this "names" has.</summary>
    public static List<string> Of(JsonNode? names) =>
        Game.Union((names as JsonObject)?.Select(p => p.Key) ?? [], StringComparer.OrdinalIgnoreCase).ToList();

    /// <summary>The game's languages, then every other one the mod uses: bots, Medals, lang/ folders.</summary>
    public static List<string> OfMod(string modRoot)
    {
        IEnumerable<string> all = Game;
        foreach (var dir in new[] { "bots", "medals" }.Select(d => Path.Combine(modRoot, d)).Where(Directory.Exists))
        {
            foreach (var f in Directory.EnumerateFiles(dir, "*.json"))
            {
                try
                {
                    all = all.Union(Of(JsonNode.Parse(File.ReadAllText(f))?["names"]), StringComparer.OrdinalIgnoreCase);
                }
                catch (Exception e) when (e is JsonException or InvalidOperationException)
                {
                    // a broken file says so in its own window
                }
            }
        }

        return all.Union(ModMessageFile.Langs(modRoot), StringComparer.OrdinalIgnoreCase).ToList();
    }

    /// <summary>The room a name takes in the game's codes: each stretch of Japanese letters is 2 more than its letters.</summary>
    public static int Room(string name)
    {
        var (n, kana) = (0, false);
        foreach (var c in name)
        {
            var k = c >= 0x3000;
            n += k && !kana ? 3 : 1;
            kana = k;
        }

        return n;
    }
}
