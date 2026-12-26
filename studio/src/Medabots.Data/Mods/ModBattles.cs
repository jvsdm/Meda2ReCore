using System.Globalization;
using System.Text.Json;
using System.Text.Json.Nodes;
using System.Text.RegularExpressions;
using Medabots.Data.Database;

namespace Medabots.Data.Mods;

/// <summary>An opponent of a Robattle as the game holds it (12 bytes).</summary>
public sealed record BattleOpponent(int[] Parts, int Medal, int Level, int Bot, int[] Rotation, int RotationLoop)
{
    /// <summary>The bot when the four parts are one bot's, else -1.</summary>
    public int Whole => Parts.All(p => p == Parts[0]) ? Parts[0] : -1;
}

/// <summary>
/// An opponent's line before a battle (gOpponentPreBattleMessages): the portrait header (side, set, face) and the text.
/// Side 1 is the player's side (line 0 is Ikki's own).
/// </summary>
public sealed record BattleLine(int Id, int Side, int Portrait, int Face, string Text);

/// <summary>A Robattle record of the game (gEncounterSetups, 0x28 bytes): its message, opponents, fixed-parts flag.</summary>
public sealed record GameBattle(int Id, int Message, int Rubberobo, int Count, bool FixedParts, BattleOpponent[] Opponents, byte[] Bytes);

/// <summary>
/// Robattles: the game's (read from Rokusho US) and a Meda2 ReCore mod's battles/NNN.json over them (docs/MODS.md,
/// "Robattles"): message, rubberobo, fixed_parts, opponents [{bot, head, right_arm, left_arm, legs, medal, level}];
/// what the file leaves out stays the game's. The file is edited in place (keys the Studio does not know survive).
/// </summary>
public static partial class ModBattles
{
    public const int TableAt = 0x3C1A00;   // Rokusho US: gEncounterSetups, a pointer per battle
    public const int MedalNamesPool = 0x3B6338, MedalNamesTable = 0x3B6410, Medals = 30;
    public const int MaxId = 65535; // Meda2 ReCore: past 255 its own Robattle command (0x89) carries the battle
    public const int LinesAt = 0x3C2BBC, Lines = 96; // gOpponentPreBattleMessages: a battle's "message" is 0-95
    public const int GameBattles = 246; // 000-245; from 246 a mod's new battles (Meda2 ReCore gives them whole)

    /// <summary>A battle the game does not have (246-255): the mod's file gives it whole.</summary>
    public static bool IsNew(int id) => id >= GameBattles;

    /// <summary>The first id from 246 that the mod has no file for, or -1.</summary>
    public static int NextFree(string modRoot)
    {
        var used = Ids(modRoot).ToHashSet();
        for (var id = GameBattles; id <= MaxId; id++)
        {
            if (!used.Contains(id))
            {
                return id;
            }
        }

        return -1;
    }

    /// <summary>The record a new battle starts from, as Meda2 ReCore does: line 4, then zeros (Medal 0, level 0, the AI).</summary>
    public static GameBattle Blank(int id)
    {
        var r = new byte[0x28];
        r[0] = 4; // the line most of the game's battles use (0 is Ikki's own)
        return Decode(id, r);
    }
    public static readonly string[] PartKeys = ["head", "right_arm", "left_arm", "legs"];

    /// <summary>The rotation's actions as the file names them, 0-7 (the game's gRotationActionMessages).</summary>
    public static readonly string[] ActionKeys = ["random", "head", "right_arm", "left_arm", "charge", "medaforce1", "medaforce2", "medaforce3"];

    /// <summary>The actions as the game's Medal screen says them.</summary>
    public static readonly string[] ActionNames =
    [
        "Perform a random action", "Use equipped Head parts", "Use equipped Right Arm parts", "Use equipped Left Arm parts",
        "Build up Medaforce", "Use Medaforce 1", "Use Medaforce 2", "Use Medaforce 3",
    ];

