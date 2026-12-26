using System.Text;
using System.Text.RegularExpressions;
using Medabots.Data.Text;

namespace Medabots.Data.Mods;

/// <summary>
/// A Meda2 ReCore mod's lines (docs/MODS.md, "Lines"): lang/&lt;code&gt;/messages.txt, one line each, "key = text";
/// '#' starts a comment. The text is in the game's font with "|" a new line, "||" a new box and &lt;FB 00 13 00&gt; raw
/// bytes. A file is kept line by line, so comments, blank lines and the order survive an edit.
/// </summary>
public sealed partial class ModMessageFile
{
    private sealed class Line
    {
        public string? Key;
        public string Text = "";
        public string Raw = "";
    }

    private readonly List<Line> _lines = [];

    public string Path { get; }
    public bool Changed { get; private set; }

    private ModMessageFile(string path) => Path = path;

    public static ModMessageFile Load(string path)
    {
        var f = new ModMessageFile(path);
        if (File.Exists(path))
        {
            foreach (var raw in File.ReadAllText(path).Replace("\r\n", "\n").Split('\n'))
            {
                var line = new Line { Raw = raw };
                var t = raw.TrimStart();
                var eq = raw.IndexOf(" = ", StringComparison.Ordinal);
                if (t.Length > 0 && t[0] != '#' && eq > 0)
                {
                    line.Key = raw[..eq].Trim();
                    line.Text = raw[(eq + 3)..];
                }

                f._lines.Add(line);
            }

            if (f._lines.Count > 0 && f._lines[^1].Raw.Length == 0 && f._lines[^1].Key is null)
            {
                f._lines.RemoveAt(f._lines.Count - 1); // the file's last newline
            }
        }

        return f;
    }

    /// <summary>The keys in file order (a repeated key once).</summary>
    public List<string> Keys => _lines.Where(l => l.Key is not null).Select(l => l.Key!).Distinct().ToList();

    /// <summary>Lines the game refuses ("a line is key = text"), with their line numbers.</summary>
    public List<(int Line, string Raw)> Bad =>
        _lines.Select((l, i) => (l, i)).Where(t => t.l.Key is null && t.l.Raw.Trim().Length > 0 && !t.l.Raw.TrimStart().StartsWith('#'))
            .Select(t => (t.i + 1, t.l.Raw)).ToList();

    public string? Get(string key) => _lines.FirstOrDefault(l => l.Key == key)?.Text;

    /// <summary>Sets a key's text (a new key goes at the end); an empty text takes the key out of this language.</summary>
    public void Set(string key, string text)
    {
        var line = _lines.FirstOrDefault(l => l.Key == key);
        if (text.Length == 0)
        {
            if (line is not null)
            {
                _lines.RemoveAll(l => l.Key == key);
                Changed = true;
            }

            return;
        }

        if (line is null)
        {
            _lines.Add(new Line { Key = key, Text = text });
            Changed = true;
        }
        else if (line.Text != text)
        {
            line.Text = text;
            Changed = true;
        }
    }

    public void Rename(string key, string to)
    {
        foreach (var l in _lines.Where(l => l.Key == key))
        {
            l.Key = to;
            Changed = true;
        }
    }

    public void Save()
    {
        if (!Changed)
        {
            return;
        }

        var sb = new StringBuilder();
        foreach (var l in _lines)
        {
            sb.Append(l.Key is null ? l.Raw : $"{l.Key} = {l.Text}").Append('\n');
        }

        Directory.CreateDirectory(System.IO.Path.GetDirectoryName(Path)!);
        File.WriteAllText(Path, sb.ToString());
        Changed = false;
    }

    /// <summary>A key the game takes: not empty, no " = ", no spaces at its ends, no '#' first.</summary>
    public static bool ValidKey(string key) => key.Length > 0 && key == key.Trim() && !key.Contains(" = ") && key[0] != '#' && !key.Contains('\n');

    /// <summary>The mod's languages: the folders of lang/ that have a messages.txt, en-US first.</summary>
    public static List<string> Langs(string modRoot)
    {
        var dir = System.IO.Path.Combine(modRoot, "lang");
        if (!Directory.Exists(dir))
        {
            return [];
        }

        return Directory.EnumerateDirectories(dir).Select(System.IO.Path.GetFileName).OfType<string>()
            .Where(c => File.Exists(System.IO.Path.Combine(dir, c, "messages.txt")))
            .OrderBy(c => c == "en-US" ? 0 : 1).ThenBy(c => c, StringComparer.Ordinal).ToList();
    }

    public static string FileOf(string modRoot, string lang) => System.IO.Path.Combine(modRoot, "lang", lang, "messages.txt");

    /// <summary>
    /// A mod line as the game's message bytes (for the box preview): "||" a new box, "|" a new line, &lt;AA BB&gt; raw
    /// bytes; characters the ROM's font lacks become '?' and are listed in <paramref name="missing"/> (Meda2 ReCore's
    /// fonts have more, its accents among them).
    /// </summary>
    public static byte[] ToGame(string text, out List<char> missing)
    {
        missing = [];
        var sb = new StringBuilder();
        for (var i = 0; i < text.Length; i++)
        {
            var c = text[i];
            if (c == '|')
            {
                if (i + 1 < text.Length && text[i + 1] == '|')
                {
                    sb.Append("<page>");
                    i++;
                }
                else
                {
                    sb.Append("<br>");
                }
            }
            else if (c == '<' && HexTag().Match(text, i) is { Success: true } m && m.Index == i)
            {
                foreach (var b in m.Groups[1].Value.Split(' ', StringSplitOptions.RemoveEmptyEntries))
                {
                    sb.Append('<').Append(b.ToUpperInvariant()).Append('>');
                }

                i += m.Length - 1;
            }
            else if (c is '<' or '>' || !TextCodec.InFont(c))
            {
                if (!missing.Contains(c))
                {
                    missing.Add(c);
                }

                sb.Append('?');
            }
            else
            {
                sb.Append(c);
            }
        }

        return TextCodec.Encode(sb.ToString(), "line");
    }

    [GeneratedRegex(@"<((?:[0-9A-Fa-f]{2} ?)+)>")]
    private static partial Regex HexTag();
}
