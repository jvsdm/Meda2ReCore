using System.Text.Json;
using System.Text.Json.Nodes;
using Medabots.Data.Database;

namespace Medabots.Data.Mods;

/// <summary>One of the game's 30 Medals as the base ROM has it (gMedalRecords, gMedalMedaforceIds, gMedalNames).</summary>
public sealed record GameMedal(int Id, string Name, int Attribute, int Aim, int Compatibility, int[] Forms, int[] Skills, int[] Medaforce);

/// <summary>
/// A rule of a Medal's "evolve": on a level-up after a won Robattle it becomes Medal <paramref name="To"/> once its level
/// is <paramref name="Level"/> or more and, with a <paramref name="Skill"/> type (0-7; -1 any), that skill's level is
/// <paramref name="Min"/> or more. Meda2 ReCore takes the first rule that holds, skipping one to a Medal the player owns.
/// </summary>
public sealed record EvolveRule(int To, int Level, int Skill = -1, int Min = -1);

/// <summary>
/// The Medals of a Meda2 ReCore mod: medals/NNN.json (000-029) over the game's Medal NNN. What the file leaves out
/// stays the game's; the Studio writes only what differs. 030-593 are the mod's new Medals: "names", and either
/// "like" (a game Medal whose data and pictures it starts from; only what differs is written) or every field (with
/// its form 0 picture and icon). Rokusho US addresses.
/// </summary>
public static class ModMedals
{
    public const int Count = 30, MaxId = 594, Attributes = 27, SkillTypes = 8, Medaforces = 52, CompatMax = 10, NameMax = 9;
    public const int RecordsAt = 0x3B6158, MedaforceIdsAt = 0x3B7E0C, AttributeNamesAt = 0x3B656C, MedaforceNamesAt = 0x3B7338;

    public static List<GameMedal> ReadGame(ReadOnlySpan<byte> rom)
    {
        var names = ModBattles.MedalNames(rom);
        var list = new List<GameMedal>();
        for (var i = 0; i < Count; i++)
        {
            var r = rom.Slice(RecordsAt + 16 * i, 16);
            list.Add(new GameMedal(i, names.Text(i), r[1], r[2], r[7],
                [.. r.Slice(3, 4).ToArray().Select(b => b == 0xFF ? 0 : (int)b)],
                [.. r.Slice(8, 8).ToArray().Select(b => (int)b)],
                [.. rom.Slice(MedaforceIdsAt + 3 * i, 3).ToArray().Select(b => (int)b)]));
        }

        return list;
    }

    public static string[] AttributeNames(ReadOnlySpan<byte> rom) => MedabotDatabase.ReadNames(rom, AttributeNamesAt, Attributes);

    public static string[] MedaforceNames(ReadOnlySpan<byte> rom) => MedabotDatabase.ReadNames(rom, MedaforceNamesAt, Medaforces);

    public static string Dir(string modRoot) => Path.Combine(modRoot, "medals");

    public static string FileOf(string modRoot, int id) => Path.Combine(Dir(modRoot), $"{id:D3}.json");

    public static List<int> Ids(string modRoot) =>
        !Directory.Exists(Dir(modRoot)) ? [] : Directory.EnumerateFiles(Dir(modRoot), "*.json")
            .Select(f => Path.GetFileNameWithoutExtension(f) is { Length: 3 } n && n.All(char.IsAsciiDigit) && int.Parse(n) < Count ? int.Parse(n) : -1)
            .Where(v => v >= 0).Order().ToList();

    /// <summary>The mod's new Medals (030-593) with a .json.</summary>
    public static List<int> NewIds(string modRoot) =>
        !Directory.Exists(Dir(modRoot)) ? [] : Directory.EnumerateFiles(Dir(modRoot), "*.json")
            .Select(f => Path.GetFileNameWithoutExtension(f) is { Length: 3 } n && n.All(char.IsAsciiDigit) && int.Parse(n) is >= Count and < MaxId ? int.Parse(n) : -1)
            .Where(v => v >= 0).Order().ToList();

    /// <summary>The first id from 030 on with no .json and no picture (-1: all 594 taken).</summary>
    public static int NextNewId(string modRoot)
    {
        for (var id = Count; id < MaxId; id++)
        {
            if (!File.Exists(FileOf(modRoot, id)) && (!Directory.Exists(Dir(modRoot)) || !Directory.EnumerateFiles(Dir(modRoot), $"{id:D3}_*.png").Any()))
            {
                return id;
            }
        }

        return -1;
    }

    /// <summary>A new Medal with nothing set (every field 0, no form change).</summary>
    public static GameMedal Blank(int id) => new(id, "", 0, 0, 0, [0, 0, 0, 0], [0, 0, 0, 0, 0, 0, 0, 0], [0, 0, 0]);

