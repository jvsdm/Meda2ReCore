using System.Diagnostics;
using System.Text.Json.Nodes;
using Medabots.Data.Mods;
using Medabots.Data.Project;

namespace Medabots.Data.Tests;

/// <summary>
/// Medals: the game's 30 from Rokusho US (Kuwagata and Snake as the ROM has them), a mod's medals/NNN.json written with
/// only what differs, the checks Meda2 ReCore makes, and its --mod-check takes the file (when the ROM and Meda2
/// ReCore are there; passes without them).
/// </summary>
public class ModMedalsTests
{
    private static readonly string Exe = Environment.GetEnvironmentVariable("MEDABOTS_NATIVE_EXE")
        ?? @"D:\claude-brain\Medabots\build\scratch\native_mods\build_native\medabots_ja_fontes.exe";

    private static string? RokushoUs()
    {
        var path = Path.Combine(Environment.GetEnvironmentVariable("MEDABOTS_ROMS") ?? @"D:\claude-brain\Medabots", "Medabots - Rokusho (USA).gba");
        return File.Exists(path) ? path : null;
    }

    [Fact]
    public void The_games_medals_and_a_mods_over_them()
    {
        Assert.Contains("0-26", ModMedals.Check(new JsonObject { ["attribute"] = 27 }));
        Assert.Contains("needs \"en-US\"", ModMedals.Check(new JsonObject { ["names"] = new JsonObject { ["pt-BR"] = "Cobra" } }));
        Assert.Contains("1 to 9", ModMedals.Check(new JsonObject { ["names"] = new JsonObject { ["en-US"] = "Rattlesnake" } }));
        Assert.Contains("4 levels", ModMedals.Check(new JsonObject { ["forms"] = new JsonArray(0, 1, 2, 3) }));
        Assert.Null(ModMedals.Check(new JsonObject { ["forms"] = new JsonArray(5, null, null, null), ["medaforce"] = new JsonArray(50, 51, 0) }));
        // forms the game would skip (Meda2 ReCore refuses them too): out of order, a repeat, a level after a null
        Assert.Contains("each above the one before", ModMedals.Check(new JsonObject { ["forms"] = new JsonArray(60, 30, null, null) }));
        Assert.Contains("each above the one before", ModMedals.Check(new JsonObject { ["forms"] = new JsonArray(30, 30, null, null) }));
        Assert.Contains("each above the one before", ModMedals.Check(new JsonObject { ["forms"] = new JsonArray(30, null, 60, null) }));
        Assert.Null(ModMedals.Check(new JsonObject { ["forms"] = new JsonArray(10, 30, 60, 100) }));
        Assert.Contains("\"atribute\" is not a Medal key", ModMedals.Check(new JsonObject { ["atribute"] = 5 }));
        Assert.Contains("0-26", ModMedals.Check(JsonNode.Parse("{\"attribute\": 3.7}")!.AsObject()));

        if (RokushoUs() is not { } romFile)
        {
            return;
        }

        var rom = File.ReadAllBytes(romFile);
        var game = ModMedals.ReadGame(rom);
        Assert.Equal(30, game.Count);
        Assert.Equal([10, 30, 60, 100], game[0].Forms);
        Assert.Equal([0, 1, 35], game[0].Medaforce);
        var snake = game[6];
        Assert.Equal((6, 4, 7), (snake.Attribute, snake.Aim, snake.Compatibility));
        Assert.Equal([30, 60, 0, 0], snake.Forms);
        Assert.Equal([8, 8, 0, 0, 4, 6, 4, 0], snake.Skills);
        Assert.Equal(27, ModMedals.AttributeNames(rom).Length);
        Assert.All(ModMedals.MedaforceNames(rom), n => Assert.False(string.IsNullOrWhiteSpace(n)));

        var root = Path.Combine(Path.GetTempPath(), "mbs_medals_" + Guid.NewGuid().ToString("N"));
        try
        {
            StudioProject.CreateMod(root, "medals", "Medals", "test", romFile);
            var mine = snake with { Attribute = 20, Medaforce = [50, 51, 0], Forms = [5, 0, 0, 0] };
            ModMedals.Save(root, snake, mine, new Dictionary<string, string> { ["en-US"] = "Viper", ["pt-BR"] = "Víbora", ["es"] = "" });
            var j = ModMedals.Load(root, 6);
            Assert.Equal(["names", "attribute", "forms", "medaforce"], j.Select(kv => kv.Key));   // only what differs
            Assert.Null(j["forms"]![1]);
            Assert.Null(j["names"]!["es"]);
            Assert.Null(ModMedals.Check(j));
            var eff = ModMedals.Effective(snake, j);
            Assert.Equal(("Viper", 20, 4), (eff.Name, eff.Attribute, eff.Aim));
            Assert.Equal([5, 0, 0, 0], eff.Forms);
            Assert.Equal([6], ModMedals.Ids(root));

            if (File.Exists(Exe))
            {
                var psi = new ProcessStartInfo(Exe)
                {
                    WorkingDirectory = Path.GetDirectoryName(Exe)!, UseShellExecute = false, CreateNoWindow = true, RedirectStandardOutput = true,
                    ArgumentList = { "--mod-check", root },
                };
                using var p = Process.Start(psi)!;
                var said = p.StandardOutput.ReadToEnd();
                p.WaitForExit();
                Assert.True(said.Contains("medals: 1"), said);
            }

            // like the game's and without names: the file goes
            ModMedals.Save(root, snake, snake, new Dictionary<string, string>());
            Assert.Empty(ModMedals.Ids(root));
        }
        finally
        {
            if (Directory.Exists(root))
            {
                Directory.Delete(root, true);
            }
        }
    }

