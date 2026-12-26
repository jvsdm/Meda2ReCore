using System.Diagnostics;
using System.Text.Json.Nodes;
using Medabots.Data.Database;
using Medabots.Data.Gba;
using Medabots.Data.Mods;

namespace Medabots.Data.Tests;

/// <summary>
/// A Meda2 ReCore mod's bots (bots/&lt;key&gt;.json) as the Studio writes them: from a game bot, only what differs in
/// the file, and the engine's --mod-check takes it (when the ROM and Meda2 ReCore are there; passes without them).
/// </summary>
public class ModBotsTests
{
    private static readonly string Exe = Environment.GetEnvironmentVariable("MEDABOTS_NATIVE_EXE")
        ?? @"D:\claude-brain\Medabots\build\scratch\native_mods\build_native\medabots_ja_fontes.exe";

    private static byte[]? RokushoUs()
    {
        var path = Path.Combine(Environment.GetEnvironmentVariable("MEDABOTS_ROMS") ?? @"D:\claude-brain\Medabots", "Medabots - Rokusho (USA).gba");
        return File.Exists(path) ? File.ReadAllBytes(path) : null;
    }

    [Fact]
    public void Keys_are_file_names_the_engine_takes()
    {
        Assert.True(ModBots.ValidKey("starfinch"));
        Assert.True(ModBots.ValidKey("Big-Bot_2"));
        Assert.False(ModBots.ValidKey("big bot"));
        Assert.False(ModBots.ValidKey(""));
        Assert.False(ModBots.ValidKey(new string('a', 32)));
    }

    [Fact]
    public void A_bot_from_a_game_bot_says_only_what_differs()
    {
        if (RokushoUs() is not { } rom)
        {
            return;
        }

        var db = MedabotDatabase.Extract(rom);
        var bot = ModBots.NewFrom(5, db);
        Assert.Equal(5, ModBots.BaseOf(bot, db));
        Assert.Null(ModBots.Check(bot, db));
        Assert.Equal(db.BotNames.Text(5)[..Math.Min(14, db.BotNames.Text(5).Length)], ModBots.Name(bot, "en-US", 0));
        Assert.Null(bot["parts"]);

        // the base by its English name, case ignored
        var byName = new JsonObject { ["base"] = db.BotNames.Text(7).ToLowerInvariant() };
        Assert.Equal(7, ModBots.BaseOf(byName, db));

        // a stat: written while it differs, out of the file when it is the base's again
        var armor = ModBots.ArmFields.First(f => f.Name == "armor");

        // techniques: the game's 0-59 and the Medarot 3 actions 60-70, each with a name
        var technique = ModBots.ArmFields.First(f => f.Name == "technique");
        Assert.Equal((0, 70), (technique.Lo, technique.Hi));
        Assert.Equal(70 - 60 + 1, ModBots.M3TechniqueNames.Length);
        var baseArmor = db.PartData[5 * 64 + 0 * 16 + armor.Byte];
        ModBots.SetStat(bot, db, 0, armor, baseArmor == 99 ? 98 : 99);
        Assert.Equal(baseArmor == 99 ? 98 : 99, (int)bot["parts"]!["head"]!["stats"]!["armor"]!);
        Assert.Equal(baseArmor == 99 ? 98 : 99, ModBots.Record(bot, db, 0)[armor.Byte]);
        Assert.Equal(db.PartData[5 * 64 + 1], ModBots.Record(bot, db, 0)[1]);   // the rest is the base's
        ModBots.SetStat(bot, db, 0, armor, baseArmor);
        Assert.Null(bot["parts"]);

        // names: pt-BR left empty is taken out
        ModBots.SetName(bot, "pt-BR", 0, "ESTRELA");
        Assert.Equal("ESTRELA", ModBots.Name(bot, "pt-BR", 0));
        ModBots.SetName(bot, "pt-BR", 0, "");
        Assert.Null(bot["names"]!["pt-BR"]);
        ModBots.SetName(bot, "en-US", 1, new string('X', 15));
        Assert.Contains("longer than 14", ModBots.Check(bot, db));
        ModBots.SetName(bot, "en-US", 1, "HEAD");

        // palette as "#RRGGBB" at 5 bits a channel
        var pal = Enumerable.Range(0, 16).Select(i => GbaColor.FromRgb(i * 16, 255 - i * 16, 8)).ToArray();
        ModBots.SetPalette(bot, pal);
        Assert.Equal(pal, ModBots.Palette(bot));
        ModBots.SetPalette(bot, null);
        Assert.Null(bot["palette"]);

        ModBots.SetShops(bot, [3, 1, 3]);
        Assert.Equal([1, 3], ModBots.ShopList(bot));
        ModBots.SetEncounters(bot, [new ModBots.Encounter(2, 1, 10, 8)]);
        Assert.Equal(new ModBots.Encounter(2, 1, 10, 8), ModBots.Encounters(bot).Single());
        ModBots.SetEncounters(bot, [new ModBots.Encounter(2, 1, 0, 8)]);
        Assert.Contains("chance 1-100", ModBots.Check(bot, db));
    }

    [Fact]
    public void The_engine_takes_the_bot_the_Studio_writes()
    {
        if (RokushoUs() is not { } rom || !File.Exists(Exe))
        {
            return;
        }

        var db = MedabotDatabase.Extract(rom);
        var dir = Path.Combine(Path.GetTempPath(), "mbstudio-bots-" + Guid.NewGuid().ToString("N")[..8], "studio_bots");
        try
        {
            Directory.CreateDirectory(dir);
            File.WriteAllText(Path.Combine(dir, "manifest.json"), """{"id": "studio_bots", "name": "Studio bots", "version": "1.0", "api": 1}""");
            var bot = ModBots.NewFrom(12, db);
            ModBots.SetName(bot, "pt-BR", 0, "PINTASSILGO");
            ModBots.SetStat(bot, db, 3, ModBots.LegFields.First(f => f.Name == "propulsion"), 77);
            ModBots.SetPalette(bot, Enumerable.Range(0, 16).Select(i => GbaColor.FromRgb(i * 16, i * 8, 200)).ToArray());
            ModBots.SetShops(bot, [3]);
            ModBots.SetEncounters(bot, [new ModBots.Encounter(0, 1, 5, 8)]);
            ModBots.Save(Path.Combine(dir, "bots", "goldfinch.json"), bot);
            var psi = new ProcessStartInfo(Exe)
            {
                WorkingDirectory = Path.GetDirectoryName(Exe)!, UseShellExecute = false, CreateNoWindow = true,
                RedirectStandardOutput = true, RedirectStandardError = true, ArgumentList = { "--mod-check", dir },
            };
            using var p = Process.Start(psi)!;
            var output = p.StandardOutput.ReadToEnd();
            p.StandardError.ReadToEnd();
            p.WaitForExit();
            Assert.Contains("ok: 1 bot", output);
        }
        finally
        {
            Directory.Delete(Path.GetDirectoryName(dir)!, true);
        }
    }
}
