using System.Text.Json;
using System.Text.Json.Nodes;
using Medabots.Data.Database;
using Medabots.Data.Gba;

namespace Medabots.Data.Mods;

/// <summary>
/// A Meda2 ReCore mod's Medabots (docs/MODS.md of the Native, "A bot"): bots/&lt;key&gt;.json, one bot a file, the key
/// its file name. A bot starts from a game bot ("base": its number 0-119 or English name) and writes only what differs:
/// names (en-US all five; any other language field by field), part stats, a palette, shops and encounters. The file is kept as
/// JSON and edited in place, so keys the Studio does not know survive.
/// </summary>
public static class ModBots
{
    public const int GameBots = 120, MaxName = 14, Shops = 15, MaxEncounters = 16;
    public static readonly string[] NameKeys = ["bot", "head", "right_arm", "left_arm", "legs"];
    public static readonly string[] PartKeys = ["head", "right_arm", "left_arm", "legs"];

    public sealed record Field(string Name, int Byte, int Lo, int Hi, string Help);

    /// <summary>The techniques a part or Drive may have (port_mods.c PORT_TECHNIQUE_MAX): the game's 0-59 and the
    /// Medarot 3 actions 60-70 (Meda2 ReCore's EXP_M3_ACTIONS).</summary>
    public const int MaxTechnique = 70;

    /// <summary>The English names of techniques 60-70 (Meda2 ReCore tools/native/m3_actions.json).</summary>
    public static readonly string[] M3TechniqueNames =
        ["Reflect", "DmgReduce", "PerfDisabl", "Countdown", "Homesick", "ScanClear", "ConcealClr", "Buff Clear", "StanceBrk", "SpdChange", "AilChange"];

    /// <summary>The engine's field names of a head or arm record (platform/pc/port_mods.c kArmFields).</summary>
    public static readonly Field[] ArmFields =
    [
        new("medal_compat", 0, 0, 29, "Medal compatibility (one of the 30 Medals)"), new("technique", 1, 0, MaxTechnique, "the skill: the game's 0-59 or a Medarot 3 action 60-70"),
        new("speciality", 2, 0, 7, "the part's speciality"), new("female", 3, 0, 1, "female part"), new("armor", 4, 1, 255, "armor"),
        new("success", 5, 0, 255, "success"), new("power", 6, 0, 255, "power"), new("chain_reaction", 7, 0, 1, "the ◎ mark"),
        new("uses_or_charge", 8, 0, 255, "head: uses; arms: charge"), new("radiation", 9, 0, 255, "radiation"),
        new("u10", 10, 0, 255, "unknown: keep the base's"), new("buy_price", 11, 0, 255, "shop price × 100"),
        new("u12", 12, 0, 255, "unknown"), new("u13", 13, 0, 255, "unknown"), new("u14", 14, 0, 255, "unknown"), new("u15", 15, 0, 255, "unknown"),
    ];

    /// <summary>The engine's field names of a legs record (kLegFields).</summary>
    public static readonly Field[] LegFields =
    [
        new("medal_compat", 0, 0, 29, "Medal compatibility"), new("leg_type", 1, 100, 106, "the leg type"), new("speciality", 2, 0, 0, "always 0"),
        new("female", 3, 0, 1, "female part"), new("armor", 4, 1, 255, "armor"), new("propulsion", 5, 0, 255, "speed, turn order"),
        new("evasion", 6, 0, 255, "evasion"), new("defense", 7, 0, 255, "defense"), new("proximity", 8, 0, 255, "proximity"),
        new("remoteness", 9, 0, 255, "remoteness"), new("u10", 10, 0, 255, "unknown: keep the base's"), new("buy_price", 11, 0, 255, "shop price × 100"),
        new("u12", 12, 0, 255, "unknown"), new("u13", 13, 0, 255, "unknown"), new("u14", 14, 0, 255, "unknown"), new("u15", 15, 0, 255, "unknown"),
    ];

    public static Field[] FieldsOf(int part) => part == 3 ? LegFields : ArmFields;

