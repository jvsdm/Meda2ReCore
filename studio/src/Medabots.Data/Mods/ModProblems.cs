using System.Globalization;
using System.Text.RegularExpressions;
using Medabots.Data.Database;
using Medabots.Data.Maps;
using Medabots.Data.Project;
using Medabots.Data.Text;

namespace Medabots.Data.Mods;

public enum Severity
{
    Error,    // the mod does not load, or a scene stops when it plays
    Warning,  // it plays, but not as written (a "?" for a letter, a line that falls back to another language)
    Note,     // worth a look (a line no scene says, a page the game breaks by itself)
}

/// <summary>A problem of a mod: how bad, what, and where it is edited (a search hit opens it).</summary>
public sealed record ModProblem(Severity Severity, string Message, SearchHit Where);

/// <summary>
/// What the Studio can tell about a Meda2 ReCore mod before it plays, beyond --mod-check (which stops at the first
/// error and does not run the scenes): calls the scene API does not have, lines a scene or a script says that no
/// language has, broken lines, letters the game's font lacks, pages the game breaks by itself, lines only some
/// languages have, lines nothing says, bots and songs the engine would refuse.
/// </summary>
public static partial class ModProblems
{
    public static List<ModProblem> Find(StudioProject project)
    {
        var root = project.Mod?.Root ?? throw new InvalidOperationException("Not a mod.");
        var list = new List<ModProblem>();
        var files = ModMessageFile.Langs(root).ToDictionary(l => l, l => ModMessageFile.Load(ModMessageFile.FileOf(root, l)));
        bool AnyHas(string key) => files.Values.Any(f => f.Get(key) is not null);
        var said = new HashSet<string>();

        void Missing(string key, SearchHit where, string what)
        {
            said.Add(key);
            if (!AnyHas(key))
            {
                list.Add(new ModProblem(Severity.Error, $"{what} says the line \"{key}\", which no language of lang/ has", where));
            }
            else if (files.ContainsKey("en-US") && files["en-US"].Get(key) is null)
            {
                list.Add(new ModProblem(Severity.Warning, $"{what} says \"{key}\": en-US does not have it (the first folder of the mod is shown)", where));
            }
        }

        // main.lua
        var lua = ModLua.FileOf(root);
        if (File.Exists(lua))
        {
            var text = File.ReadAllText(lua);
            foreach (var (line, name) in ModLua.UnknownCalls(text))
            {
                list.Add(new ModProblem(Severity.Error, $"main.lua:{line}: s:{name} is not a call of the scene API (the scene stops there)", LuaHit(line)));
            }

            var lines = text.Replace("\r", "").Split('\n');
            for (var i = 0; i < lines.Length; i++)
            {
                foreach (Match m in SayKey().Matches(lines[i].Split("--")[0]))
                {
                    Missing(m.Groups[3].Value, LuaHit(i + 1), $"main.lua:{i + 1}");
                }
            }
        }

        // events/*.evt: "message mod, N" (the Studio's names) or "bank=mod, id=N" (the mod's own table)
        foreach (var id in ModEvents.Ids(root))
        {
            var lines = File.ReadAllLines(ModEvents.FileOf(root, id));
            for (var i = 0; i < lines.Length; i++)
            {
                var code = lines[i].Split(';')[0];
                if (EvtModLine().Match(code) is { Success: true } m)
                {
                    var hit = new SearchHit(HitKind.Script, $"events/{id:D4}.evt:{i + 1}", lines[i].Trim()) { Script = id, Line = i + 1, Mod = true };
                    Missing(m.Groups[1].Value.Length > 0 ? m.Groups[1].Value : m.Groups[2].Value, hit, $"events/{id:D4}.evt:{i + 1}");
                }
            }
        }

        // the lines themselves
        var font = project.Font;
        foreach (var (lang, file) in files)
        {
            foreach (var (line, raw) in file.Bad)
            {
                list.Add(new ModProblem(Severity.Error, $"lang/{lang}/messages.txt:{line} is not \"key = text\": the mod does not load",
                    new SearchHit(HitKind.ModLine, $"lang/{lang}:{line}", raw) { Lang = lang, Mod = true }));
            }

            foreach (var key in file.Keys)
            {
                var hit = new SearchHit(HitKind.ModLine, $"line {key} [{lang}]", file.Get(key) ?? "") { Key = key, Lang = lang, Mod = true };
                byte[] bytes;
                List<char> missing;
                try
                {
                    bytes = ModMessageFile.ToGame(file.Get(key) ?? "", out missing);
                }
                catch (FormatException e)
                {
                    list.Add(new ModProblem(Severity.Error, $"line {key} [{lang}]: {e.Message}", hit));
                    continue;
                }

                if (missing.Count > 0)
                {
                    list.Add(new ModProblem(Severity.Warning, $"line {key} [{lang}]: the game's font has no {string.Join(" ", missing.Distinct())} (shown as ?)", hit));
                }

                if (font is not null && MessageLayout.Layout(bytes, font).Any(p => p.Overflow))
                {
                    list.Add(new ModProblem(Severity.Note, $"line {key} [{lang}]: too long for two lines, the game breaks the page by itself (put a || where you want it)", hit));
                }
            }
        }

        if (files.TryGetValue("en-US", out var en))
        {
            foreach (var (lang, file) in files.Where(f => f.Key != "en-US"))
            {
                foreach (var key in en.Keys.Where(k => file.Get(k) is null))
                {
                    list.Add(new ModProblem(Severity.Note, $"line {key}: {lang} does not have it (en-US is shown)",
                        new SearchHit(HitKind.ModLine, $"line {key} [{lang}]", en.Get(key) ?? "") { Key = key, Lang = lang, Mod = true }));
                }
            }
        }

        if (File.Exists(lua) || ModEvents.Ids(root).Count > 0)
        {
            foreach (var key in files.Values.SelectMany(f => f.Keys).Distinct().Where(k => !said.Contains(k)))
            {
                list.Add(new ModProblem(Severity.Note, $"line {key}: no scene of main.lua and no script of events/ says it",
                    new SearchHit(HitKind.ModLine, $"line {key}", "") { Key = key, Mod = true }));
            }
        }

        // bots
        if (project.BaseRomFile is { } romFile && File.Exists(romFile) && ModBots.Files(root).Count > 0)
        {
            var db = MedabotDatabase.Extract(File.ReadAllBytes(romFile));
            foreach (var (key, path) in ModBots.Files(root))
            {
                string? error;
                try
                {
                    error = ModBots.Check(ModBots.Load(path), db);
                }
                catch (System.Text.Json.JsonException e)
                {
                    error = "not JSON: " + e.Message;
                }

                if (error is not null)
                {
                    list.Add(new ModProblem(Severity.Error, $"bots/{key}.json: {error}", new SearchHit(HitKind.Bot, $"bots/{key}.json", "") { Key = key, Mod = true }));
                }
            }
        }

        // Robattles
        if (project.BaseRomFile is { } rom2 && File.Exists(rom2) && ModBattles.Ids(root).Count > 0)
        {
            var db = MedabotDatabase.Extract(File.ReadAllBytes(rom2));
            var keys = ModBots.Files(root).Keys.ToHashSet();
            foreach (var id in ModBattles.Ids(root))
            {
                string? error;
                try
                {
                    var loaded = ModBattles.Load(root, id);
                    error = ModBattles.Check(loaded, db, keys, id, ModMedals.NewIds(root).ToHashSet()) ?? ModBattles.CheckSpeakerLines(loaded, root);
                }
                catch (System.Text.Json.JsonException e)
                {
                    error = "not JSON: " + e.Message;
                }

                if (error is not null)
                {
                    list.Add(new ModProblem(Severity.Error, $"battles/{id:D3}.json: {error}",
                        new SearchHit(HitKind.Battle, $"battles/{id:D3}.json", "") { Id = id, Mod = true }));
                }
            }
        }

        // shops
        if (project.BaseRomFile is { } romShops && File.Exists(romShops) && ModShops.Ids(root).Count > 0)
        {
            var db = MedabotDatabase.Extract(File.ReadAllBytes(romShops));
            var keys = ModBots.Files(root).Keys.ToHashSet();
            foreach (var id in ModShops.Ids(root))
            {
                string? error;
                try
                {
                    error = ModShops.Check(ModShops.Load(root, id), db, keys, id);
                }
                catch (System.Text.Json.JsonException e)
                {
                    error = "not JSON: " + e.Message;
                }

                if (error is not null)
                {
                    var name = Path.GetFileName(ModShops.FileOf(root, id));
                    list.Add(new ModProblem(Severity.Error, $"shops/{name}: {error}",
                        new SearchHit(HitKind.Shop, $"shops/{name}", "") { Id = id, Mod = true }));
                }
            }
        }

        // Medals
        var newMedals = ModMedals.NewIds(root).ToHashSet();
        foreach (var id in ModMedals.Ids(root))
        {
            string? error;
            try
            {
                var file = ModMedals.Load(root, id);
                error = ModMedals.Check(file, id: id) ?? ModMedals.CheckTargets(file, newMedals);
            }
            catch (System.Text.Json.JsonException e)
            {
                error = "not JSON: " + e.Message;
            }

            if (error is not null)
            {
                list.Add(new ModProblem(Severity.Error, $"medals/{id:D3}.json: {error}",
                    new SearchHit(HitKind.Medal, $"medals/{id:D3}.json", "") { Id = id, Mod = true }));
            }
        }

        foreach (var id in ModMedals.NewIds(root))
        {
            string? error;
            try
            {
                var file = ModMedals.Load(root, id);
                error = ModMedals.CheckNew(file, id) ?? ModMedals.CheckTargets(file, newMedals);
            }
            catch (System.Text.Json.JsonException e)
            {
                error = "not JSON: " + e.Message;
            }

            if (error is not null)
            {
                list.Add(new ModProblem(Severity.Error, $"medals/{id:D3}.json: {error}",
                    new SearchHit(HitKind.Medal, $"medals/{id:D3}.json", "") { Id = id, Mod = true }));
            }
        }

        // the Medals' pictures: each file, and every form a Medal reaches drawn by the game or the mod
        if (project.BaseRomFile is { } rom3 && File.Exists(rom3) && Directory.Exists(ModMedals.Dir(root)))
        {
            var rom = File.ReadAllBytes(rom3);
            var game = ModMedals.ReadGame(rom);
            foreach (var png in Directory.EnumerateFiles(ModMedals.Dir(root), "*.png").Order())
            {
                var name = Path.GetFileName(png);
                var form = ModMedalPictures.Name(name, out var id);
                string? error;
                try
                {
                    error = form == -2 || id >= ModMedals.MaxId
                        ? $"a picture is NNN_F.png (form F 0-4, 64x64) or NNN_icon.png (16x16), NNN 000-{ModMedals.MaxId - 1:D3}"
                        : ModMedalPictures.Check(File.ReadAllBytes(png), form == -1, rom);
                }
                catch (InvalidDataException e)
                {
                    error = e.Message;
                }

                if (error is not null)
                {
                    list.Add(new ModProblem(Severity.Error, $"medals/{name}: {error}",
                        new SearchHit(HitKind.Medal, $"medals/{name}", "") { Id = Math.Max(0, Math.Min(id, ModMedals.MaxId - 1)), Mod = true }));
                }
            }

            foreach (var id in ModMedals.Ids(root).Concat(ModMedalPictures.Ids(root)).Distinct().Order())
            {
                try
                {
                    var forms = ModMedals.Effective(game[id], ModMedals.Load(root, id)).Forms;
                    if (ModMedalPictures.MissingForm(root, rom, id, forms) is { } missing)
                    {
                        list.Add(new ModProblem(Severity.Error, missing,
                            new SearchHit(HitKind.Medal, $"medals/{id:D3}", "") { Id = id, Mod = true }));
                    }
                }
                catch (System.Text.Json.JsonException)
                {
                    // the .json's own problem is listed above
                }
            }

            var news = ModMedals.NewIds(root);
            foreach (var id in ModMedalPictures.NewIds(root).Where(i => !news.Contains(i)).Order())
            {
                list.Add(new ModProblem(Severity.Error, $"medals/{id:D3}: a new Medal needs medals/{id:D3}.json (its name and data)",
                    new SearchHit(HitKind.Medal, $"medals/{id:D3}", "") { Id = id, Mod = true }));
            }

            foreach (var id in news)
            {
                try
                {
                    var (like, medal) = ModMedals.LoadNew(root, id, game);
                    if (ModMedalPictures.MissingNew(root, rom, id, like, medal.Forms) is { } missing)
                    {
                        list.Add(new ModProblem(Severity.Error, missing,
                            new SearchHit(HitKind.Medal, $"medals/{id:D3}", "") { Id = id, Mod = true }));
                    }
                }
                catch (System.Text.Json.JsonException)
                {
                    // the .json's own problem is listed above
                }
            }
        }

        // the areas' random Robattles as a list
        if (project.Mod is { } mod)
        {
            var battles = ModBattles.Ids(root).ToHashSet();
            foreach (var id in mod.ModAreas)
            {
                if (project.Areas.Areas[id].RandomBattles is { } rb && RandomBattles.Check(rb, battles.Contains) is { } error)
                {
                    list.Add(new ModProblem(Severity.Error, $"maps/area_{id:D3}/area.json: {error}",
                        new SearchHit(HitKind.Map, $"area {id}", "") { Area = id, Mod = true }));
                }
            }
        }

        // songs
        foreach (var (number, path) in ModMusic.Files(Path.Combine(root, "music")))
        {
            if (ModMusic.Check(path) is { } error)
            {
                list.Add(new ModProblem(Severity.Error, $"music/{Path.GetFileName(path)}: {error}",
                    new SearchHit(HitKind.Music, $"music/{number:D3}.ogg", "") { Id = number, Mod = true }));
            }
        }

        return [.. list.OrderBy(p => p.Severity)];

        static SearchHit LuaHit(int line) => new(HitKind.Lua, $"main.lua:{line}", "") { Line = line, Mod = true };
    }

    // s:say("key") / s:ask("key")
    [GeneratedRegex(@"\b(say|ask)\s*\(\s*([""'])(.*?)\2")]
    private static partial Regex SayKey();

    // "message mod, 7" / "skip_message mod, 7" or "... bank=mod, id=7"
    [GeneratedRegex(@"^\s*(?:(?:message|skip_message)\s+mod\s*,\s*(\d+)|\w+\s+bank\s*=\s*mod\s*,\s*id\s*=\s*(\d+))", RegexOptions.IgnoreCase)]
    private static partial Regex EvtModLine();
}
