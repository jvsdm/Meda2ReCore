using System.Buffers.Binary;
using System.Text.Json;
using System.Text.Json.Nodes;
using Medabots.Data.Text;

namespace Medabots.Data.Database;

/// <summary>A name list of the game: FE-terminated strings packed in a pool, then a table of pointers to them.</summary>
public sealed class NameList
{
    public required string Label { get; init; }        // the table's symbol (gMedabotNames, gMedapartNames, sMedapartCodes)
    public required int PoolAt { get; init; }
    public required int TableAt { get; init; }
    public int Count => Names.Count;
    public int OriginalCount { get; init; }
    public required List<int> Pointers { get; init; }   // ROM offset of each entry's original string (-1 = new)
    public required List<byte[]> Names { get; init; }   // each string with its FE
    public required Dictionary<int, int> Room { get; init; }   // per original string start: bytes up to the next one

    public static NameList Read(ReadOnlySpan<byte> rom, string label, int poolAt, int tableAt, int count)
    {
        var ptr = new int[count];
        for (var i = 0; i < count; i++)
        {
            ptr[i] = BinaryPrimitives.ReadInt32LittleEndian(rom[(tableAt + 4 * i)..]) - 0x08000000;
        }

        var starts = ptr.Distinct().Order().ToArray();
        var room = new Dictionary<int, int>();
        for (var k = 0; k < starts.Length; k++)
        {
            room[starts[k]] = (k + 1 < starts.Length ? starts[k + 1] : tableAt) - starts[k];
        }

        var names = new byte[count][];
        for (var i = 0; i < count; i++)
        {
            var end = ptr[i];
            while (rom[end] != 0xFE)
            {
                end++;
            }

            names[i] = rom[ptr[i]..(end + 1)].ToArray();
        }

        return new NameList { Label = label, PoolAt = poolAt, TableAt = tableAt, OriginalCount = count, Pointers = [.. ptr], Names = [.. names], Room = room };
    }

    /// <summary>A name as text: the game's font, codes as &lt;XX&gt; (the FE end is implicit).</summary>
    public string Text(int i) => TextCodec.Decode(Names[i][..^1]);

    public void Add(string text)
    {
        Pointers.Add(-1);
        Names.Add([0xFE]);
        SetText(Names.Count - 1, text);
    }

    public void SetText(int i, string text)
    {
        var bytes = TextCodec.Encode(text, $"{Label}[{i}]");
        Names[i] = [.. bytes[..^2], 0xFE];
    }
}

/// <summary>
/// The Medabot database of the ROM (Rokusho US layout, 0x3B827C–0x3BD5EC): gMedapartData (16 bytes per part kind,
/// 64 per model), the Medabot names (by head id), the Medapart names and the model codes ("BAT-11"). Project files:
/// data/medabots/NNN_name.json, one per Medabot, the way the user keeps them.
/// </summary>
public sealed class MedabotDatabase
{
    public const int DataAt = 0x3B827C, RegionEnd = 0x3BD5EC, Models = 120, Kinds = 4;
    public static readonly string[] KindNames = ["head", "right_arm", "left_arm", "legs"];

    /// <summary>Byte names of a part record (src/battle, src/engine: load_part_data users). Legs reuse 5-9.</summary>
    public static readonly string[] Fields =
        ["b0", "skill", "skill_type", "gender", "armor", "success", "power", "piercing", "uses", "cooldown", "b10", "price", "divisor", "b13", "b14", "b15"];

    public static readonly string[] LegFields =
        ["b0", "skill", "skill_type", "gender", "armor", "propulsion", "evasion", "defence", "proximity", "remoteness", "b10", "price", "divisor", "b13", "b14", "b15"];

    public required byte[] PartData { get; set; }       // Count * 64

    /// <summary>Medabots in the database: the game's 120 and the new ones (ids 120…).</summary>
    public int Count => BotNames.Count;

    /// <summary>New Medabots: id → the game's Medabot whose graphics (battle sprites, palette, walk, preview) it uses.</summary>
    public SortedDictionary<int, int> LooksLike { get; } = [];

    /// <summary>The most Medabots the engine takes here (above 240 the inventory needs the save's extra area).</summary>
    public const int MaxCount = 240;

    /// <summary>A new Medabot (the next id) as a copy of <paramref name="from"/>: stats, names and graphics.</summary>
    public int Add(int from, string name)
    {
        if (Count >= MaxCount)
        {
            throw new InvalidOperationException($"{MaxCount} Medabots at most.");
        }

        var id = Count;
        var data = new byte[(id + 1) * 64];
        PartData.CopyTo(data, 0);
        Array.Copy(PartData, from * 64, data, id * 64, 64);
        PartData = data;
        BotNames.Add(name);
        for (var k = 0; k < Kinds; k++)
        {
            PartNames.Add(PartNames.Text(from * 4 + k));
            PartCodes.Add(PartCodes.Text(from * 4 + k));
        }

        LooksLike[id] = LooksLike.TryGetValue(from, out var f) ? f : from;
        return id;
    }
    public required NameList BotNames { get; init; }
    public required NameList PartNames { get; init; }   // [model * 4 + kind]
    public required NameList PartCodes { get; init; }

