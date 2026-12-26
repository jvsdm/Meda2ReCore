using System.Globalization;
using System.Text.RegularExpressions;
using Medabots.Data.Maps;
using Medabots.Data.Mods;

namespace Medabots.Data.Project;

/// <summary>What a search hit is, and so what opens it.</summary>
public enum HitKind
{
    GameLine,   // a line of the game's text banks (Bank = the script's bank byte, Id)
    Script,     // a map script (Script = its id; the mod's events/NNNN.evt when Mod)
    Place,      // an NPC or trigger of a map that runs a script (Area, X, Y, Script)
    Map,        // a map by its name or number (Area)
    ModLine,    // a key of the mod's lang/<code>/messages.txt (Key, Lang)
    Lua,        // a line of the mod's main.lua (Line)
    Bot,        // a mod bot (Key = bots/<key>.json)
    Music,      // a song of the mod (Id = its number, music/NNN.ogg)
    Battle,     // a Robattle (Id = its number, battles/NNN.json in a mod)
    Medal,      // a Medal of a mod (Id = its number, medals/NNN.json)
    Shop,       // a shop of a mod (Id = its number, shops/NN.json)
}

public sealed record SearchHit(HitKind Kind, string Where, string Text)
{
    public int Bank { get; init; }
    public int Id { get; init; }
    public int Script { get; init; } = -1;
    public int Area { get; init; } = -1;
    public int X { get; init; }
    public int Y { get; init; }
    public int Line { get; init; }
    public string Key { get; init; } = "";
    public string Lang { get; init; } = "";
    public bool Mod { get; init; }
}

/// <summary>
/// Search everywhere in a project (a ROM project or a Meda2 ReCore mod): the game's lines and which scripts say them,
/// which maps run those scripts (NPCs, triggers), map names, and in a mod its lines, main.lua, scripts and bots.
/// "Where does this line come from?" in one step: line → script → map and spot.
/// </summary>
public sealed partial class ProjectSearch
{
    public const int MaxHits = 400;

    private readonly StudioProject _project;
    private Dictionary<(int Bank, int Id), List<int>>? _says;
    private Dictionary<int, List<(int Area, int X, int Y)>>? _places;

    public ProjectSearch(StudioProject project) => _project = project;

    /// <summary>The lines each script says: (bank byte, id) → script ids (a script sharing its code says the same).</summary>
    public Dictionary<(int Bank, int Id), List<int>> Says => _says ??= BuildSays();

    /// <summary>Where each script runs: script id → (area, x, y) of the NPCs and triggers that run it.</summary>
    public Dictionary<int, List<(int Area, int X, int Y)>> Places => _places ??= BuildPlaces();

    private Dictionary<(int, int), List<int>> BuildSays()
    {
        var says = new Dictionary<(int, int), List<int>>();
        var story = _project.Story;
        var byOwner = new Dictionary<int, string>();
        foreach (var s in story.Scripts.Scripts)
        {
            var owner = story.Owner(s.Id).Id;
            if (!byOwner.TryGetValue(owner, out var src))
            {
                src = byOwner[owner] = story.ScriptSource(owner);
            }

            foreach (var m in Lines(src))
            {
                Add(says, m, s.Id);
            }
        }

        if (_project.Mod is { } mod)
        {
            foreach (var id in ModEvents.Ids(mod.Root))
            {
                if (ModEvents.Read(mod.Root, id) is { } src)
                {
                    foreach (var m in Lines(src))
                    {
                        Add(says, m, id);
                    }
                }
            }
        }

        return says;
    }

    private static void Add<TK>(Dictionary<TK, List<int>> d, TK key, int v) where TK : notnull
    {
        if (!d.TryGetValue(key, out var list))
        {
            d[key] = list = [];
        }

        if (!list.Contains(v))
        {
            list.Add(v);
        }
    }

    /// <summary>The (bank byte, id) of each "message b, id" / "skip_message b, id" of a script's text.</summary>
    public static IEnumerable<(int Bank, int Id)> Lines(string source)
    {
        foreach (Match m in MessageLine().Matches(source))
        {
            yield return (int.Parse(m.Groups[1].Value, CultureInfo.InvariantCulture), int.Parse(m.Groups[2].Value, CultureInfo.InvariantCulture));
        }
    }

    private Dictionary<int, List<(int, int, int)>> BuildPlaces()
    {
        var places = new Dictionary<int, List<(int, int, int)>>();
        foreach (var a in _project.Areas.Areas)
        {
            foreach (var n in a.Npcs ?? [])
            {
                if (!places.TryGetValue(n.Event, out var list))
                {
                    places[n.Event] = list = [];
                }

                list.Add((a.Id, n.X, n.Y));
            }
        }

        return places;
    }