    [Fact]
    public void Evolve_rules()
    {
        static JsonObject E(string rules) => JsonNode.Parse($"{{\"evolve\": {rules}}}")!.AsObject();

        // Meda2 ReCore's words (port_mod_medals.c read_evolve)
        Assert.Null(ModMedals.Check(E("[{\"to\": 31, \"level\": 30, \"skill\": 2, \"min\": 40}, {\"to\": 7, \"level\": 30}]"), id: 6));
        Assert.Equal("\"evolve\" is a list of 1 to 4 rules", ModMedals.Check(E("[]"), id: 6));
        Assert.Equal("\"evolve\" is a list of 1 to 4 rules", ModMedals.Check(E("[{\"to\":1,\"level\":1},{\"to\":2,\"level\":1},{\"to\":3,\"level\":1},{\"to\":4,\"level\":1},{\"to\":5,\"level\":1}]"), id: 6));
        Assert.Equal("evolve 1 is not {\"to\": ..., \"level\": ...}", ModMedals.Check(E("[7]"), id: 6));
        Assert.Equal("evolve 1: \"to\" is another Medal, 000-593", ModMedals.Check(E("[{\"to\": 6, \"level\": 5}]"), id: 6));
        Assert.Equal("evolve 1: \"to\" is another Medal, 000-593", ModMedals.Check(E("[{\"to\": 594, \"level\": 5}]"), id: 6));
        Assert.Equal("evolve 1: \"level\" is 1-100", ModMedals.Check(E("[{\"to\": 7, \"level\": 0}]"), id: 6));
        Assert.Equal("evolve 1: \"level\" is 1-100", ModMedals.Check(E("[{\"to\": 7}]"), id: 6));
        Assert.Equal("evolve 1: \"skill\" is a skill type, 0-7", ModMedals.Check(E("[{\"to\": 7, \"level\": 5, \"skill\": 8, \"min\": 1}]"), id: 6));
        Assert.Equal("evolve 2: \"skill\" and \"min\" (0-100) go together",
            ModMedals.Check(E("[{\"to\": 7, \"level\": 5}, {\"to\": 8, \"level\": 5, \"skill\": 2}]"), id: 6));
        Assert.Equal("evolve 1: \"lvl\" is not a rule key (to, level, skill, min)", ModMedals.Check(E("[{\"to\": 7, \"lvl\": 5}]"), id: 6));
        Assert.Equal("evolve 1: \"level\" is 1-100", ModMedals.Check(E("[{\"to\": 7, \"level\": 2.5}]"), id: 6));
        Assert.Null(ModMedals.CheckNew(JsonNode.Parse("{\"names\": {\"en-US\": \"X\"}, \"like\": 1, \"evolve\": [{\"to\": 1, \"level\": 9}]}")!.AsObject(), id: 30));

        // a rule to a new Medal the mod doesn't have
        Assert.Equal("evolve 2 goes to Medal 040, which the mod does not have (give medals/040.json)",
            ModMedals.CheckTargets(E("[{\"to\": 7, \"level\": 5}, {\"to\": 40, \"level\": 5}]"), new HashSet<int> { 31 }));
        Assert.Null(ModMedals.CheckTargets(E("[{\"to\": 31, \"level\": 5}]"), new HashSet<int> { 31 }));

        // read back, and written without touching the rest of the file; the other saves keep it
        Assert.Equal([new EvolveRule(31, 30, 2, 40), new EvolveRule(7, 30)],
            ModMedals.Evolve(E("[{\"to\": 31, \"level\": 30, \"skill\": 2, \"min\": 40}, {\"to\": 7, \"level\": 30}]")));
        var root = Path.Combine(Path.GetTempPath(), "mbs_evolve_" + Guid.NewGuid().ToString("N"));
        try
        {
            Directory.CreateDirectory(root);
            ModMedals.SaveEvolve(root, 6, [new EvolveRule(31, 30, 2, 40)]);
            var j = ModMedals.Load(root, 6);
            Assert.Equal(["evolve"], j.Select(kv => kv.Key));
            Assert.Equal("[{\"to\":31,\"level\":30,\"skill\":2,\"min\":40}]", j["evolve"]!.ToJsonString());
            var snake = ModMedals.Blank(6);
            ModMedals.Save(root, snake, snake with { Attribute = 3 }, new Dictionary<string, string>());
            Assert.Equal(["attribute", "evolve"], ModMedals.Load(root, 6).Select(kv => kv.Key));
            ModMedals.Save(root, snake, snake, new Dictionary<string, string>());   // like the game's, but it evolves: kept
            Assert.Equal(["evolve"], ModMedals.Load(root, 6).Select(kv => kv.Key));
            ModMedals.SaveEvolve(root, 6, []);   // nothing left: the file goes
            Assert.Empty(ModMedals.Ids(root));

            ModMedals.SaveNew(root, 30, null, ModMedals.Blank(30), new Dictionary<string, string> { ["en-US"] = "NEW" }, []);
            ModMedals.SaveEvolve(root, 30, [new EvolveRule(1, 50)]);
            ModMedals.SaveNew(root, 30, null, ModMedals.Blank(30) with { Aim = 2 }, new Dictionary<string, string> { ["en-US"] = "NEW" }, []);
            Assert.Equal([new EvolveRule(1, 50)], ModMedals.Evolve(ModMedals.Load(root, 30)));
            ModMedals.SaveEvolve(root, 30, []);
            Assert.Null(ModMedals.Load(root, 30)["evolve"]);
            Assert.Equal([30], ModMedals.NewIds(root));
        }
        finally
        {
            if (Directory.Exists(root))
            {
                Directory.Delete(root, true);
            }
        }
    }

