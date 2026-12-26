using Medabots.Data.Rom;

namespace Medabots.Data.Tests;

/// <summary>Two ROMs: the byte runs that differ (joined across small gaps), and what the tables say (a battle's level, a bot's stat).</summary>
public class RomDiffTests
{
    [Fact]
    public void Ranges_join_small_gaps()
    {
        var a = new byte[64];
        var b = (byte[])a.Clone();
        b[3] = 1;
        b[6] = 1;   // 2 equal bytes between: joined
        b[40] = 1;  // far: its own run
        Assert.Equal([(3, 7), (40, 41)], RomDiff.Ranges(a, b));
        Assert.Empty(RomDiff.Ranges(a, a));
    }

    [Fact]
    public void A_battle_and_a_bot_changed()
    {
        var path = Path.Combine(Environment.GetEnvironmentVariable("MEDABOTS_ROMS") ?? @"D:\claude-brain\Medabots", "Medabots - Rokusho (USA).gba");
        if (!File.Exists(path))
        {
            return;
        }

        var a = File.ReadAllBytes(path);
        var b = (byte[])a.Clone();
        b[0x3BF529] = 30;                       // battle 010, opponent 1: level 25 → 30
        b[Medabots.Data.Database.MedabotDatabase.DataAt + 5 * 64 + 4] ^= 1; // bot 005's head: armor
        var list = RomDiff.Compare(a, b);
        Assert.Contains(list, c => c.Group == "Robattles" && c.File == "010" && c.Details.Any(d => d.Contains("level") && d.Contains("25") && d.Contains("30")));
        Assert.Contains(list, c => c.Group == "Medabots" && c.File.StartsWith("005") && c.Details.Any(d => d.Contains("armor")));
        Assert.DoesNotContain(list, c => c.Group == "Lines");
        var bytes = list.Where(c => c.Group.StartsWith("Bytes")).ToList();
        Assert.Equal(2, bytes.Count);
        Assert.Contains(bytes, c => c.File == "gMedapartData");
        Assert.Empty(RomDiff.Compare(a, a));
    }
}