    public static MedabotDatabase Extract(ReadOnlySpan<byte> rom) => new()
    {
        PartData = rom.Slice(DataAt, Models * 64).ToArray(),
        BotNames = NameList.Read(rom, "gMedabotNames", 0x3BA07C, 0x3BA4D8, Models),
        PartNames = NameList.Read(rom, "gMedapartNames", 0x3BA6B8, 0x3BB9CC, Models * Kinds),
        PartCodes = NameList.Read(rom, "sMedapartCodes", 0x3BC14C, 0x3BCE6C, Models * Kinds),
    };

    public static string FileName(int id, string name)
    {
        var safe = new string(name.ToLowerInvariant().Select(c => char.IsLetterOrDigit(c) ? c : '_').ToArray()).Trim('_');
        return $"{id:D3}_{(safe.Length == 0 ? "bot" : safe)}.json";
    }

    public JsonObject ToJson(int id)
    {
        var parts = new JsonObject();
        for (var k = 0; k < Kinds; k++)
        {
            var stats = new JsonObject();
            var names = k == 3 ? LegFields : Fields;
            for (var b = 0; b < 16; b++)
            {
                stats[names[b]] = PartData[id * 64 + k * 16 + b];
            }

            parts[KindNames[k]] = new JsonObject
            {
                ["name"] = PartNames.Text(id * 4 + k),
                ["code"] = PartCodes.Text(id * 4 + k),
                ["stats"] = stats,
            };
        }

        var json = new JsonObject { ["id"] = id, ["name"] = BotNames.Text(id) };
        if (LooksLike.TryGetValue(id, out var from))
        {
            json["looks_like"] = from;                  // a new Medabot: the graphics of this game Medabot
        }

        json["parts"] = parts;
        return json;
    }

    public void FromJson(JsonNode json, string where)
    {
        var id = (int)json["id"]!;
        if (id == Count && id >= Models)
        {
            var from = (int?)json["looks_like"] ?? throw new FormatException($"{where}: a new Medabot needs looks_like (0-119)");
            if (from is < 0 or >= Models)
            {
                throw new FormatException($"{where}: looks_like {from} is not a Medabot of the game (0-119)");
            }

            Add(from, "");
        }

        if (id < 0 || id >= Count)
        {
            throw new FormatException($"{where}: id {id} out of range (the next new Medabot is {Count})");
        }

        BotNames.SetText(id, (string?)json["name"] ?? "");
        for (var k = 0; k < Kinds; k++)
        {
            var p = json["parts"]?[KindNames[k]] ?? throw new FormatException($"{where}: no {KindNames[k]}");
            PartNames.SetText(id * 4 + k, (string?)p["name"] ?? "");
            PartCodes.SetText(id * 4 + k, (string?)p["code"] ?? "");
            var names = k == 3 ? LegFields : Fields;
            for (var b = 0; b < 16; b++)
            {
                var v = (int?)p["stats"]?[names[b]] ?? throw new FormatException($"{where}: {KindNames[k]}.{names[b]} missing");
                if (v is < 0 or > 255)
                {
                    throw new FormatException($"{where}: {KindNames[k]}.{names[b]} = {v} (0-255)");
                }

                PartData[id * 64 + k * 16 + b] = (byte)v;
            }
        }
    }

    public static readonly JsonSerializerOptions Pretty = new() { WriteIndented = true };

    /// <summary>
    /// Names the editor shows next to the numbers, read from the base ROM: skills (gSkillNames, by skill id; leg ids
    /// from 100 use gLegTypeNames) and skill types (gSkillTypeNames). Rokusho US addresses.
    /// </summary>
    public static (string[] Skills, string[] LegTypes, string[] SkillTypes) GameLists(ReadOnlySpan<byte> rom) =>
        (ReadNames(rom, 0x3BE6E8, 60), ReadNames(rom, 0x3BE97C, 7), ReadNames(rom, 0x3B6EC8, 8));

    public static string[] ReadNames(ReadOnlySpan<byte> rom, int table, int count)
    {
        var names = new string[count];
        for (var i = 0; i < count; i++)
        {
            var p = BinaryPrimitives.ReadInt32LittleEndian(rom[(table + 4 * i)..]) - 0x08000000;
            var e = p;
            while (rom[e] < 0xFE)
            {
                e++;
            }

            names[i] = TextCodec.Decode(rom[p..e].ToArray());
        }

        return names;
    }
}
