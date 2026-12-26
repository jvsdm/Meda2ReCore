using System.Text.Json.Nodes;
using Medabots.Data.Build;
using Medabots.Data.Database;
using Medabots.Data.Mods;

namespace Medabots.Data.Tests;

/// <summary>
/// Robattles in a ROM project: data/battles/NNN.json made into the 0x28 bytes as Meda2 ReCore makes them, what a ROM
/// cannot carry, and the records block (the game's bytes back without files).
/// </summary>
public class RomBattlesTests
{
    [Fact]
    public void Files_become_the_records_bytes()
    {
        var path = Path.Combine(Environment.GetEnvironmentVariable("MEDABOTS_ROMS") ?? @"D:\claude-brain\Medabots", "Medabots - Rokusho (USA).gba");
        if (!File.Exists(path))
        {
            return;
        }

        var rom = File.ReadAllBytes(path);
        var db = MedabotDatabase.Extract(rom);
        var game = ModBattles.ReadGame(rom);

        // an empty file: the game's bytes
        foreach (var g in game)
        {
            Assert.Equal(g.Bytes, ModBattles.Encode(g, [], db));
        }

        var b = (JsonObject)JsonNode.Parse("""
            {"message": 7, "rubberobo": 2, "opponents": [{"bot": 5, "medal": 3, "level": 20, "rotation": ["head", "charge"], "rotation_loop": 1}]}
            """)!;
        Assert.Null(ModBattles.CheckRom(b, db, 10));
        var r = ModBattles.Encode(game[10], b, db);
        Assert.Equal(7, r[0]);
        Assert.Equal(2, r[1]);
        Assert.Equal(1, r[2]); // one opponent
        Assert.Equal(1, r[3]); // its parts kept
        Assert.Equal([5, 5, 5, 5, 3, 20, 0x14, 0, 0, 0, 1, 0], r[4..16]);
        Assert.Equal(game[10].Bytes[16..], r[16..]); // the places past the count keep the game's bytes

        // the bot by name, a part of another bot, and fixed_parts last
        var c = (JsonObject)JsonNode.Parse($$"""{"fixed_parts": 0, "opponents": [{"bot": "{{db.BotNames.Text(5)}}", "legs": 9}]}""")!;
        Assert.Null(ModBattles.CheckRom(c, db, 10));
        var rc = ModBattles.Encode(game[10], c, db);
        Assert.Equal(0, rc[3]);
        Assert.Equal(5, rc[4]);
        Assert.Equal(9, rc[7]);

        // what only a Meda2 ReCore mod has
        Assert.NotNull(ModBattles.CheckRom([], db, 246));
        Assert.NotNull(ModBattles.CheckRom((JsonObject)JsonNode.Parse("""{"speaker": {"portrait": 3}}""")!, db, 10));
        Assert.NotNull(ModBattles.CheckRom((JsonObject)JsonNode.Parse("""{"opponents": [{"medal": 30}]}""")!, db, 10));
        Assert.NotNull(ModBattles.CheckRom((JsonObject)JsonNode.Parse("""{"opponents": [{"bot": "nobody"}]}""")!, db, 10));

        // the block: the game's without files, the battle's record with one
        var root = Directory.CreateTempSubdirectory("rombattles").FullName;
        try
        {
            Assert.Equal(rom.AsSpan(BattlesInstaller.RecordsAt, BattlesInstaller.RecordsSize).ToArray(), BattlesInstaller.Records(rom, root, db));
            ModBattles.Save(ModBattles.RomDataRoot(root), 10, b);
            var block = BattlesInstaller.Records(rom, root, db);
            Assert.Equal(r, block[(10 * 0x28)..(11 * 0x28)]);
            Assert.Equal(rom.AsSpan(BattlesInstaller.RecordsAt, 10 * 0x28).ToArray(), block[..(10 * 0x28)]);
            ModBattles.Save(ModBattles.RomDataRoot(root), 10, (JsonObject)JsonNode.Parse("""{"opponents": [{"medal": 31}]}""")!);
            Assert.Throws<InvalidDataException>(() => BattlesInstaller.Records(rom, root, db));
        }
        finally
        {
            Directory.Delete(root, true);
        }
    }
}