    /// <summary>A new Medal as the mod plays it: its "like" (null: none) and its data (the file's over the like's, or the file's).</summary>
    public static (int? Like, GameMedal Medal) LoadNew(string modRoot, int id, IReadOnlyList<GameMedal> game)
    {
        var file = Load(modRoot, id);
        int? like = file["like"] is JsonValue v && v.TryGetValue<int>(out var l) && l is >= 0 and < Count && l < game.Count ? l : null;
        var start = like is { } k ? game[k] with { Id = id } : Blank(id);
        return (like, Effective(start, file) with { Name = (string?)file["names"]?["en-US"] ?? "" });
    }

    /// <summary>
    /// Writes a new Medal's file: its names, then with a "like" only what differs from that game Medal, without one
    /// every field (Meda2 ReCore needs them all).
    /// </summary>
    public static void SaveNew(string modRoot, int id, int? like, GameMedal medal, IReadOnlyDictionary<string, string> names, IReadOnlyList<GameMedal> game)
    {
        var j = new JsonObject();
        var o = new JsonObject();
        foreach (var l in names.Keys.Where(l => names.TryGetValue(l, out var n) && n.Trim().Length > 0))
        {
            o[l] = names[l].Trim();
        }

        j["names"] = o;
        GameMedal? b = null;
        if (like is { } k)
        {
            j["like"] = k;
            b = game[k];
        }

        if (b is null || medal.Attribute != b.Attribute)
        {
            j["attribute"] = medal.Attribute;
        }

        if (b is null || medal.Aim != b.Aim)
        {
            j["aim"] = medal.Aim;
        }

        if (b is null || medal.Compatibility != b.Compatibility)
        {
            j["compatibility"] = medal.Compatibility;
        }

        if (b is null || !medal.Forms.SequenceEqual(b.Forms))
        {
            j["forms"] = new JsonArray([.. medal.Forms.Select(f => f == 0 ? null : (JsonNode)f)]);
        }

        if (b is null || !medal.Skills.SequenceEqual(b.Skills))
        {
            j["skills"] = new JsonArray([.. medal.Skills.Select(s => (JsonNode)s)]);
        }

        if (b is null || !medal.Medaforce.SequenceEqual(b.Medaforce))
        {
            j["medaforce"] = new JsonArray([.. medal.Medaforce.Select(s => (JsonNode)s)]);
        }

        KeepEvolve(modRoot, id, j);
        Write(modRoot, id, j);
    }

    // the file's "evolve" (SaveEvolve writes it) goes on through the other saves
    private static void KeepEvolve(string modRoot, int id, JsonObject j)
    {
        if (Load(modRoot, id)["evolve"] is { } e)
        {
            j["evolve"] = e.DeepClone();
        }
    }

    private static void Write(string modRoot, int id, JsonObject j)
    {
        Directory.CreateDirectory(Dir(modRoot));
        File.WriteAllText(FileOf(modRoot, id), j.ToJsonString(new JsonSerializerOptions
        {
            WriteIndented = true, Encoder = System.Text.Encodings.Web.JavaScriptEncoder.UnsafeRelaxedJsonEscaping,
        }) + "\n");
    }

    /// <summary>A Medal file's "evolve" rules (none when it has none or they don't read).</summary>
    public static List<EvolveRule> Evolve(JsonObject file)
    {
        static int Get(JsonNode? r, string key) => r?[key] is JsonValue v && v.TryGetValue<int>(out var i) ? i : -1;

        return file["evolve"] is JsonArray a
            ? [.. a.OfType<JsonObject>().Select(r => new EvolveRule(Get(r, "to"), Get(r, "level"), Get(r, "skill"), Get(r, "min")))]
            : [];
    }

    /// <summary>
    /// Writes Medal <paramref name="id"/>'s "evolve" (none: the key goes) and leaves the rest of its file as it is; a
    /// game Medal's file left empty goes.
    /// </summary>
    public static void SaveEvolve(string modRoot, int id, IReadOnlyList<EvolveRule> rules)
    {
        var j = Load(modRoot, id);
        j.Remove("evolve");
        if (rules.Count > 0)
        {
            j["evolve"] = new JsonArray([.. rules.Select(r =>
            {
                var o = new JsonObject { ["to"] = r.To, ["level"] = r.Level };
                if (r.Skill >= 0)
                {
                    o["skill"] = r.Skill;
                    o["min"] = Math.Max(0, r.Min);
                }

                return (JsonNode)o;
            })]);
        }

        if (j.Count == 0)
        {
            File.Delete(FileOf(modRoot, id));
            return;
        }

        Write(modRoot, id, j);
    }

    /// <summary>Removes a new Medal: its .json and its pictures.</summary>
    public static void DeleteNew(string modRoot, int id)
    {
        File.Delete(FileOf(modRoot, id));
        if (Directory.Exists(Dir(modRoot)))
        {
            foreach (var png in Directory.EnumerateFiles(Dir(modRoot), $"{id:D3}_*.png"))
            {
                File.Delete(png);
            }
        }
    }