    /// <summary>
    /// Opponent i's AI rotation: 8 actions (0-7) and where it goes on after the 8th; Mod when the file gives it,
    /// else the game's (that opponent's place, or its first).
    /// </summary>
    public static (int[] Actions, int Loop, bool Mod) RotationOf(GameBattle game, JsonObject? battle, int i)
    {
        var g = game.Opponents[i < game.Count ? i : 0];
        if (battle?["opponents"] is JsonArray a && i < a.Count && a[i] is JsonObject o && o["rotation"] is JsonArray rot)
        {
            var actions = new int[8];
            for (var k = 0; k < Math.Min(8, rot.Count); k++)
            {
                actions[k] = ActionOf(rot[k]);
            }

            var loop = o["rotation_loop"] is JsonValue l && l.TryGetValue<int>(out var lv) ? lv : 0;
            return (actions, loop, true);
        }

        return ((int[])g.Rotation.Clone(), g.RotationLoop, false);
    }

    /// <summary>Writes the rotation (trailing "random" actions left out, the engine adds them); null puts the game's back.</summary>
    public static void SetRotation(JsonObject opponent, int[]? actions, int loop)
    {
        if (actions is null)
        {
            opponent.Remove("rotation");
            opponent.Remove("rotation_loop");
            return;
        }

        var n = 8;
        while (n > 1 && actions[n - 1] == 0)
        {
            n--;
        }

        opponent["rotation"] = new JsonArray(actions.Take(n).Select(a => (JsonNode)JsonValue.Create(ActionKeys[a])!).ToArray());
        if (loop == 0)
        {
            opponent.Remove("rotation_loop");
        }
        else
        {
            opponent["rotation_loop"] = loop;
        }
    }

    private static int ActionOf(JsonNode? n) =>
        n is JsonValue v && v.TryGetValue<int>(out var i) && i is >= 0 and <= 7 ? i
        : n is JsonValue s && s.TryGetValue<string>(out var t) && Array.IndexOf(ActionKeys, t) is >= 0 and var k ? k : -1;

    public static string Dir(string modRoot) => Path.Combine(modRoot, "battles");

    public static string FileOf(string modRoot, int id) => Path.Combine(Dir(modRoot), $"{id:D3}.json");

    public static List<int> Ids(string modRoot) =>
        !Directory.Exists(Dir(modRoot)) ? [] : Directory.EnumerateFiles(Dir(modRoot), "*.json")
            .Select(f => Path.GetFileNameWithoutExtension(f) is var n && n.Length is >= 3 and <= 5 && n.All(char.IsAsciiDigit) && (n.Length == 3 || n[0] != '0') && int.TryParse(n, out var v) && v <= MaxId ? v : -1)
            .Where(v => v >= 0).Order().ToList();

    /// <summary>The game's battles: the pointer table up to its first entry outside the ROM.</summary>
    public static List<GameBattle> ReadGame(ReadOnlySpan<byte> rom)
    {
        var list = new List<GameBattle>();
        for (var id = 0; id <= 255; id++) // the game's table: a byte's worth of pointers, the last ones other data
        {
            var p = BitConverter.ToInt32(rom.Slice(TableAt + 4 * id, 4));
            if (p < 0x08000000 || p >= 0x08000000 + rom.Length - 0x28)
            {
                break;
            }

            list.Add(Decode(id, rom.Slice(p - 0x08000000, 0x28).ToArray()));
        }

        return list;
    }

    public static GameBattle Decode(int id, byte[] r)
    {
        var opps = new BattleOpponent[3];
        for (var i = 0; i < 3; i++)
        {
            var o = 4 + 12 * i;
            var rot = new int[8];
            for (var k = 0; k < 4; k++)
            {
                rot[k * 2] = r[o + 6 + k] >> 4;
                rot[k * 2 + 1] = r[o + 6 + k] & 0xF;
            }

            opps[i] = new BattleOpponent([r[o], r[o + 1], r[o + 2], r[o + 3]], r[o + 4], r[o + 5], r[o] | r[o + 11] << 8, rot, r[o + 10]);
        }

        return new GameBattle(id, r[0], r[1], r[2], r[3] != 0, opps, r);
    }

    public const int NameMax = 17; // the plate: the game's longest name
    public static readonly string[] SpeakerParts = ["name", "before", "after"];

    /// <summary>The messages.txt key the Studio gives a battle's speaker part ("battle250_before").</summary>
    public static string SpeakerKey(int id, string part) => $"battle{id:D3}_{part}";

