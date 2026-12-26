using System.Text;
using System.Text.Json.Nodes;
using System.Text.RegularExpressions;

namespace Medabots.Data.Mods;

/// <summary>What an import of a translation sheet did.</summary>
public sealed record TranslationImport(int Changed, int Same, List<string> NewLanguages, List<string> UnknownKeys, List<string> Problems);

/// <summary>
/// A Meda2 ReCore mod's lines as one sheet for translators (CSV, UTF-8, opens in Excel/LibreOffice/Google Sheets): a row
/// per key with where the game shows it (main.lua, events/, battles/), then a column per language. Importing writes back
/// only the cells that have text and changed; an empty cell leaves the line as it is, and a key the mod does not have is
/// reported, not added (the keys are the modder's).
/// </summary>
public static partial class ModTranslation
{
    public static readonly string[] DefaultLangs = ["en-US", "pt-BR", "es"];
    public const string KeyColumn = "key", ContextColumn = "where";

    /// <summary>The languages of the sheet: en-US, pt-BR, es, then any other the mod has.</summary>
    public static List<string> Langs(string modRoot) => DefaultLangs.Union(ModMessageFile.Langs(modRoot)).ToList();

    /// <summary>Where each key shows: main.lua's say/ask lines, events/ (bank=mod, id=N) and battles/ (speaker).</summary>
    public static Dictionary<string, List<string>> Contexts(string modRoot)
    {
        var where = new Dictionary<string, List<string>>();
        void Add(string key, string place)
        {
            if (!where.TryGetValue(key, out var list))
            {
                where[key] = list = [];
            }

            if (!list.Contains(place))
            {
                list.Add(place);
            }
        }

        var lua = Path.Combine(modRoot, "main.lua");
        if (File.Exists(lua))
        {
            var lines = File.ReadAllLines(lua);
            for (var i = 0; i < lines.Length; i++)
            {
                foreach (Match m in LuaSay().Matches(lines[i]))
                {
                    Add(m.Groups[3].Value, $"main.lua:{i + 1} {m.Groups[1].Value}");
                }
            }
        }

        var events = Path.Combine(modRoot, "events");
        if (Directory.Exists(events))
        {
            foreach (var file in Directory.EnumerateFiles(events, "*.evt").Order(StringComparer.Ordinal))
            {
                var lines = File.ReadAllLines(file);
                for (var i = 0; i < lines.Length; i++)
                {
                    foreach (Match m in EventLine().Matches(lines[i].Split(';')[0]))
                    {
                        Add(m.Groups[1].Value, $"events/{Path.GetFileName(file)}:{i + 1}");
                    }
                }
            }
        }

        foreach (var id in ModBattles.Ids(modRoot))
        {
            JsonObject battle;
            try
            {
                battle = ModBattles.Load(modRoot, id);
            }
            catch (System.Text.Json.JsonException)
            {
                continue;
            }

            if (battle["speaker"] is JsonObject sp)
            {
                foreach (var part in ModBattles.SpeakerParts)
                {
                    if (sp[part] is JsonValue v && v.TryGetValue<string>(out var key))
                    {
                        Add(key, part == "name" ? $"battle {id:D3}: name, {ModBattles.NameMax} characters at most" : $"battle {id:D3}: {part} the battle");
                    }
                }
            }
        }

        return where;
    }

    /// <summary>Writes the sheet: key, where, then a column per language (an empty cell: that language lacks it).</summary>
    public static int Export(string modRoot, string csvPath)
    {
        var langs = Langs(modRoot);
        var files = langs.ToDictionary(l => l, l => ModMessageFile.Load(ModMessageFile.FileOf(modRoot, l)));
        var keys = langs.SelectMany(l => files[l].Keys).Distinct().ToList();
        var where = Contexts(modRoot);
        var sb = new StringBuilder();
        Row(sb, [KeyColumn, ContextColumn, .. langs]);
        foreach (var key in keys)
        {
            Row(sb, [key, string.Join("; ", where.GetValueOrDefault(key) ?? []), .. langs.Select(l => files[l].Get(key) ?? "")]);
        }

        File.WriteAllText(csvPath, sb.ToString(), new UTF8Encoding(true)); // the BOM: Excel reads it as UTF-8
        return keys.Count;
    }

