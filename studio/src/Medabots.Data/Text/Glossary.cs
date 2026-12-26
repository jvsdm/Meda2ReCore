using System.Text;
using System.Text.Json.Nodes;
using System.Text.RegularExpressions;
using Medabots.Data.Database;
using Medabots.Data.Mods;

namespace Medabots.Data.Text;

/// <summary>A term of the game (or of the mod) in each language: en-US, es, pt-BR, ja ("" when that one has none).</summary>
public sealed record GlossaryTerm(string Group, int Id, Dictionary<string, string> Text)
{
    public string Of(string lang) => Text.GetValueOrDefault(lang) ?? "";
}

/// <summary>
/// The names a translator keeps the same everywhere (docs/PLANO_FERRAMENTAS.md, "Glossário por idioma"): the game's
/// Medals, skills, leg and skill types, attributes, Medaforces, items, places, part kinds, battlefields and opponents
/// (en-US from the Rokusho US ROM; es, pt-BR, ja from the translation project's translation/&lt;lang&gt;/text/tables),
/// then the mod's bots and new Medals (their "names").
/// </summary>
public static partial class Glossary
{
    public static readonly string[] Langs = ["en-US", "es", "pt-BR", "ja"];

    /// <summary>The group, the table's symbol (its file in the translation project), its pointer table in the ROM, the count.</summary>
    public static readonly (string Group, string Table, int At, int Count)[] Tables =
    [
        ("Medals", "gMedalNames", 0x3B6410, 30),
        ("Skills", "gSkillNames", 0x3BE6E8, 60),
        ("Leg types", "gLegTypeNames", 0x3BE97C, 7),
        ("Skill types", "gSkillTypeNames", 0x3B6EC8, 8),
        ("Attributes", "gAttributeNames", 0x3B656C, 27),
        ("Medaforces", "gMedaforceNames", 0x3B7338, 52),
        ("Items", "gItemNames", 0x484444, 64),
        ("Places", "gTownMapPlaceNames", 0x485504, 10),
        ("Part kinds", "gPartKindNames", 0x3C6DE8, 4),
        ("Battlefields", "gBattlefieldNames", 0x3BE9E8, 11),
        ("Opponents", "gOpponentNames", 0x3C3F38, 96),
    ];

    public static List<GlossaryTerm> Read(ReadOnlySpan<byte> rom, string? translationDir, string? modRoot, MedabotDatabase? db = null)
    {
        var list = new List<GlossaryTerm>();
        foreach (var (group, table, at, count) in Tables)
        {
            var en = table == "gTownMapPlaceNames" ? Messages(rom, at, count) : MedabotDatabase.ReadNames(rom, at, count);
            var others = Langs.Skip(1).ToDictionary(l => l, l => FromProject(translationDir, l, table));
            for (var i = 0; i < count; i++)
            {
                var text = new Dictionary<string, string> { ["en-US"] = Clean(en[i]) };
                foreach (var (lang, names) in others)
                {
                    text[lang] = i < names.Count ? Clean(names[i]) : "";
                }

                list.Add(new GlossaryTerm(group, i, text));
            }
        }

        if (db is not null)
        {
            var ja = FromProject(translationDir, "ja", "gMedabotNames", "names");
            for (var b = 0; b < db.Count; b++)
            {
                var name = db.BotNames.Text(b);
                list.Add(new GlossaryTerm("Medabots", b, new Dictionary<string, string>
                {
                    ["en-US"] = name, ["es"] = name, ["pt-BR"] = name, ["ja"] = b < ja.Count ? Clean(ja[b]) : "", // the EU/US names stay in es and pt-BR
                }));
            }
        }

        if (modRoot is not null)
        {
            var n = 0;
            foreach (var (key, path) in ModBots.Files(modRoot))
            {
                try
                {
                    var bot = ModBots.Load(path);
                    list.Add(new GlossaryTerm("The mod's bots", n++, Langs.ToDictionary(l => l, l => ModBots.Name(bot, l, 0))) );
                }
                catch (System.Text.Json.JsonException)
                {
                }
            }

            foreach (var id in ModMedals.NewIds(modRoot))
            {
                try
                {
                    var names = ModMedals.Load(modRoot, id)["names"] as JsonObject;
                    list.Add(new GlossaryTerm("The mod's Medals", id, Langs.ToDictionary(l => l, l => (string?)names?[l] ?? "")));
                }
                catch (System.Text.Json.JsonException)
                {
                }
            }
        }

        return list;
    }

    /// <summary>A pointer table of messages (a header and controls before the text): each one whole.</summary>
    private static string[] Messages(ReadOnlySpan<byte> rom, int at, int count)
    {
        var list = new string[count];
        for (var i = 0; i < count; i++)
        {
            var p = System.Buffers.Binary.BinaryPrimitives.ReadInt32LittleEndian(rom[(at + 4 * i)..]) - 0x08000000;
            list[i] = p < 0 || p >= rom.Length ? "" : TextCodec.Decode(rom.Slice(p, TextCodec.Length(rom, p)).ToArray());
        }

        return list;
    }

    /// <summary>A table's names in lang from the translation project ([] when it has none).</summary>
    /// <summary>The game's Japanese names from the translation project, by bot id: the bot, head, right arm, left arm, legs ("" unknown).</summary>
    public static string[] JapaneseNames(string? translationDir, int bot)
    {
        var bots = FromProject(translationDir, "ja", "gMedabotNames", "names");
        var parts = FromProject(translationDir, "ja", "gMedapartNames", "names");
        return Enumerable.Range(0, 5).Select(k => k == 0 ? (bot < bots.Count ? Clean(bots[bot]) : "")
                                                         : bot * 4 + k - 1 < parts.Count ? Clean(parts[bot * 4 + k - 1]) : "").ToArray();
    }

    private static List<string> FromProject(string? dir, string lang, string table, string folder = "tables")
    {
        var path = dir is null ? "" : Path.Combine(dir, "translation", lang, "text", folder, table + ".json");
        if (!File.Exists(path))
        {
            return [];
        }

        try
        {
            return (JsonNode.Parse(File.ReadAllText(path))?["messages"] as JsonArray)?.Select(m => (string?)m ?? "").ToList() ?? [];
        }
        catch (System.Text.Json.JsonException)
        {
            return [];
        }
    }

    /// <summary>A name as a reader sees it: a place's quoted name ("Riverview" of its whole message), no controls.</summary>
    public static string Clean(string s)
    {
        if (Quoted().Match(s) is { Success: true } q)
        {
            return q.Groups[1].Value.Trim();
        }

        return Spaces().Replace(Tags().Replace(s.Split('|')[0], " "), " ").Trim();
    }

    /// <summary>The glossary as CSV (group, id, then one column per language), for a spreadsheet.</summary>
    public static string ToCsv(IEnumerable<GlossaryTerm> terms)
    {
        static string Cell(string v) => v.Contains(',') || v.Contains('"') ? "\"" + v.Replace("\"", "\"\"") + "\"" : v;
        var sb = new StringBuilder("group,id," + string.Join(",", Langs) + "\n");
        foreach (var t in terms)
        {
            sb.Append(Cell(t.Group)).Append(',').Append(t.Id).Append(',').Append(string.Join(",", Langs.Select(l => Cell(t.Of(l))))).Append('\n');
        }

        return sb.ToString();
    }

    [GeneratedRegex("\"([^\"]+)\"")]
    private static partial Regex Quoted();

    [GeneratedRegex("<[^>]*>")]
    private static partial Regex Tags();

    [GeneratedRegex(@"\s+")]
    private static partial Regex Spaces();
}
