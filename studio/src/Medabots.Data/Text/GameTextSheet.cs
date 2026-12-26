using System.Text;
using Medabots.Data.Mods;
using Medabots.Data.Project;

namespace Medabots.Data.Text;

/// <summary>What an import of the game's lines did: lines changed, lines the same, and lines refused (with why).</summary>
public sealed record GameTextImport(int Changed, int Same, List<string> Problems);

/// <summary>
/// The game's lines of a ROM project as a sheet (docs/PLANO_FERRAMENTAS.md, "falas do jogo em CSV"): bank (as the
/// scripts write it, 2-17), id, the text in the Studio's notation, and a note (a line that shares another's text).
/// Edited in a spreadsheet or a translation tool and read back: each text that differs goes into its bank
/// (data/text/bank_NN.txt on Save), checked by the game's encoder.
/// </summary>
public static class GameTextSheet
{
    public static readonly string[] Header = ["bank", "id", "text", "note"];

    public static int Export(ProjectStory story, string csvPath)
    {
        var sb = new StringBuilder();
        Row(sb, Header);
        var n = 0;
        foreach (var bank in story.Text.Banks)
        {
            var scriptBank = bank.Index + 2;
            foreach (var e in bank.Entries)
            {
                if (e.Raw is not null)
                {
                    continue;
                }

                var note = e.SameAs is { } same ? $"same text as @{same}: edit that one" : "";
                Row(sb, [scriptBank.ToString(), e.Id.ToString(), story.Message(scriptBank, e.Id) ?? "", note]);
                n++;
            }
        }

        File.WriteAllText(csvPath, sb.ToString(), new UTF8Encoding(true)); // the BOM: a spreadsheet reads it as UTF-8
        return n;
    }

    public static GameTextImport Import(ProjectStory story, string csvPath)
    {
        var rows = ModTranslation.Read(File.ReadAllText(csvPath));
        if (rows.Count == 0 || rows[0].Count < 3 || rows[0][0].Trim() != "bank" || rows[0][1].Trim() != "id" || rows[0][2].Trim() != "text")
        {
            throw new FormatException("the first row must be the header: bank, id, text (as Export writes it)");
        }

        return Apply(story, rows.Skip(1));
    }

    /// <summary>Rows of bank, id, text into the story: each text that differs, checked by the game's encoder.</summary>
    private static GameTextImport Apply(ProjectStory story, IEnumerable<List<string>> rows)
    {
        int changed = 0, same = 0;
        var problems = new List<string>();
        foreach (var row in rows)
        {
            if (row.Count < 3 || row.All(c => c.Length == 0))
            {
                continue;
            }

            if (!int.TryParse(row[0], out var bank) || !int.TryParse(row[1], out var id) || story.MessageCount(bank) <= id || id < 0)
            {
                problems.Add($"{row[0]} @{row[1]}: no such line");
                continue;
            }

            var now = story.Message(bank, id);
            if (now is null)
            {
                problems.Add($"bank {bank} @{id}: not a line");
                continue;
            }

            var text = row[2].Replace("\r", "");
            if (text == now)
            {
                same++;
                continue;
            }

            if (story.Text.Banks[bank - 2].Entries[id].SameAs is { } shared)
            {
                problems.Add($"bank {bank} @{id}: shares @{shared}'s text; change @{shared}");
                continue;
            }

            try
            {
                story.SetMessage(bank, id, text);
                changed++;
            }
            catch (FormatException e)
            {
                problems.Add($"bank {bank} @{id}: {e.Message}");
            }
        }

        return new GameTextImport(changed, same, problems);
    }

    // ---- PO (gettext): for Poedit, Weblate, Crowdin; msgctxt "bank N @id", msgid the game's text, msgstr the new ----

    public static int ExportPo(ProjectStory story, string poPath)
    {
        var sb = new StringBuilder("msgid \"\"\nmsgstr \"\"\n\"Content-Type: text/plain; charset=UTF-8\\n\"\n\"X-Generator: Meda2Studio\\n\"\n\n");
        var n = 0;
        foreach (var bank in story.Text.Banks)
        {
            var scriptBank = bank.Index + 2;
            foreach (var e in bank.Entries.Where(e => e.Raw is null && e.SameAs is null))
            {
                if (story.Message(scriptBank, e.Id) is not { Length: > 0 } text)
                {
                    continue;
                }

                sb.Append($"msgctxt \"bank {scriptBank} @{e.Id}\"\nmsgid {PoQuote(text)}\nmsgstr \"\"\n\n");
                n++;
            }
        }

        File.WriteAllText(poPath, sb.ToString(), new UTF8Encoding(false));
        return n;
    }

    /// <summary>Each entry with a msgstr (an empty one is "not translated": the game's line stays).</summary>
    public static GameTextImport ImportPo(ProjectStory story, string poPath)
    {
        var rows = new List<List<string>>();
        string? ctx = null, key = null;
        var str = new StringBuilder();
        void Flush()
        {
            if (ctx is { } c && System.Text.RegularExpressions.Regex.Match(c, @"^bank (\d+) @(\d+)$") is { Success: true } m && str.Length > 0)
            {
                rows.Add([m.Groups[1].Value, m.Groups[2].Value, str.ToString()]);
            }

            (ctx, key) = (null, null);
            str.Clear();
        }

        foreach (var raw in File.ReadAllLines(poPath))
        {
            var line = raw.Trim();
            if (line.StartsWith("msgctxt "))
            {
                Flush();
                ctx = PoUnquote(line[8..]);
                key = "ctx";
            }
            else if (line.StartsWith("msgid "))
            {
                key = "id";
            }
            else if (line.StartsWith("msgstr "))
            {
                key = "str";
                str.Append(PoUnquote(line[7..]));
            }
            else if (line.StartsWith('"'))
            {
                if (key == "str")
                {
                    str.Append(PoUnquote(line));
                }
                else if (key == "ctx")
                {
                    ctx += PoUnquote(line);
                }
            }
        }

        Flush();
        return Apply(story, rows);
    }

    private static string PoQuote(string s)
    {
        var body = s.Replace("\\", "\\\\").Replace("\"", "\\\"").Replace("\t", "\\t");
        var lines = body.Split('\n');
        return lines.Length == 1 ? $"\"{body}\"" : "\"\"\n" + string.Join("\n", lines.Select((l, i) => $"\"{l}{(i < lines.Length - 1 ? "\\n" : "")}\""));
    }

    private static string PoUnquote(string q)
    {
        q = q.Trim();
        if (q.Length < 2 || q[0] != '"' || q[^1] != '"')
        {
            return "";
        }

        var sb = new StringBuilder();
        for (var i = 1; i < q.Length - 1; i++)
        {
            if (q[i] == '\\' && i + 1 < q.Length - 1)
            {
                i++;
                sb.Append(q[i] switch { 'n' => '\n', 't' => '\t', var c => c });
            }
            else
            {
                sb.Append(q[i]);
            }
        }

        return sb.ToString();
    }

    private static void Row(StringBuilder sb, IEnumerable<string> cells)
    {
        sb.Append(string.Join(",", cells.Select(c => c.Contains(',') || c.Contains('"') || c.Contains('\n') ? "\"" + c.Replace("\"", "\"\"") + "\"" : c)));
        sb.Append("\r\n");
    }
}