    /// <summary>
    /// Reads a sheet back: per language column, a cell with text that differs from the mod's is written (a new
    /// language gets its lang/&lt;code&gt;/messages.txt). Keys the mod has in no language are reported and skipped.
    /// </summary>
    public static TranslationImport Import(string modRoot, string csvPath)
    {
        var rows = Read(File.ReadAllText(csvPath));
        var problems = new List<string>();
        if (rows.Count == 0 || rows[0].Count < 2 || rows[0][0].Trim() != KeyColumn)
        {
            throw new FormatException($"the first row must be the header: {KeyColumn}, {ContextColumn}, then the languages (as Export writes it)");
        }

        var header = rows[0].Select(h => h.Trim()).ToList();
        var langCols = Enumerable.Range(0, header.Count).Where(i => i > 0 && header[i] != ContextColumn && header[i].Length > 0).ToList();
        var bad = langCols.Where(i => !LangCode().IsMatch(header[i])).Select(i => header[i]).ToList();
        if (bad.Count > 0)
        {
            throw new FormatException($"not a language code: {string.Join(", ", bad)} (en-US, pt-BR, es, fr…)");
        }

        var existing = ModMessageFile.Langs(modRoot);
        var files = langCols.ToDictionary(i => i, i => ModMessageFile.Load(ModMessageFile.FileOf(modRoot, header[i])));
        var known = Langs(modRoot).SelectMany(l => ModMessageFile.Load(ModMessageFile.FileOf(modRoot, l)).Keys).ToHashSet();
        int changed = 0, same = 0;
        var unknown = new List<string>();
        for (var r = 1; r < rows.Count; r++)
        {
            var row = rows[r];
            var key = row.Count > 0 ? row[0].Trim() : "";
            if (key.Length == 0)
            {
                continue;
            }

            if (!known.Contains(key))
            {
                unknown.Add(key);
                continue;
            }

            foreach (var i in langCols)
            {
                var text = i < row.Count ? row[i] : "";
                if (text.Length == 0)
                {
                    continue;
                }

                if (text.Contains('\n'))
                {
                    problems.Add($"row {r + 1}, {header[i]}: a line break in the cell (use | for a new line, || for a new box); left as it was");
                    continue;
                }

                if (files[i].Get(key) == text)
                {
                    same++;
                    continue;
                }

                files[i].Set(key, text);
                changed++;
            }
        }

        foreach (var f in files.Values)
        {
            f.Save();
        }

        var added = langCols.Select(i => header[i]).Where(l => !existing.Contains(l) && File.Exists(ModMessageFile.FileOf(modRoot, l))).ToList();
        return new TranslationImport(changed, same, added, unknown, problems);
    }

    private static void Row(StringBuilder sb, IEnumerable<string> cells)
    {
        sb.Append(string.Join(",", cells.Select(c => c.IndexOfAny([',', '"', '\n', '\r']) >= 0 || c.StartsWith(' ') || c.EndsWith(' ') ? "\"" + c.Replace("\"", "\"\"") + "\"" : c)));
        sb.Append("\r\n");
    }

    /// <summary>RFC 4180 CSV: quoted cells may hold commas, quotes ("") and line breaks; ';' as the separator too.</summary>
    public static List<List<string>> Read(string text)
    {
        if (text.StartsWith('﻿'))
        {
            text = text[1..];
        }

        // a sheet saved by a spreadsheet in a locale with ',' decimals uses ';'
        var firstLine = text.Split('\n')[0];
        var sep = firstLine.Count(c => c == ';') > firstLine.Count(c => c == ',') ? ';' : ',';
        var rows = new List<List<string>>();
        var row = new List<string>();
        var cell = new StringBuilder();
        var quoted = false;
        for (var i = 0; i < text.Length; i++)
        {
            var c = text[i];
            if (quoted)
            {
                if (c == '"' && i + 1 < text.Length && text[i + 1] == '"')
                {
                    cell.Append('"');
                    i++;
                }
                else if (c == '"')
                {
                    quoted = false;
                }
                else if (c != '\r')
                {
                    cell.Append(c);
                }
            }
            else if (c == '"' && cell.Length == 0)
            {
                quoted = true;
            }
            else if (c == sep)
            {
                row.Add(cell.ToString());
                cell.Clear();
            }
            else if (c == '\n')
            {
                row.Add(cell.ToString());
                cell.Clear();
                rows.Add(row);
                row = [];
            }
            else if (c != '\r')
            {
                cell.Append(c);
            }
        }

        if (cell.Length > 0 || row.Count > 0)
        {
            row.Add(cell.ToString());
            rows.Add(row);
        }

        return rows;
    }

    [GeneratedRegex(@"\b(say|ask)\s*\(\s*([""'])(.+?)\2")]
    private static partial Regex LuaSay();

    [GeneratedRegex(@"bank\s*=\s*mod\s*,\s*id\s*=\s*(\d+)", RegexOptions.IgnoreCase)]
    private static partial Regex EventLine();

    [GeneratedRegex(@"^[a-z]{2,3}(-[A-Za-z0-9]{2,8})*$")]
    private static partial Regex LangCode();
}