    [Fact]
    public void A_new_medal()
    {
        Assert.Contains("\"like\" is for a new Medal", ModMedals.Check(new JsonObject { ["like"] = 3 }));
        Assert.Equal("a new Medal needs \"names\"", ModMedals.CheckNew(new JsonObject { ["like"] = 3 }));
        Assert.Contains("is a game Medal, 0-29", ModMedals.CheckNew(new JsonObject { ["like"] = 30, ["names"] = new JsonObject { ["en-US"] = "X" } }));
        Assert.Contains("or all of attribute", ModMedals.CheckNew(new JsonObject { ["names"] = new JsonObject { ["en-US"] = "X" }, ["aim"] = 1 }));
        Assert.Null(ModMedals.CheckNew(new JsonObject { ["like"] = 3, ["names"] = new JsonObject { ["en-US"] = "X" } }));
        if (RokushoUs() is not { } romFile)
        {
            return;
        }

        var rom = File.ReadAllBytes(romFile);
        var game = ModMedals.ReadGame(rom);
        var root = Path.Combine(Path.GetTempPath(), "mbs_newmedal_" + Guid.NewGuid().ToString("N"));
        try
        {
            StudioProject.CreateMod(root, "medals", "Medals", "test", romFile);
            Assert.Equal(30, ModMedals.NextNewId(root));

            // from a game Medal: only what differs; a stage past the like's pictures needs its own
            var snake = game[6] with { Id = 30, Forms = [30, 60, 70, 0], Attribute = 20 };
            ModMedals.SaveNew(root, 30, 6, snake, new Dictionary<string, string> { ["en-US"] = "VIPER" }, game);
            var j = ModMedals.Load(root, 30);
            Assert.Equal(["names", "like", "attribute", "forms"], j.Select(kv => kv.Key));
            Assert.Null(ModMedals.CheckNew(j));
            var (like, back) = ModMedals.LoadNew(root, 30, game);
            Assert.Equal((6, "VIPER", 20, 7), (like, back.Name, back.Attribute, back.Compatibility));
            Assert.Equal("medals/030: form 3 (level 70) has no picture: the game has none, give medals/030_3.png",
                ModMedalPictures.MissingNew(root, rom, 30, like, back.Forms));
            File.WriteAllBytes(ModMedalPictures.FormFile(root, 30, 3), Formats.IndexedPng.Write(ModMedalPictures.GameForm(rom, 6, 1)!));
            Assert.Null(ModMedalPictures.MissingNew(root, rom, 30, like, back.Forms));

            // from none: every field, and its stage 1 picture and icon
            var own = ModMedals.Blank(31) with { Forms = [20, 0, 0, 0], Medaforce = [1, 2, 3] };
            ModMedals.SaveNew(root, 31, null, own, new Dictionary<string, string> { ["en-US"] = "OWN", ["pt-BR"] = "PRÓPRIA" }, game);
            j = ModMedals.Load(root, 31);
            Assert.Equal(["names", "attribute", "aim", "compatibility", "forms", "skills", "medaforce"], j.Select(kv => kv.Key));
            Assert.Null(j["forms"]![1]);
            Assert.Null(ModMedals.CheckNew(j));
            Assert.Contains("needs medals/031_0.png and medals/031_icon.png", ModMedalPictures.MissingNew(root, rom, 31, null, own.Forms));
            File.WriteAllBytes(ModMedalPictures.FormFile(root, 31, 0), Formats.IndexedPng.Write(ModMedalPictures.GameForm(rom, 1, 0)!));
            File.WriteAllBytes(ModMedalPictures.IconFile(root, 31), Formats.IndexedPng.Write(ModMedalPictures.GameIcon(rom, 1)));
            Assert.Contains("form 1 (level 20)", ModMedalPictures.MissingNew(root, rom, 31, null, own.Forms));
            File.WriteAllBytes(ModMedalPictures.FormFile(root, 31, 1), Formats.IndexedPng.Write(ModMedalPictures.GameForm(rom, 1, 1)!));
            Assert.Null(ModMedalPictures.MissingNew(root, rom, 31, null, own.Forms));
            Assert.Equal([30, 31], ModMedals.NewIds(root));
            Assert.Equal(32, ModMedals.NextNewId(root));
            Assert.Empty(ModMedals.Ids(root));

            if (File.Exists(Exe))
            {
                var psi = new ProcessStartInfo(Exe)
                {
                    WorkingDirectory = Path.GetDirectoryName(Exe)!, UseShellExecute = false, CreateNoWindow = true, RedirectStandardOutput = true,
                    ArgumentList = { "--mod-check", root },
                };
                using var p = Process.Start(psi)!;
                var said = p.StandardOutput.ReadToEnd();
                p.WaitForExit();
                Assert.True(said.Contains("ok") && !said.Contains("error"), said);
            }

            ModMedals.DeleteNew(root, 31);
            Assert.Equal([30], ModMedals.NewIds(root));
            Assert.DoesNotContain(31, ModMedalPictures.NewIds(root));
        }
        finally
        {
            if (Directory.Exists(root))
            {
                Directory.Delete(root, true);
            }
        }
    }