    /// <summary>What Meda2 ReCore refuses in a new Medal's file (030 on; its words), or null.</summary>
    public static string? CheckNew(JsonObject j, int id = -1)
    {
        if (j.Select(kv => kv.Key).FirstOrDefault(k => !Keys.Contains(k)) is { } odd)
        {
            return $"\"{odd}\" is not a Medal key ({string.Join(", ", Keys)})";
        }

        if (j["like"] is { } like && !(like is JsonValue v && v.TryGetValue<int>(out var l) && l is >= 0 and < Count))
        {
            return $"\"like\" is a game Medal, 0-{Count - 1}";
        }

        if (j["names"] is null)
        {
            return "a new Medal needs \"names\"";
        }

        if (j["like"] is null && new[] { "attribute", "aim", "compatibility", "forms", "skills", "medaforce" }.Any(k => j[k] is null))
        {
            return "a new Medal needs \"like\" (a game Medal) or all of attribute, aim, compatibility, forms, skills and medaforce";
        }

        return Check(j, true, id);
    }

    public static JsonObject Load(string modRoot, int id) =>
        File.Exists(FileOf(modRoot, id)) ? JsonNode.Parse(File.ReadAllText(FileOf(modRoot, id))) as JsonObject ?? [] : [];

    /// <summary>The Medal as the mod plays it: the file's fields over the game's.</summary>
    public static GameMedal Effective(GameMedal game, JsonObject file)
    {
        static int[] Ints(JsonNode? n, int[] fallback) =>
            n is JsonArray a && a.Count == fallback.Length ? [.. a.Select(e => e is null ? 0 : (int)e)] : fallback;

        return game with
        {
            Name = (string?)file["names"]?["en-US"] ?? game.Name,
            Attribute = (int?)file["attribute"] ?? game.Attribute,
            Aim = (int?)file["aim"] ?? game.Aim,
            Compatibility = (int?)file["compatibility"] ?? game.Compatibility,
            Forms = Ints(file["forms"], game.Forms),
            Skills = Ints(file["skills"], game.Skills),
            Medaforce = Ints(file["medaforce"], game.Medaforce),
        };
    }

    /// <summary>
    /// Writes medals/NNN.json with what differs from the game (names: the ones given); a Medal like the game's and
    /// without names loses its file.
    /// </summary>
    public static void Save(string modRoot, GameMedal game, GameMedal medal, IReadOnlyDictionary<string, string> names)
    {
        var j = new JsonObject();
        var given = names.Keys.Where(l => names.TryGetValue(l, out var n) && n.Trim().Length > 0).ToList();
        if (given.Count > 0)
        {
            var o = new JsonObject();
            foreach (var l in given)
            {
                o[l] = names[l].Trim();
            }

            j["names"] = o;
        }

        if (medal.Attribute != game.Attribute)
        {
            j["attribute"] = medal.Attribute;
        }

        if (medal.Aim != game.Aim)
        {
            j["aim"] = medal.Aim;
        }

        if (medal.Compatibility != game.Compatibility)
        {
            j["compatibility"] = medal.Compatibility;
        }

        if (!medal.Forms.SequenceEqual(game.Forms))
        {
            j["forms"] = new JsonArray([.. medal.Forms.Select(f => f == 0 ? null : (JsonNode)f)]);
        }

        if (!medal.Skills.SequenceEqual(game.Skills))
        {
            j["skills"] = new JsonArray([.. medal.Skills.Select(s => (JsonNode)s)]);
        }

        if (!medal.Medaforce.SequenceEqual(game.Medaforce))
        {
            j["medaforce"] = new JsonArray([.. medal.Medaforce.Select(s => (JsonNode)s)]);
        }

        KeepEvolve(modRoot, game.Id, j);
        if (j.Count == 0)
        {
            File.Delete(FileOf(modRoot, game.Id));
            return;
        }

        Write(modRoot, game.Id, j);
    }

    /// <summary>The keys a medals/NNN.json may have (port_mod_medals.c kMedalKeys): any other is refused.</summary>
    public static readonly string[] Keys = ["names", "like", "attribute", "aim", "compatibility", "forms", "skills", "medaforce", "evolve"];