    /// <summary>
    /// What is wrong with the speaker's lines in the mod's lang/*/messages.txt (a key no language has, a name longer
    /// than 17 or on two lines), or null.
    /// </summary>
    public static string? CheckSpeakerLines(JsonObject battle, string modRoot)
    {
        if (battle["speaker"] is not JsonObject sp)
        {
            return null;
        }

        var files = ModMessageFile.Langs(modRoot).Select(l => ModMessageFile.Load(ModMessageFile.FileOf(modRoot, l))).ToList();
        foreach (var part in SpeakerParts)
        {
            if (sp[part] is not JsonValue v || !v.TryGetValue<string>(out var key))
            {
                continue;
            }

            var texts = files.Select(f => f.Get(key)).OfType<string>().ToList();
            if (texts.Count == 0)
            {
                return $"speaker line \"{key}\" is not in the mod's lang/*/messages.txt";
            }

            if (part == "name" && texts.FirstOrDefault(t => t.Contains('|') || t.Contains('<') || t.Length > NameMax) is { } bad)
            {
                return $"speaker name \"{key}\": 1 to {NameMax} characters, one line (\"{bad}\")";
            }
        }

        return null;
    }

    /// <summary>The opponents' lines before a battle (the game's 96), with whose portrait each opens.</summary>
    public static List<BattleLine> ReadLines(ReadOnlySpan<byte> rom)
    {
        var list = new List<BattleLine>();
        for (var id = 0; id < Lines; id++)
        {
            var p = BitConverter.ToInt32(rom.Slice(LinesAt + 4 * id, 4)) - 0x08000000;
            if (p < 0 || p >= rom.Length - 4)
            {
                break;
            }

            var bytes = rom.Slice(p, Text.TextCodec.Length(rom, p)).ToArray();
            var text = Regex.Replace(Text.TextCodec.Decode(bytes), "<[^>]*>", " ").Trim();
            text = Regex.Replace(text, @"\s+", " ");
            list.Add(bytes.Length >= 4 && bytes[0] == 0xFB
                ? new BattleLine(id, bytes[1], bytes[2], bytes[3], text)
                : new BattleLine(id, 0, -1, 0, text));
        }

        return list;
    }

    /// <summary>The Medals' names (the game's 30).</summary>
    public static NameList MedalNames(ReadOnlySpan<byte> rom) => NameList.Read(rom, "gMedalNames", MedalNamesPool, MedalNamesTable, Medals);

    public static JsonObject Load(string modRoot, int id) =>
        File.Exists(FileOf(modRoot, id)) ? JsonNode.Parse(File.ReadAllText(FileOf(modRoot, id))) as JsonObject ?? [] : [];

    public static void Save(string modRoot, int id, JsonObject battle)
    {
        Directory.CreateDirectory(Dir(modRoot));
        File.WriteAllText(FileOf(modRoot, id), battle.ToJsonString(new JsonSerializerOptions
        {
            WriteIndented = true, Encoder = System.Text.Encodings.Web.JavaScriptEncoder.UnsafeRelaxedJsonEscaping,
        }) + "\n");
    }

    public static void Remove(string modRoot, int id) => File.Delete(FileOf(modRoot, id));

    /// <summary>The opponents list of the file, made from the game's (count, bots, medals, levels) the first time.</summary>
    public static JsonArray Opponents(JsonObject battle, GameBattle game)
    {
        if (battle["opponents"] is JsonArray a)
        {
            return a;
        }

        var list = new JsonArray();
        for (var i = 0; i < Math.Clamp(game.Count, 1, 3); i++)
        {
            var o = game.Opponents[i];
            var op = new JsonObject();
            if (o.Whole >= 0)
            {
                op["bot"] = o.Whole;
            }
            else
            {
                for (var k = 0; k < 4; k++)
                {
                    op[PartKeys[k]] = o.Parts[k];
                }
            }

            op["medal"] = o.Medal;
            if (o.Level is >= 1 and <= 99)
            {
                op["level"] = o.Level; // the game's 0 (45 opponents) stays the game's: a file says 1-99
            }
            list.Add(op);
        }

        battle["opponents"] = list;
        return list;
    }