    /// <summary>A bot's key: its file name without .json (letters, digits, _, -; at most 31).</summary>
    public static bool ValidKey(string key) =>
        key.Length is > 0 and <= 31 && key.All(c => char.IsAsciiLetterOrDigit(c) || c is '_' or '-');

    /// <summary>The mod's bots by key (files whose name is not a key are left out).</summary>
    public static SortedDictionary<string, string> Files(string modRoot)
    {
        var found = new SortedDictionary<string, string>(StringComparer.Ordinal);
        var dir = Path.Combine(modRoot, "bots");
        if (!Directory.Exists(dir))
        {
            return found;
        }

        foreach (var f in Directory.EnumerateFiles(dir, "*.json"))
        {
            var key = Path.GetFileNameWithoutExtension(f);
            if (ValidKey(key))
            {
                found[key] = f;
            }
        }

        return found;
    }

    public static JsonObject Load(string path) => JsonNode.Parse(File.ReadAllText(path)) as JsonObject ?? new JsonObject();

    public static void Save(string path, JsonObject bot)
    {
        Directory.CreateDirectory(Path.GetDirectoryName(path)!);
        File.WriteAllText(path, bot.ToJsonString(new JsonSerializerOptions { WriteIndented = true, Encoder = System.Text.Encodings.Web.JavaScriptEncoder.UnsafeRelaxedJsonEscaping }) + "\n");
    }

    /// <summary>The base's number: "base" as a number, or a game bot's English name (case ignored); -1 when neither.</summary>
    public static int BaseOf(JsonObject bot, MedabotDatabase db)
    {
        var v = bot["base"];
        if (v is JsonValue n && n.TryGetValue<int>(out var id))
        {
            return id is >= 0 and < GameBots ? id : -1;
        }

        if (v is JsonValue s && s.TryGetValue<string>(out var name))
        {
            for (var i = 0; i < Math.Min(GameBots, db.Count); i++)
            {
                if (string.Equals(db.BotNames.Text(i), name, StringComparison.OrdinalIgnoreCase))
                {
                    return i;
                }
            }
        }

        return -1;
    }

    /// <summary>A new mod bot from game bot <paramref name="baseBot"/>: its names (English, and Japanese when given), nothing else changed.</summary>
    public static JsonObject NewFrom(int baseBot, MedabotDatabase db, IReadOnlyList<string>? ja = null)
    {
        var en = new JsonObject { ["bot"] = Cut(db.BotNames.Text(baseBot)) };
        for (var k = 0; k < 4; k++)
        {
            en[NameKeys[k + 1]] = Cut(db.PartNames.Text(baseBot * 4 + k));
        }

        var names = new JsonObject { ["en-US"] = en };
        if (ja?.Any(n => n.Length > 0) == true)
        {
            var o = new JsonObject();
            for (var k = 0; k < NameKeys.Length; k++)
            {
                if (ja[k].Length > 0 && ModLangs.Room(ja[k]) <= MaxName)
                {
                    o[NameKeys[k]] = ja[k];
                }
            }

            names["ja"] = o;
        }

        return new JsonObject { ["base"] = baseBot, ["names"] = names };
    }

    private static string Cut(string s) => s.Length <= MaxName ? s : s[..MaxName];

    /// <summary>The base's name of a slot (for the names a language leaves out): the en-US one, or the game's.</summary>
    public static string Name(JsonObject bot, string lang, int slot) => (string?)bot["names"]?[lang]?[NameKeys[slot]] ?? "";

    public static void SetName(JsonObject bot, string lang, int slot, string text)
    {
        var names = bot["names"] as JsonObject ?? (JsonObject)(bot["names"] = new JsonObject());
        var l = names[lang] as JsonObject ?? (JsonObject)(names[lang] = new JsonObject());
        if (text.Length == 0 && lang != "en-US")
        {
            l.Remove(NameKeys[slot]);
            if (l.Count == 0)
            {
                names.Remove(lang);
            }

            return;
        }

        l[NameKeys[slot]] = text;
    }

