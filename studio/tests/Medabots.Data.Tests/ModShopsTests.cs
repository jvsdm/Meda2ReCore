using System.Diagnostics;
using System.Text.Json.Nodes;
using Medabots.Data.Database;
using Medabots.Data.Mods;
using Medabots.Data.Project;

namespace Medabots.Data.Tests;

/// <summary>
/// Shops: the game's 15 stocks from Rokusho US, a mod's shops/NN.json (rows, prices, the game's rows kept, a new shop,
/// its keeper), the scripts that open a shop, and Meda2 ReCore's --mod-check takes the Studio's files (when the ROM and
/// Meda2 ReCore are there; passes without them).
/// </summary>
public class ModShopsTests
{
    private static readonly string Exe = Environment.GetEnvironmentVariable("MEDABOTS_NATIVE_EXE")
        ?? @"D:\claude-brain\Medabots\build\scratch\native_mods\build_native\medabots_ja_fontes.exe";

    private static string? RokushoUs()
    {
        var path = Path.Combine(Environment.GetEnvironmentVariable("MEDABOTS_ROMS") ?? @"D:\claude-brain\Medabots", "Medabots - Rokusho (USA).gba");
        return File.Exists(path) ? path : null;
    }

    [Fact]
    public void The_games_shops_and_a_mods_files()
    {
        Assert.Equal("$12.34", ModShops.Money(1234));
        Assert.Equal("$49.00", ModShops.Money(4900));
        Assert.Equal(3, ModShops.IdOf("03.json"));
        Assert.Equal(120, ModShops.IdOf("120.json"));
        Assert.Equal(-1, ModShops.IdOf("3.json"));
        Assert.Equal(-1, ModShops.IdOf("003.json"));
        Assert.Equal(-1, ModShops.IdOf("256.json"));
        if (RokushoUs() is not { } romFile)
        {
            return;
        }

        var rom = File.ReadAllBytes(romFile);
        var game = ModShops.ReadGame(rom);
        Assert.Equal(15, game.Count);
        Assert.Equal([0x13, 0], game[0].Stock);    // shop 0: two bots (the Native test sees the same)
        Assert.Equal(4, game[2].Stock.Length);     // stocks 2, 7 and 10 are full (10 with 0x20, sold only as legs)
        Assert.Equal(4, game[7].Stock.Length);

        var root = Path.Combine(Path.GetTempPath(), "mbs_shops_" + Guid.NewGuid().ToString("N"));
        try
        {
            var project = StudioProject.CreateMod(root, "shops", "Shops", "test", romFile);
            var db = MedabotDatabase.Extract(rom);
            var none = new HashSet<string>();

            // shop 0: the file's rows alone, one at its own price
            var s0 = new JsonObject();
            var stock = ModShops.Stock(s0);
            Assert.NotNull(ModShops.Check(s0, db, none, 0)); // empty: 1 row at least
            stock.Add(1);
            stock.Add(new JsonObject { ["bot"] = 2, ["price"] = 1234 });
            stock.Add(db.BotNames.Text(3));
            Assert.Null(ModShops.Check(s0, db, none, 0));
            ModShops.Save(root, 0, s0);
            Assert.True(File.Exists(Path.Combine(ModShops.Dir(root), "00.json")));
            var eff = ModShops.Effective(game[0], ModShops.Load(root, 0), db, ["star"]);
            Assert.Equal([1, 2, 3], eff.Select(r => r.Bot));
            Assert.Equal(1234, eff[1].Price);

            // the game's rows kept: they come first, then the file's, then the mod's bots with "shop": [1]
            var s1 = new JsonObject { ["game_stock"] = true, ["stock"] = new JsonArray(7) };
            Assert.Null(ModShops.Check(s1, db, none, 1));
            ModShops.Save(root, 1, s1);
            var eff1 = ModShops.Effective(game[1], s1, db, ["star"]);
            Assert.Equal(game[1].Stock.Length + 2, eff1.Count);
            Assert.Equal(7, eff1[game[1].Stock.Length].Bot);
            Assert.Equal("star", eff1[^1].ModKey);
            Assert.True(ModShops.KeepsGame(s1));
            s1["stock"] = new JsonArray();
            Assert.Null(ModShops.Check(s1, db, none, 1)); // keeping the game's, no rows of its own is fine

            // a new shop: 15 on, no game_stock, keeper 0-14
            Assert.Equal(15, ModShops.NextFree(root));
            var s20 = new JsonObject { ["stock"] = new JsonArray("star", 9), ["keeper"] = 3 };
            Assert.NotNull(ModShops.Check(s20, db, none, 20));                         // star is not a bot of this mod
            Assert.Null(ModShops.Check(s20, db, new HashSet<string> { "star" }, 20));
            Assert.Equal(3, ModShops.Keeper(s20, 20));
            Assert.Equal(0, ModShops.Keeper(null, 20));
            Assert.Equal(5, ModShops.Keeper(null, 5));
            s20["keeper"] = 15;
            Assert.NotNull(ModShops.Check(s20, db, new HashSet<string> { "star" }, 20));
            s20["keeper"] = 3;
            s20["game_stock"] = true;
            Assert.NotNull(ModShops.Check(s20, db, new HashSet<string> { "star" }, 20));
            s20.Remove("game_stock");
            stock[1]!["price"] = 0;
            Assert.NotNull(ModShops.Check(s0, db, none, 0));
            stock[1]!["price"] = 1234;
            stock.Add("nobody");
            Assert.NotNull(ModShops.Check(s0, db, none, 0));
            stock.RemoveAt(3);

            // who opens it: some script of the game says "open_shop N"
            var story = project.Story;
            var opens = ModShops.AllScripts(story.ScriptSource, story.Scripts.Scripts.Count);
            Assert.NotEmpty(opens);
            Assert.All(opens.Keys, k => Assert.InRange(k, 0, ModShops.GameShops - 1));

            if (File.Exists(Exe))
            {
                ModShops.Save(root, 0, s0);
                var psi = new ProcessStartInfo(Exe)
                {
                    WorkingDirectory = Path.GetDirectoryName(Exe)!, UseShellExecute = false, CreateNoWindow = true, RedirectStandardOutput = true,
                    ArgumentList = { "--mod-check", root },
                };
                using var p = Process.Start(psi)!;
                var said = p.StandardOutput.ReadToEnd();
                p.WaitForExit();
                Assert.True(said.Contains("shops: 2"), said);
            }
        }
        finally
        {
            if (Directory.Exists(root))
            {
                Directory.Delete(root, true);
            }
        }
    }
}