    /// <summary>
    /// The opponents as the battle will have them (the file over the game's): per opponent its 4 parts (a game bot's
    /// number, or -1 with the mod bot's key), Medal and level. For previews and summaries.
    /// </summary>
    public static List<(int[] Parts, string? ModKey, int Medal, int Level)> Effective(GameBattle game, JsonObject? battle)
    {
        var count = battle?["opponents"] is JsonArray arr ? arr.Count : Math.Clamp(game.Count, 1, 3);
        var list = new List<(int[], string?, int, int)>();
        for (var i = 0; i < count; i++)
        {
            var g = game.Opponents[i < game.Count ? i : 0];
            var parts = (int[])g.Parts.Clone();
            string? key = null;
            int medal = g.Medal, level = g.Level;
            if (battle?["opponents"] is JsonArray a && a[i] is JsonObject o)
            {
                if (o["bot"] is JsonValue b)
                {
                    if (b.TryGetValue<int>(out var n))
                    {
                        Array.Fill(parts, n);
                    }
                    else if (b.TryGetValue<string>(out var s))
                    {
                        key = s;
                        Array.Fill(parts, -1);
                    }
                }

                for (var k = 0; k < 4; k++)
                {
                    if (o[PartKeys[k]] is JsonValue p && p.TryGetValue<int>(out var pn))
                    {
                        parts[k] = pn;
                    }
                }

                if (o["medal"] is JsonValue m && m.TryGetValue<int>(out var mv))
                {
                    medal = mv;
                }

                if (o["level"] is JsonValue l && l.TryGetValue<int>(out var lv))
                {
                    level = lv;
                }
            }

            list.Add((parts, key, medal, level));
        }

        return list;
    }

    /// <summary>The scripts that start battle id ("robattle id, story, flags" in the Studio's script text).</summary>
    public static IEnumerable<int> ScriptsOf(Func<int, string> source, int scriptCount, int id)
    {
        for (var s = 0; s < scriptCount; s++)
        {
            foreach (Match m in Robattle().Matches(source(s)))
            {
                if (int.Parse(m.Groups[1].Value, CultureInfo.InvariantCulture) == id)
                {
                    yield return s;
                    break;
                }
            }
        }
    }

    /// <summary>Every battle each script starts: battle id → scripts (one pass over the scripts).</summary>
    public static Dictionary<int, List<int>> AllScripts(Func<int, string> source, int scriptCount)
    {
        var d = new Dictionary<int, List<int>>();
        for (var s = 0; s < scriptCount; s++)
        {
            foreach (Match m in Robattle().Matches(source(s)))
            {
                var id = int.Parse(m.Groups[1].Value, CultureInfo.InvariantCulture);
                if (!d.TryGetValue(id, out var list))
                {
                    d[id] = list = [];
                }

                if (!list.Contains(s))
                {
                    list.Add(s);
                }
            }
        }

        return d;
    }