    /// <summary>The 16 bytes of part <paramref name="part"/> as the game gets them: the base's record, the file's fields over it.</summary>
    public static byte[] Record(JsonObject bot, MedabotDatabase db, int part)
    {
        var b = Math.Max(0, BaseOf(bot, db));
        var rec = db.PartData.AsSpan(b * 64 + part * 16, 16).ToArray();
        if (bot["parts"]?[PartKeys[part]]?["stats"] is JsonObject stats)
        {
            foreach (var f in FieldsOf(part))
            {
                if (stats[f.Name] is JsonValue v && v.TryGetValue<int>(out var x) && x >= f.Lo && x <= f.Hi)
                {
                    rec[f.Byte] = (byte)x;
                }
            }
        }

        return rec;
    }

    /// <summary>Writes a stat; a value equal to the base's is taken out of the file (the file says only what differs).</summary>
    public static void SetStat(JsonObject bot, MedabotDatabase db, int part, Field f, int value)
    {
        var b = Math.Max(0, BaseOf(bot, db));
        var parts = bot["parts"] as JsonObject ?? (JsonObject)(bot["parts"] = new JsonObject());
        var p = parts[PartKeys[part]] as JsonObject ?? (JsonObject)(parts[PartKeys[part]] = new JsonObject());
        var stats = p["stats"] as JsonObject ?? (JsonObject)(p["stats"] = new JsonObject());
        if (value == db.PartData[b * 64 + part * 16 + f.Byte])
        {
            stats.Remove(f.Name);
        }
        else
        {
            stats[f.Name] = value;
        }

        if (stats.Count == 0)
        {
            p.Remove("stats");
        }

        if (p.Count == 0)
        {
            parts.Remove(PartKeys[part]);
        }

        if (parts.Count == 0)
        {
            bot.Remove("parts");
        }
    }

    /// <summary>parts.&lt;part&gt;.anim: a game move (a number 0-131), a move of the mod (its anim/seq key), or null: its skill's.</summary>
    public static JsonNode? Anim(JsonObject bot, int part) => bot["parts"]?[PartKeys[part]]?["anim"];

    /// <summary>Writes parts.&lt;part&gt;.anim (null takes it out, and the empty objects with it).</summary>
    public static void SetAnim(JsonObject bot, int part, JsonNode? value)
    {
        var parts = bot["parts"] as JsonObject ?? (JsonObject)(bot["parts"] = new JsonObject());
        var p = parts[PartKeys[part]] as JsonObject ?? (JsonObject)(parts[PartKeys[part]] = new JsonObject());
        if (value is null)
        {
            p.Remove("anim");
        }
        else
        {
            p["anim"] = value;
        }

        if (p.Count == 0)
        {
            parts.Remove(PartKeys[part]);
        }

        if (parts.Count == 0)
        {
            bot.Remove("parts");
        }
    }

    /// <summary>
    /// The place in a move list (the game's 0-131, then <paramref name="modKeys"/>) of an "anim" value; null, or a
    /// key the mod lacks: <paramref name="otherwise"/>.
    /// </summary>
    public static int MoveIndex(JsonNode? anim, IReadOnlyList<string> modKeys, int otherwise, int gameMoves = 132)
    {
        if (anim is JsonValue v && v.TryGetValue<int>(out var n))
        {
            return n is >= 0 and < 132 ? n : otherwise;
        }

        if (anim is JsonValue s && s.TryGetValue<string>(out var key))
        {
            var i = modKeys.ToList().FindIndex(k => string.Equals(k, key, StringComparison.OrdinalIgnoreCase));
            return i >= 0 ? gameMoves + i : otherwise;
        }

        return otherwise;
    }

