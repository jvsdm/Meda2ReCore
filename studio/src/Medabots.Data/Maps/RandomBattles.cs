using System.Text.Json.Nodes;

namespace Medabots.Data.Maps;

/// <summary>One random Robattle of an area with its own chance (Meda2 ReCore mods: area.json "encounter_groups" as a list).</summary>
public sealed class RandomBattle
{
    public int Battle { get; set; }
    public int Chance { get; set; }
}

/// <summary>
/// An area's random Robattles as Meda2 ReCore reads them: the game's 4 groups (battle ids 0-255, rolled 40/30/20/10),
/// or a list of up to 32 battles (0-65535), each with its own percent, adding up to 100.
/// </summary>
public static class RandomBattles
{
    public const int Max = 32;
    public const int MaxBattle = 65535;
    public static readonly int[] GroupChances = [40, 30, 20, 10];

    /// <summary>The 4 groups as a list: the same battle in two groups is one row with both chances.</summary>
    public static List<RandomBattle> FromGroups(byte[] groups)
    {
        var list = new List<RandomBattle>();
        for (var i = 0; i < 4; i++)
        {
            if (list.Find(r => r.Battle == groups[i]) is { } same)
            {
                same.Chance += GroupChances[i];
            }
            else
            {
                list.Add(new RandomBattle { Battle = groups[i], Chance = GroupChances[i] });
            }
        }

        return list;
    }

    /// <summary>The list form of "encounter_groups" (objects), or null for the 4 numbers.</summary>
    public static List<RandomBattle>? Read(JsonNode? node) =>
        node is JsonArray a && a.Count > 0 && a[0] is JsonObject
            ? a.Select(e => new RandomBattle { Battle = (int?)e?["battle"] ?? 0, Chance = (int?)e?["chance"] ?? 0 }).ToList()
            : null;

    public static JsonArray Write(IEnumerable<RandomBattle> list) =>
        new(list.Select(r => (JsonNode)new JsonObject { ["battle"] = r.Battle, ["chance"] = r.Chance }).ToArray());

    /// <summary>What Meda2 ReCore refuses at load (its words), or null. isBattle: the mod has battles/NNN.json for a new id.</summary>
    public static string? Check(IReadOnlyList<RandomBattle> list, Func<int, bool> isBattle)
    {
        if (list.Count == 0)
        {
            return "\"encounter_groups\": the list has no battle";
        }

        if (list.Count > Max)
        {
            return $"\"encounter_groups\" has {list.Count} battles, {Max} at most";
        }

        for (var i = 0; i < list.Count; i++)
        {
            if (list[i].Battle is < 0 or > MaxBattle)
            {
                return $"\"encounter_groups\"[{i}]: \"battle\" is 0-{MaxBattle}";
            }

            if (list[i].Chance is < 1 or > 100)
            {
                return $"\"encounter_groups\"[{i}]: \"chance\" is 1-100 (percent)";
            }
        }

        var sum = list.Sum(r => r.Chance);
        if (sum != 100)
        {
            return $"\"encounter_groups\": the chances add up to {sum}, not 100";
        }

        foreach (var r in list)
        {
            if (r.Battle >= Mods.ModBattles.GameBattles && !isBattle(r.Battle))
            {
                return $"\"encounter_groups\": battle {r.Battle} is not the game's (0-{Mods.ModBattles.GameBattles - 1}) nor a battles/{r.Battle:D3}.json of the mod";
            }
        }

        return null;
    }
}