    [Fact]
    public void The_medals_pictures()
    {
        Assert.Equal(2, ModMedalPictures.Name("006_2.png", out var id));
        Assert.Equal(6, id);
        Assert.Equal(-1, ModMedalPictures.Name("006_icon.png", out _));
        Assert.Equal(-2, ModMedalPictures.Name("06_1.png", out _));
        Assert.Equal(-2, ModMedalPictures.Name("006_5.png", out _));
        if (RokushoUs() is not { } romFile)
        {
            return;
        }

        var rom = File.ReadAllBytes(romFile);
        int FormsOf(int m) => Enumerable.Range(0, 5).Count(f => ModMedalPictures.GameHasForm(rom, m, f));
        Assert.Equal(5, FormsOf(1));  // Kabuto
        Assert.Equal(3, FormsOf(6));  // Snake
        Assert.Equal(2, FormsOf(14)); // Penguin
        var form = ModMedalPictures.GameForm(rom, 6, 1)!;
        Assert.Equal((64, 64), (form.Width, form.Height));
        Assert.Contains(form.Pixels, p => p != 0);
        Assert.Null(ModMedalPictures.GameForm(rom, 14, 2));

        // the game's own pictures, exported, are taken back; an icon in colours of its own too (drawn in them)
        Assert.Null(ModMedalPictures.Check(Formats.IndexedPng.Write(form), false, rom));
        var icon = ModMedalPictures.GameIcon(rom, 6);
        Assert.Null(ModMedalPictures.Check(Formats.IndexedPng.Write(icon), true, rom));
        var pink = icon with { Palette = [.. icon.Palette.Select((c, i) => i == 0 ? c : Gba.GbaColor.FromRgb(248, 0, 248))] };
        Assert.Null(ModMedalPictures.Check(Formats.IndexedPng.Write(pink), true, rom)); // its own colours: taken
        Assert.True(ModMedalPictures.OwnColours(Formats.IndexedPng.Write(pink), rom));
        Assert.False(ModMedalPictures.OwnColours(Formats.IndexedPng.Write(icon), rom));
        Assert.Contains("must be 16x16", ModMedalPictures.Check(Formats.IndexedPng.Write(form), true, rom));

        var root = Directory.CreateTempSubdirectory("medal_pics_").FullName;
        try
        {
            Assert.Equal("medals/014: form 2 (level 60) has no picture: the game has none, give medals/014_2.png",
                ModMedalPictures.MissingForm(root, rom, 14, [30, 60, 0, 0]));
            Directory.CreateDirectory(ModMedals.Dir(root));
            File.WriteAllBytes(ModMedalPictures.FormFile(root, 14, 2), Formats.IndexedPng.Write(form));
            Assert.Null(ModMedalPictures.MissingForm(root, rom, 14, [30, 60, 0, 0]));
            Assert.Equal([14], ModMedalPictures.Ids(root));
        }
        finally
        {
            Directory.Delete(root, true);
        }
    }
}