    /// <summary>What the engine would refuse (the first one), or null.</summary>
    /// <remarks>newMedals: the mod's new Medals (030-593, medals/NNN.json); an opponent may carry one of them.</remarks>
    public static string? Check(JsonObject battle, MedabotDatabase db, ISet<string> modBots, int id = 0, ISet<int>? newMedals = null)
    {
        if (IsNew(id))
        {
            if (battle["opponents"] is not JsonArray given || given.Count == 0)
            {
                return $"a new battle ({GameBattles}-{MaxId}) needs its opponents";
            }

            for (var i = 0; i < given.Count; i++)
            {
                if (given[i] is JsonObject o && o["bot"] is null)
                {
                    return $"opponents[{i}] needs a bot (a new battle has no opponent of the game's)";
                }
            }
        }

        foreach (var (key, lo, hi) in new[] { ("message", 0, Lines - 1), ("rubberobo", 0, 255), ("fixed_parts", 0, 1) })
        {
            if (battle[key] is JsonValue v && !v.TryGetValue<bool>(out _) && (!v.TryGetValue<int>(out var n) || n < lo || n > hi))
            {
                return $"{key} must be {lo}-{hi}";
            }
        }

        if (battle["speaker"] is { } spn)
        {
            if (spn is not JsonObject sp)
            {
                return "speaker must be an object";
            }

            foreach (var part in SpeakerParts)
            {
                if (sp[part] is { } k && (k is not JsonValue kv || !kv.TryGetValue<string>(out var ks) || ks.Length == 0))
                {
                    return $"speaker.{part}: a key of the mod's lang/*/messages.txt";
                }
            }

            foreach (var (key, hi) in new[] { ("portrait", 254), ("face", 8), ("after_face", 8) })
            {
                if (sp[key] is { } x && (x is not JsonValue xv || !xv.TryGetValue<int>(out var xi) || xi < 0 || xi > hi))
                {
                    return $"speaker.{key} must be 0-{hi}";
                }
            }

            if (sp["portrait"] is null && (sp["before"] is not null || sp["after"] is not null))
            {
                return "speaker: a line needs a portrait (0-175 the game's, 176-254 the mod's)";
            }
        }

        if (battle["opponents"] is not { } node)
        {
            return null;
        }

        if (node is not JsonArray opps || opps.Count is < 1 or > 3)
        {
            return "opponents must be a list of 1 to 3";
        }

        for (var i = 0; i < opps.Count; i++)
        {
            if (opps[i] is not JsonObject o)
            {
                return $"opponents[{i}] must be an object";
            }

            var modBot = false;
            if (o["bot"] is JsonValue b)
            {
                if (b.TryGetValue<int>(out var n) ? n < 0 || n >= db.Count : !(b.TryGetValue<string>(out var s) && (modBots.Contains(s) || db.BotNames.Names.Select((_, k) => db.BotNames.Text(k)).Any(x => string.Equals(x, s, StringComparison.OrdinalIgnoreCase)))))
                {
                    return $"opponents[{i}].bot is not a bot of the game nor of the mod";
                }

                modBot = b.TryGetValue<string>(out var key) && modBots.Contains(key);
            }

            foreach (var k in PartKeys)
            {
                if (o[k] is { } p && (modBot || p is not JsonValue pv || !pv.TryGetValue<int>(out var pn) || pn < 0 || pn >= Math.Min(256, db.Count)))
                {
                    return $"opponents[{i}].{k}: a part of a bot of the game, only with a bot of the game";
                }
            }

            if (o["medal"] is JsonValue m && (!m.TryGetValue<int>(out var mv) || mv is < 0 or >= ModMedals.MaxId))
            {
                return $"opponents[{i}].medal must be 0-{ModMedals.MaxId - 1}";
            }

            if (o["medal"] is JsonValue m2 && m2.TryGetValue<int>(out var nv) && nv >= Medals && newMedals?.Contains(nv) != true)
            {
                return $"opponents[{i}].medal {nv}: the mod has no medals/{nv:D3}.json";
            }

            if (o["level"] is JsonValue l && (!l.TryGetValue<int>(out var lv) || lv is < 1 or > 99))
            {
                return $"opponents[{i}].level must be 1-99";
            }

            if (o["rotation"] is { } rn)
            {
                if (rn is not JsonArray rot || rot.Count is < 1 or > 8)
                {
                    return $"opponents[{i}].rotation must be a list of 1 to 8 actions";
                }

                for (var k = 0; k < rot.Count; k++)
                {
                    if (ActionOf(rot[k]) < 0)
                    {
                        return $"opponents[{i}].rotation[{k}]: 0-7 or random, head, right_arm, left_arm, charge, medaforce1-3";
                    }
                }
            }

            if (o["rotation_loop"] is { } ln && (o["rotation"] is null || ln is not JsonValue lv2 || !lv2.TryGetValue<int>(out var loop) || loop is < 0 or > 7))
            {
                return $"opponents[{i}].rotation_loop must be 0-7, with a rotation";
            }
        }

        return null;
    }

    // ---- the ROM project (data/battles/NNN.json, the same file; the build writes the 0x28 bytes) ----

    /// <summary>Where a ROM project keeps its battles: data/battles/NNN.json (ModBattles' "mod root" is data/).</summary>
    public static string RomDataRoot(string projectRoot) => Path.Combine(projectRoot, "data");

