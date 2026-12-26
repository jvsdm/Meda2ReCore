using System.Buffers.Binary;
using System.Text.RegularExpressions;
using Medabots.Data.Database;
using Medabots.Data.Text;

namespace Medabots.Data.Mods;

/// <summary>A skill as the game names and explains it: ids 0-59 (heads and arms), 100-106 (leg types).</summary>
public sealed record SkillInfo(int Id, string Name, string Help);

/// <summary>One part (the game's bot, or a mod's by key) with the numbers that make its attack or its legs.</summary>
public sealed record PartRow(int Bot, string? ModKey, string BotName, int Kind, string PartName, byte[] Record)
{
    public int Skill => Record[1];
    public int Type => Record[2];
    public int Armor => Record[4];
    public int Success => Record[5]; // legs: propulsion
    public int Power => Record[6];   // legs: evasion
    public int Charge => Record[8];  // head: uses; arms: charge; legs: proximity
    public bool Chain => Kind < 3 && Record[7] != 0;
    public int Price => Record[11] * 100;
}

/// <summary>
/// Every skill and every part at once (docs/PLANO_FERRAMENTAS.md, "Ataques e tipos de peça"): what a skill does is
/// the engine's code (gActionScripts, the AI's handlers by skill id); the numbers are each part's record. Rokusho US.
/// </summary>
public static partial class PartCatalog
{
    public const int SkillHelpAt = 0x3BE3E4, LegHelpAt = 0x3BE92C, Skills = 60, LegTypes = 7, FirstLeg = 100;

    public static List<SkillInfo> ReadSkills(ReadOnlySpan<byte> rom)
    {
        var (skills, legs, _) = MedabotDatabase.GameLists(rom);
        var list = new List<SkillInfo>();
        for (var i = 0; i < Skills; i++)
        {
            list.Add(new SkillInfo(i, skills[i], Help(rom, SkillHelpAt, i)));
        }

        for (var i = 0; i < LegTypes; i++)
        {
            list.Add(new SkillInfo(FirstLeg + i, legs[i], Help(rom, LegHelpAt, i)));
        }

        return list;
    }

    /// <summary>A help message (run_message) as plain text: its header and controls taken out.</summary>
    private static string Help(ReadOnlySpan<byte> rom, int table, int i)
    {
        var p = BinaryPrimitives.ReadInt32LittleEndian(rom[(table + 4 * i)..]) - 0x08000000;
        if (p < 0 || p >= rom.Length - 4)
        {
            return "";
        }

        var bytes = rom.Slice(p, TextCodec.Length(rom, p)).ToArray();
        var text = Tags().Replace(TextCodec.Decode(bytes), " ");
        return Spaces().Replace(text, " ").Trim();
    }

    /// <summary>The game's parts, then the mod's bots' (their records as the engine makes them: base + stats).</summary>
    public static List<PartRow> Parts(MedabotDatabase db, string? modRoot)
    {
        var list = new List<PartRow>();
        for (var b = 0; b < db.Count; b++)
        {
            for (var k = 0; k < 4; k++)
            {
                list.Add(new PartRow(b, null, db.BotNames.Text(b), k, db.PartNames.Text(b * 4 + k), db.PartData.AsSpan(b * 64 + k * 16, 16).ToArray()));
            }
        }

        if (modRoot is not null)
        {
            foreach (var (key, path) in ModBots.Files(modRoot))
            {
                try
                {
                    var bot = ModBots.Load(path);
                    var name = ModBots.Name(bot, "en-US", 0) is { Length: > 0 } n ? n : key;
                    for (var k = 0; k < 4; k++)
                    {
                        var part = ModBots.Name(bot, "en-US", k + 1) is { Length: > 0 } pn ? pn : key;
                        list.Add(new PartRow(-1, key, name, k, part, ModBots.Record(bot, db, k)));
                    }
                }
                catch (System.Text.Json.JsonException)
                {
                }
            }
        }

        return list;
    }

    /// <summary>The parts with skill id (a leg type from 100).</summary>
    public static IEnumerable<PartRow> WithSkill(IEnumerable<PartRow> parts, int skill) =>
        parts.Where(p => p.Skill == skill && (skill >= FirstLeg) == (p.Kind == 3));

    [GeneratedRegex("<[^>]*>")]
    private static partial Regex Tags();

    [GeneratedRegex(@"\s+")]
    private static partial Regex Spaces();
}