    /// <summary>The bot's palette ("#RRGGBB" ×16), or null: the base's colours.</summary>
    public static GbaColor[]? Palette(JsonObject bot)
    {
        if (bot["palette"] is not JsonArray a || a.Count != 16)
        {
            return null;
        }

        var pal = new GbaColor[16];
        for (var i = 0; i < 16; i++)
        {
            var s = (string?)a[i] ?? "";
            if (s.Length != 7 || s[0] != '#' || !int.TryParse(s[1..], System.Globalization.NumberStyles.HexNumber, null, out var rgb))
            {
                return null;
            }

            pal[i] = GbaColor.FromRgb(rgb >> 16, (rgb >> 8) & 255, rgb & 255);
        }

        return pal;
    }

    public static void SetPalette(JsonObject bot, GbaColor[]? pal)
    {
        if (pal is null)
        {
            bot.Remove("palette");
            return;
        }

        bot["palette"] = new JsonArray(pal.Select(c => (JsonNode)$"#{c.R:X2}{c.G:X2}{c.B:X2}").ToArray());
    }

    public static List<int> ShopList(JsonObject bot) =>
        bot["shop"] is JsonArray a ? a.Select(n => n is JsonValue v && v.TryGetValue<int>(out var x) ? x : -1).Where(x => x >= 0).ToList() : [];

    public static void SetShops(JsonObject bot, IEnumerable<int> shops)
    {
        var list = shops.Distinct().Order().ToList();
        if (list.Count == 0)
        {
            bot.Remove("shop");
        }
        else
        {
            bot["shop"] = new JsonArray(list.Select(x => (JsonNode)x).ToArray());
        }
    }

    public sealed record Encounter(int Area, int FromPhase, int Chance, int Level);

    public static List<Encounter> Encounters(JsonObject bot) =>
        bot["encounters"] is JsonArray a
            ? a.OfType<JsonObject>().Select(e => new Encounter((int?)e["area"] ?? 0, (int?)e["from_phase"] ?? 0, (int?)e["chance"] ?? 5, (int?)e["level"] ?? 0)).ToList()
            : [];

    public static void SetEncounters(JsonObject bot, IEnumerable<Encounter> list)
    {
        var arr = new JsonArray(list.Select(e => (JsonNode)new JsonObject
        {
            ["area"] = e.Area, ["from_phase"] = e.FromPhase, ["chance"] = e.Chance, ["level"] = e.Level,
        }).ToArray());
        if (arr.Count == 0)
        {
            bot.Remove("encounters");
        }
        else
        {
            bot["encounters"] = arr;
        }
    }

    /// <summary>What the engine would refuse that the Studio can see (names, ranges), or null.</summary>
    public static string? Check(JsonObject bot, MedabotDatabase db)
    {
        if (BaseOf(bot, db) < 0)
        {
            return "base: not a bot of the game";
        }

        for (var s = 0; s < 5; s++)
        {
            if (Name(bot, "en-US", s).Length == 0)
            {
                return $"names.en-US.{NameKeys[s]} missing";
            }

            foreach (var l in ModLangs.Of(bot["names"]))
            {
                if (!ModLangs.Valid(l))
                {
                    return $"names.{l} is not a language code (en-US, ja, fr...)";
                }

                if (Name(bot, l, s).Length > MaxName)
                {
                    return $"names.{l}.{NameKeys[s]} is longer than {MaxName} characters";
                }

                if (ModLangs.Game.Contains(l) && ModLangs.Room(Name(bot, l, s)) > MaxName)
                {
                    return $"names.{l}.{NameKeys[s]} is too long: Japanese letters take more room, at most 12 of them";
                }
            }
        }

        if (ShopList(bot).Any(x => x >= Shops))
        {
            return $"shop: 0-{Shops - 1}";
        }

        var enc = Encounters(bot);
        if (enc.Count > MaxEncounters)
        {
            return $"encounters: up to {MaxEncounters}";
        }

        return enc.FirstOrDefault(e => e.Area is < 0 or > 65534 || e.FromPhase is < 0 or > 255 || e.Chance is < 1 or > 100 || e.Level is < 0 or > 99) is { } bad
            ? $"encounter in area {bad.Area}: area 0-65534, from_phase 0-255, chance 1-100, level 0-99"
            : null;
    }
}