    /// <summary>
    /// What a ROM build cannot carry (the first one), or null: the game's battles only (000-245), no speaker (the
    /// mod's own lines), bots of the game (0-255, by number or name), the game's 30 Medals. Then <see cref="Check"/>.
    /// </summary>
    public static string? CheckRom(JsonObject battle, MedabotDatabase db, int id)
    {
        if (id < 0 || id >= GameBattles)
        {
            return $"a ROM has battles 000-{GameBattles - 1}; {id} is a Meda2 ReCore mod's";
        }

        if (battle["speaker"] is not null)
        {
            return "speaker (the opponent's own lines) is a Meda2 ReCore mod's: the ROM's battle says its message";
        }

        if (battle["opponents"] is JsonArray opps)
        {
            for (var i = 0; i < opps.Count; i++)
            {
                if (opps[i] is JsonObject o && o["medal"] is JsonValue m && m.TryGetValue<int>(out var mv) && mv >= Medals)
                {
                    return $"opponents[{i}].medal {mv}: the ROM has Medals 0-{Medals - 1}";
                }

                if (opps[i] is JsonObject b && b["bot"] is JsonValue bv && BotOf(bv, db) is var n && n is < 0 or > 255)
                {
                    return $"opponents[{i}].bot: a bot of the game (0-255, or its name)";
                }
            }
        }

        return Check(battle, db, new HashSet<string>(), id);
    }

    private static int BotOf(JsonValue v, MedabotDatabase db)
    {
        if (v.TryGetValue<int>(out var n))
        {
            return n;
        }

        if (v.TryGetValue<string>(out var s))
        {
            for (var k = 0; k < db.Count; k++)
            {
                if (string.Equals(db.BotNames.Text(k), s, StringComparison.OrdinalIgnoreCase))
                {
                    return k;
                }
            }
        }

        return -1;
    }

    /// <summary>
    /// The battle's 0x28 bytes with the file over the game's, as Meda2 ReCore makes them (port_mod_battle): message,
    /// rubberobo; given opponents start from the game's in that place (or its first) with fixed parts; then the bot
    /// (all four parts), single parts, Medal, level, rotation; fixed_parts last. Check it with <see cref="CheckRom"/> first.
    /// </summary>
    public static byte[] Encode(GameBattle game, JsonObject battle, MedabotDatabase db)
    {
        var r = (byte[])game.Bytes.Clone();
        int? Int(JsonNode? n) => n is JsonValue v ? v.TryGetValue<int>(out var i) ? i : v.TryGetValue<bool>(out var b) ? (b ? 1 : 0) : null : null;
        if (Int(battle["message"]) is { } msg)
        {
            r[0] = (byte)msg;
        }

        if (Int(battle["rubberobo"]) is { } rub)
        {
            r[1] = (byte)rub;
        }

        if (battle["opponents"] is JsonArray opps && opps.Count is >= 1 and <= 3)
        {
            var had = game.Bytes[2] != 0 ? game.Bytes[2] : 1;
            r[2] = (byte)opps.Count;
            r[3] = 1; // the file's opponents keep the parts it gives (the game re-rolls them otherwise)
            for (var i = 0; i < opps.Count; i++)
            {
                var at = 4 + 12 * i;
                Array.Copy(game.Bytes, 4 + 12 * (i < had ? i : 0), r, at, 12);
                if (opps[i] is not JsonObject o)
                {
                    continue;
                }

                if (o["bot"] is JsonValue bv && BotOf(bv, db) is >= 0 and var bot)
                {
                    r.AsSpan(at, 4).Fill((byte)bot);
                    r[at + 11] = (byte)(bot >> 8);
                }

                for (var k = 0; k < 4; k++)
                {
                    if (Int(o[PartKeys[k]]) is { } part)
                    {
                        r[at + k] = (byte)part;
                    }
                }

                if (Int(o["medal"]) is { } medal)
                {
                    r[at + 4] = (byte)medal;
                }

                if (Int(o["level"]) is { } level)
                {
                    r[at + 5] = (byte)level;
                }

                if (o["rotation"] is JsonArray)
                {
                    var (actions, loop, _) = RotationOf(game, battle, i);
                    for (var k = 0; k < 4; k++)
                    {
                        r[at + 6 + k] = (byte)(Math.Max(0, actions[k * 2]) << 4 | Math.Max(0, actions[k * 2 + 1]));
                    }

                    r[at + 10] = (byte)loop;
                }
            }
        }

        if (Int(battle["fixed_parts"]) is { } fixedParts)
        {
            r[3] = (byte)fixedParts;
        }

        return r;
    }

    [GeneratedRegex(@"^\s*robattle\s+(\d+)\s*,", RegexOptions.Multiline)]
    private static partial Regex Robattle();
}
