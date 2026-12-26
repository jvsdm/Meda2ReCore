using System.Globalization;
using System.Text.Json.Nodes;
using System.Text.RegularExpressions;

namespace Medabots.Data.Mods;

/// <summary>
/// A Meda2 ReCore mod's main.lua (api 2): it returns a function that the game calls with the mod, and that replaces
/// scenes of the story with mod.scenes:replace(id, function(s) ... end). The Studio lists those scenes, adds new ones
/// and offers the calls of the scene API (docs/MODS.md, "Scenes in Lua").
/// </summary>
public static partial class ModLua
{
    public const string FileName = "main.lua";

    public static string FileOf(string modRoot) => Path.Combine(modRoot, FileName);

    public const string Template = """
        -- Scenes of the story in Lua (Meda2 ReCore, docs/MODS.md "Scenes in Lua").
        -- A scene is one of the game's scripts (its id); the mod's plays in its place.
        return function(mod)
        end

        """;

    /// <summary>A call of the scene API: what the menu shows, and the line it inserts.</summary>
    public sealed record Call(string Label, string Code);

    public static readonly IReadOnlyList<Call> Calls =
    [
        new("say a line of the mod", "s:say(\"key\")"),
        new("say a line of the game", "s:say_game(0, 23)"),
        new("ask yes / no", "if s:ask(\"key\") then\n  s:say(\"yes\")\nelse\n  s:say(\"no\")\nend"),
        new("move the player", "s:move_player(\"south\", 1)"),
        new("turn the player", "s:face_player(\"north\")"),
        new("wait", "s:wait(30)"),
        new("fade to black", "s:fade(\"to_black\", 16)"),
        new("fade from black", "s:fade(\"from_black\", 16)"),
        new("warp", "s:warp(0, 10, 10, \"south\")"),
        new("Robattle", "if s:battle(0) then\n  s:say(\"won\")\nend"),
        new("story flag: if", "if s:flag(40) then\n  \nend"),
        new("story flag: set", "s:set_flag(40, true)"),
        new("scene counter: first time", "if s:counter() == 0 then\n  s:set_counter(1)\nend"),
        new("go to another scene", "s:goto_event(206)"),
        new("name entry", "s:name_entry()"),
        new("raw command of the game", "s:cmd(0x1B)"),
    ];

    /// <summary>The scenes main.lua replaces: their id and the line (from 1) where each starts.</summary>
    public static List<(int Id, int Line)> Scenes(string text)
    {
        var list = new List<(int, int)>();
        foreach (Match m in Replace().Matches(text))
        {
            var v = m.Groups[1].Value;
            var id = v.StartsWith("0x", StringComparison.OrdinalIgnoreCase)
                ? int.Parse(v[2..], NumberStyles.HexNumber, CultureInfo.InvariantCulture)
                : int.Parse(v, CultureInfo.InvariantCulture);
            list.Add((id, text[..m.Index].Count(c => c == '\n') + 1));
        }

        return list;
    }

    /// <summary>
    /// A new empty scene id, before the "end" that closes the returned function (the last "end" of the file);
    /// the text and the line (from 1) where the scene's body goes.
    /// </summary>
    public static (string Text, int Line) AddScene(string text, int id)
    {
        text = text.Replace("\r", "");
        if (text.Trim().Length == 0)
        {
            text = Template;
        }

        var lines = text.Split('\n').ToList();
        var last = lines.FindLastIndex(l => l.Trim() == "end");
        if (last < 0)
        {
            throw new FormatException("main.lua has no \"end\" closing its function: write `return function(mod) ... end`.");
        }

        lines.InsertRange(last, [$"  mod.scenes:replace({id}, function(s)", "    ", "  end)"]);
        return (string.Join('\n', lines), last + 2);
    }

    /// <summary>The calls a scene can make (s:name(...)), as Meda2 ReCore has them.</summary>
    public static readonly IReadOnlySet<string> Api = new HashSet<string>
    {
        "say", "say_game", "move_player", "face_player", "wait", "fade", "goto_event", "warp", "name_entry", "ask",
        "battle", "flag", "set_flag", "counter", "set_counter", "cmd",
    };

    /// <summary>
    /// Calls "s:name(" whose name the scene API does not have (the engine would stop the scene there when it plays;
    /// --mod-check sees only the syntax): their line (from 1) and name. Comments and strings are skipped.
    /// </summary>
    public static List<(int Line, string Name)> UnknownCalls(string text)
    {
        var list = new List<(int, string)>();
        var lines = text.Replace("\r", "").Split('\n');
        for (var i = 0; i < lines.Length; i++)
        {
            var code = Strings().Replace(lines[i], "\"\"").Split("--")[0];
            foreach (Match m in SceneCall().Matches(code))
            {
                if (!Api.Contains(m.Groups[1].Value))
                {
                    list.Add((i + 1, m.Groups[1].Value));
                }
            }
        }

        return list;
    }

    [GeneratedRegex(@"\bs\s*:\s*([A-Za-z_][A-Za-z0-9_]*)\s*\(")]
    private static partial Regex SceneCall();

    [GeneratedRegex(@"""(?:[^""\\]|\\.)*""|'(?:[^'\\]|\\.)*'")]
    private static partial Regex Strings();

    /// <summary>The line (from 1) of main.lua that an error of --mod-check names ("main.lua:12: ..."), if any.</summary>
    public static int? ErrorLine(string said) =>
        ErrorAt().Match(said) is { Success: true } m ? int.Parse(m.Groups[1].Value, CultureInfo.InvariantCulture) : null;

    /// <summary>Sets "api": 2 in manifest.json when it is lower (main.lua needs it); true when it changed.</summary>
    public static bool NeedApi2(string modRoot)
    {
        var path = Path.Combine(modRoot, "manifest.json");
        if (JsonNode.Parse(File.ReadAllText(path)) is not JsonObject m || ((int?)m["api"] ?? 1) >= 2)
        {
            return false;
        }

        m["api"] = 2;
        File.WriteAllText(path, m.ToJsonString(new System.Text.Json.JsonSerializerOptions { WriteIndented = true }) + "\n");
        return true;
    }

    [GeneratedRegex(@"scenes\s*:\s*replace\s*\(\s*(0[xX][0-9A-Fa-f]+|\d+)")]
    private static partial Regex Replace();

    [GeneratedRegex(@"main\.lua:(\d+):")]
    private static partial Regex ErrorAt();
}