    /// <summary>The hits for a text (case ignored); a number also finds that script and that map.</summary>
    public List<SearchHit> Find(string query, ISet<HitKind>? kinds = null)
    {
        var hits = new List<SearchHit>();
        query = query.Trim();
        if (query.Length == 0)
        {
            return hits;
        }

        bool On(HitKind k) => kinds is null || kinds.Contains(k);
        bool Has(string? s) => s is not null && s.Contains(query, StringComparison.OrdinalIgnoreCase);
        var number = int.TryParse(query, NumberStyles.Integer, CultureInfo.InvariantCulture, out var n) ? n : -1;
        var story = _project.Story;

        if (number >= 0 && number < story.Scripts.Scripts.Count && On(HitKind.Script))
        {
            hits.Add(new SearchHit(HitKind.Script, $"script {number}", FirstLine(number) ?? "") { Script = number });
            hits.AddRange(PlacesOf(number));
        }

        if (On(HitKind.Map))
        {
            foreach (var a in _project.Areas.Areas.Where(a => a.Id == number || Has(AreaTitle(a.Id)) || Has(a.Name)))
            {
                hits.Add(new SearchHit(HitKind.Map, $"map {a.Id:D3}", AreaTitle(a.Id)) { Area = a.Id });
            }
        }

        if (On(HitKind.GameLine))
        {
            for (var b = 0; b < story.Text.Banks.Count && hits.Count < MaxHits; b++)
            {
                for (var id = 0; id < story.Text.Banks[b].Entries.Count && hits.Count < MaxHits; id++)
                {
                    if (story.Message(b + 2, id) is not { } text || !(Has(text) || Has(Plain(text))))
                    {
                        continue;
                    }

                    var scripts = Says.GetValueOrDefault((b + 2, id)) ?? [];
                    var where = $"line {b}, {id}" + (scripts.Count == 0 ? " (no script says it)" : $" — script {string.Join(", ", scripts.Take(6))}{(scripts.Count > 6 ? "…" : "")}");
                    hits.Add(new SearchHit(HitKind.GameLine, where, Plain(text)) { Bank = b + 2, Id = id, Script = scripts.Count > 0 ? scripts[0] : -1 });
                    if (On(HitKind.Place))
                    {
                        foreach (var s in scripts.Take(6))
                        {
                            hits.AddRange(PlacesOf(s));
                        }
                    }
                }
            }
        }

        if (_project.Mod is { } mod)
        {
            ModHits(mod.Root, query, Has, On, hits);
        }

        return hits.Count > MaxHits ? hits[..MaxHits] : hits;
    }

    private IEnumerable<SearchHit> PlacesOf(int script) =>
        (Places.GetValueOrDefault(script) ?? []).Select(p => new SearchHit(HitKind.Place,
            $"  map {p.Area:D3} ({p.X}, {p.Y}) runs script {script}", AreaTitle(p.Area)) { Area = p.Area, X = p.X, Y = p.Y, Script = script });

    /// <summary>A map's name: the project's, else the catalog's (a mod's game maps are named in the library).</summary>
    private string AreaTitle(int id) =>
        _project.Areas.Areas.FirstOrDefault(a => a.Id == id)?.Title
        ?? _project.Library?.Areas.FirstOrDefault(a => a.Id == id)?.Title
        ?? $"MAP_AREA_{id:D3}";

    private void ModHits(string root, string query, Func<string?, bool> has, Func<HitKind, bool> on, List<SearchHit> hits)
    {
        if (on(HitKind.ModLine))
        {
            foreach (var lang in ModMessageFile.Langs(root))
            {
                var file = ModMessageFile.Load(ModMessageFile.FileOf(root, lang));
                foreach (var key in file.Keys)
                {
                    if (has(key) || has(file.Get(key)))
                    {
                        hits.Add(new SearchHit(HitKind.ModLine, $"mod line {key} [{lang}]", file.Get(key) ?? "") { Key = key, Lang = lang, Mod = true });
                    }
                }
            }
        }

        if (on(HitKind.Lua) && File.Exists(ModLua.FileOf(root)))
        {
            var lines = File.ReadAllLines(ModLua.FileOf(root));
            for (var i = 0; i < lines.Length; i++)
            {
                if (has(lines[i]))
                {
                    hits.Add(new SearchHit(HitKind.Lua, $"main.lua:{i + 1}", lines[i].Trim()) { Line = i + 1, Mod = true });
                }
            }
        }

        if (on(HitKind.Script))
        {
            foreach (var id in ModEvents.Ids(root))
            {
                var lines = File.ReadAllLines(ModEvents.FileOf(root, id));
                for (var i = 0; i < lines.Length; i++)
                {
                    if (has(lines[i]))
                    {
                        hits.Add(new SearchHit(HitKind.Script, $"events/{id:D4}.evt:{i + 1}", lines[i].Trim()) { Script = id, Line = i + 1, Mod = true });
                    }
                }
            }
        }

        if (on(HitKind.Bot))
        {
            foreach (var (key, path) in ModBots.Files(root))
            {
                var text = File.ReadAllText(path);
                if (has(key) || has(text))
                {
                    var name = Regex.Match(text, "\"bot\"\\s*:\\s*\"([^\"]*)\"") is { Success: true } m ? m.Groups[1].Value : key;
                    hits.Add(new SearchHit(HitKind.Bot, $"bots/{key}.json", name) { Key = key, Mod = true });
                }
            }
        }
    }

    /// <summary>The first line a game script says, without codes, short.</summary>
    public string? FirstLine(int script)
    {
        var story = _project.Story;
        foreach (var (b, id) in Lines(story.ScriptSource(script)))
        {
            if (story.Message(b, id) is { } t)
            {
                var p = Plain(t);
                return p.Length > 70 ? p[..70] + "…" : p;
            }
        }

        return null;
    }

    /// <summary>A line without its codes (&lt;portrait …&gt;, &lt;page&gt;), on one line.</summary>
    public static string Plain(string text) => Spaces().Replace(Codes().Replace(text, " ").Replace('\n', ' '), " ").Trim();

    [GeneratedRegex(@"^\s*(?:message|skip_message)\s+(\d+)\s*,\s*(\d+)", RegexOptions.Multiline)]
    private static partial Regex MessageLine();

    [GeneratedRegex("<[^>]*>")]
    private static partial Regex Codes();

    [GeneratedRegex(@"\s+")]
    private static partial Regex Spaces();
}