    // port_mod_medals.c read_evolve, its words
    private static string? CheckEvolve(JsonNode? v, int id)
    {
        if (v is not JsonArray a || a.Count is < 1 or > 4)
        {
            return "\"evolve\" is a list of 1 to 4 rules";
        }

        static bool Num(JsonNode? n, int lo, int hi) => n is JsonValue x && x.TryGetValue<int>(out var i) && i >= lo && i <= hi;
        for (var n = 1; n <= a.Count; n++)
        {
            if (a[n - 1] is not JsonObject r)
            {
                return $"evolve {n} is not {{\"to\": ..., \"level\": ...}}";
            }

            if (r.Select(kv => kv.Key).FirstOrDefault(k => k is not ("to" or "level" or "skill" or "min")) is { } odd)
            {
                return $"evolve {n}: \"{odd}\" is not a rule key (to, level, skill, min)";
            }

            if (!Num(r["to"], 0, MaxId - 1) || (int)r["to"]! == id)
            {
                return $"evolve {n}: \"to\" is another Medal, 000-{MaxId - 1:D3}";
            }

            if (!Num(r["level"], 1, 100))
            {
                return $"evolve {n}: \"level\" is 1-100";
            }

            if (r["skill"] is { } s && !Num(s, 0, SkillTypes - 1))
            {
                return $"evolve {n}: \"skill\" is a skill type, 0-7";
            }

            if ((r["min"] is { } m && !Num(m, 0, 100)) || (r["skill"] is null) != (r["min"] is null))
            {
                return $"evolve {n}: \"skill\" and \"min\" (0-100) go together";
            }
        }

        return null;
    }

    /// <summary>A rule of the file's "evolve" to a new Medal (030 on) the mod lacks (Meda2 ReCore's words), or null.</summary>
    public static string? CheckTargets(JsonObject j, ISet<int> newIds)
    {
        var rules = Evolve(j);
        for (var n = 0; n < rules.Count; n++)
        {
            if (rules[n].To >= Count && !newIds.Contains(rules[n].To))
            {
                return $"evolve {n + 1} goes to Medal {rules[n].To:D3}, which the mod does not have (give medals/{rules[n].To:D3}.json)";
            }
        }

        return null;
    }

    // each level above the one before and none after a null: the game checks forms from the 4th down and would skip one
    private static bool InOrder(JsonArray forms)
    {
        for (var i = 1; i < forms.Count; i++)
        {
            if (forms[i] is not null && (forms[i - 1] is null || (int)forms[i]! <= (int)forms[i - 1]!))
            {
                return false;
            }
        }

        return true;
    }

    /// <summary>What Meda2 ReCore refuses in a medals/NNN.json (its words), or null.</summary>
    public static string? Check(JsonObject j, bool isNew = false, int id = -1)
    {
        if (j.Select(kv => kv.Key).FirstOrDefault(k => !Keys.Contains(k)) is { } odd)
        {
            return $"\"{odd}\" is not a Medal key ({string.Join(", ", Keys)})";
        }

        if (!isNew && j["like"] is not null)
        {
            return "\"like\" is for a new Medal (030 on)";
        }

        static bool Num(JsonNode? n, int lo, int hi) => n is JsonValue v && v.TryGetValue<int>(out var i) && i >= lo && i <= hi;
        static bool List(JsonNode? n, int count, int lo, int hi, bool nulls) =>
            n is JsonArray a && a.Count == count && a.All(e => (nulls && e is null) || Num(e, lo, hi));

        if (j["attribute"] is { } at && !Num(at, 0, Attributes - 1))
        {
            return $"\"attribute\" is 0-{Attributes - 1}";
        }

        if (j["aim"] is { } aim && !Num(aim, 0, SkillTypes - 1))
        {
            return "\"aim\" is a skill type, 0-7";
        }

        if (j["compatibility"] is { } c && !Num(c, 0, CompatMax))
        {
            return $"\"compatibility\" is 0-{CompatMax}";
        }

        if (j["forms"] is { } f && !(List(f, 4, 1, 100, true) && InOrder((JsonArray)f)))
        {
            return "\"forms\" is 4 levels 1-100, each above the one before (null: no more forms)";
        }

        if (j["skills"] is { } s && !List(s, 8, 0, 100, false))
        {
            return "\"skills\" is 8 numbers 0-100 (each skill's step every 10 levels)";
        }

        if (j["medaforce"] is { } m && !List(m, 3, 0, Medaforces - 1, false))
        {
            return $"\"medaforce\" is 3 Medaforces 0-{Medaforces - 1} (open at levels 10, 30, 60)";
        }

        if (j["evolve"] is { } ev && CheckEvolve(ev, id) is { } evError)
        {
            return evError;
        }

        if (j["names"] is { } names)
        {
            if (names is not JsonObject o || o["en-US"] is null)
            {
                return "\"names\" needs \"en-US\"";
            }

            foreach (var (lang, value) in o)
            {
                if (!ModLangs.Valid(lang))
                {
                    return $"names.{lang} is not a language code (en-US, ja, fr...)";
                }

                if ((string?)value is not { Length: > 0 } text || ModLangs.Room(text) > NameMax)
                {
                    return $"names.{lang}: 1 to {NameMax} characters of the font";
                }
            }
        }

        return null;
    }
}
