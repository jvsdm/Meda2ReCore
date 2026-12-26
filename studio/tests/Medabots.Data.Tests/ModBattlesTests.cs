using System.Diagnostics;
using System.Text.Json.Nodes;
using Medabots.Data.Database;
using Medabots.Data.Mods;
using Medabots.Data.Project;

namespace Medabots.Data.Tests;

/// <summary>
/// Robattles: the game's from Rokusho US (246, battle 5 as the ROM has it), a mod's battles/NNN.json made from one and
/// changed, the scripts that start a battle, and Meda2 ReCore's --mod-check takes the Studio's file (when the ROM and
/// Meda2 ReCore are there; passes without them).
/// </summary>
public class ModBattlesTests
{
    private static readonly string Exe = Environment.GetEnvironmentVariable("MEDABOTS_NATIVE_EXE")
        ?? @"D:\claude-brain\Medabots\build\scratch\native_mods\build_native\medabots_ja_fontes.exe";

    private static string? RokushoUs()
    {
        var path = Path.Combine(Environment.GetEnvironmentVariable("MEDABOTS_ROMS") ?? @"D:\claude-brain\Medabots", "Medabots - Rokusho (USA).gba");
        return File.Exists(path) ? path : null;
    }

    [Fact]
    public void The_games_battles_and_a_mods_over_them()
    {
        if (RokushoUs() is not { } romFile)
        {
            return;
        }

        var rom = File.ReadAllBytes(romFile);
        var game = ModBattles.ReadGame(rom);
        Assert.Equal(246, game.Count);
        var b5 = game[5];
        Assert.Equal(3, b5.Count);
        Assert.Equal([0x32, 0x32, 0x32, 0x32], b5.Opponents[0].Parts);
        Assert.Equal(0x0D, b5.Opponents[0].Medal);
        Assert.Equal(0x14, b5.Opponents[0].Level);
        var lines = ModBattles.ReadLines(rom);
        Assert.Equal(96, lines.Count);
        Assert.Equal((1, 0), (lines[0].Side, lines[0].Portrait)); // Ikki's own line, on the player's side
        Assert.Equal((0, 4), (lines[4].Side, lines[4].Portrait));
        Assert.Equal("This time you're going down!", lines[4].Text);
        var medals = ModBattles.MedalNames(rom);
        Assert.Equal(30, medals.Count);
        Assert.False(string.IsNullOrWhiteSpace(medals.Text(0)));

        var root = Path.Combine(Path.GetTempPath(), "mbs_battles_" + Guid.NewGuid().ToString("N"));
        try
        {
            var project = StudioProject.CreateMod(root, "fights", "Fights", "test", romFile);
            var db = MedabotDatabase.Extract(rom);
            var battle = new JsonObject();
            var opps = ModBattles.Opponents(battle, b5);
            Assert.Equal(3, opps.Count);
            Assert.Equal(0x32, (int)opps[0]!["bot"]!);
            opps.RemoveAt(2);
            opps[1]!["bot"] = 7;
            opps[1]!["head"] = 12;
            opps[1]!["level"] = 42;
            battle["message"] = 9;
            ModBattles.Save(root, 5, battle);
            Assert.Equal([5], ModBattles.Ids(root));
            Assert.Null(ModBattles.Check(battle, db, new HashSet<string>()));
            var eff = ModBattles.Effective(b5, ModBattles.Load(root, 5));
            Assert.Equal(2, eff.Count);
            Assert.Equal([12, 7, 7, 7], eff[1].Parts);
            Assert.Equal(42, eff[1].Level);

            // the AI rotation: the game's 8 actions, then the mod's (trailing "random" left out)
            var (gameRot, gameLoop, gameMine) = ModBattles.RotationOf(b5, battle, 1);
            Assert.False(gameMine);
            Assert.Equal(b5.Opponents[1].Rotation, gameRot);
            Assert.Equal(b5.Opponents[1].RotationLoop, gameLoop);
            Assert.Equal([1, 2, 3, 1, 2, 3, 1, 0], game[0].Opponents[0].Rotation);
            Assert.Equal(5, game[0].Opponents[0].RotationLoop);
            ModBattles.SetRotation(opps[1]!.AsObject(), [1, 1, 4, 5, 0, 0, 0, 0], 2);
            Assert.Equal("[\"head\",\"head\",\"charge\",\"medaforce1\"]", opps[1]!["rotation"]!.ToJsonString());
            Assert.Equal(2, (int)opps[1]!["rotation_loop"]!);
            var (rot, loop, mine) = ModBattles.RotationOf(b5, battle, 1);
            Assert.True(mine);
            Assert.Equal([1, 1, 4, 5, 0, 0, 0, 0], rot);
            Assert.Equal(2, loop);
            Assert.Null(ModBattles.Check(battle, db, new HashSet<string>()));
            opps[1]!["rotation"]!.AsArray().Add("jump");
            Assert.NotNull(ModBattles.Check(battle, db, new HashSet<string>()));
            ModBattles.SetRotation(opps[1]!.AsObject(), [1, 1, 4, 5, 0, 0, 0, 0], 2);

            // a mod's new Medal (030-593) on an opponent: only one the mod has
            opps[1]!["medal"] = 300;
            Assert.Contains("the mod has no medals/300.json", ModBattles.Check(battle, db, new HashSet<string>()));
            Assert.Null(ModBattles.Check(battle, db, new HashSet<string>(), 0, new HashSet<int> { 300 }));
            opps[1]!["medal"] = 594;
            Assert.Contains("0-593", ModBattles.Check(battle, db, new HashSet<string>(), 0, new HashSet<int> { 300 }));
            opps[1]!["medal"] = 3;

            // a new battle (246-255): made from the blank record, needs its opponents and their bots
            Assert.True(ModBattles.IsNew(250) && !ModBattles.IsNew(245));
            var fresh = new JsonObject();
            var freshOpps = ModBattles.Opponents(fresh, ModBattles.Blank(250));
            Assert.Single(freshOpps);
            Assert.Null(ModBattles.Check(fresh, db, new HashSet<string>(), 250));
            Assert.NotNull(ModBattles.Check(new JsonObject { ["message"] = 4 }, db, new HashSet<string>(), 250));
            Assert.Null(ModBattles.Check(new JsonObject { ["message"] = 4 }, db, new HashSet<string>(), 5));
            freshOpps[0]!.AsObject().Remove("bot");
            Assert.NotNull(ModBattles.Check(fresh, db, new HashSet<string>(), 250));

            // past 255: names of 3 to 5 digits (no leading zero past 3), the next free number from 246
            ModBattles.Save(root, 1200, fresh);
            File.WriteAllText(Path.Combine(ModBattles.Dir(root), "0300.json"), "{}");
            Assert.Contains(1200, ModBattles.Ids(root));
            Assert.DoesNotContain(300, ModBattles.Ids(root));
            Assert.Equal(Path.Combine(ModBattles.Dir(root), "1200.json"), ModBattles.FileOf(root, 1200));
            Assert.Equal(246, ModBattles.NextFree(root));
            File.Delete(Path.Combine(ModBattles.Dir(root), "0300.json"));
            ModBattles.Remove(root, 1200);
            // a mod's script: robattle 300 is a byte longer (Meda2 ReCore's 0x89 with a 2-byte battle)
            Assert.Equal(ModEvents.Assemble("robattle 5, 1, 0\n", 205).Length + 1, ModEvents.Assemble("robattle 300, 1, 0\n", 205).Length);
            Assert.Throws<FormatException>(() => ModEvents.Assemble("robattle 70000, 1, 0\n", 205));

            // the speaker: its keys in lang/*/messages.txt, a name of 17 at most, a portrait with a line
            var sp = new JsonObject { ["portrait"] = 180, ["face"] = 2, ["before"] = ModBattles.SpeakerKey(250, "before"), ["name"] = ModBattles.SpeakerKey(250, "name") };
            fresh["speaker"] = sp;
            freshOpps[0]!["bot"] = 7;
            Assert.Null(ModBattles.Check(fresh, db, new HashSet<string>(), 250));
            Assert.NotNull(ModBattles.CheckSpeakerLines(fresh, root)); // no messages.txt yet
            var en = ModMessageFile.Load(ModMessageFile.FileOf(root, "en-US"));
            en.Set("battle250_before", "We meet at last!");
            en.Set("battle250_name", "Rival Ace");
            en.Save();
            Assert.Null(ModBattles.CheckSpeakerLines(fresh, root));
            en.Set("battle250_name", "Abcdefghijklmnopqr");
            en.Save();
            Assert.Contains("1 to 17", ModBattles.CheckSpeakerLines(fresh, root));
            sp.Remove("portrait");
            Assert.Contains("needs a portrait", ModBattles.Check(fresh, db, new HashSet<string>(), 250));
            sp["portrait"] = 255;
            Assert.NotNull(ModBattles.Check(fresh, db, new HashSet<string>(), 250));

            opps[0]!["bot"] = "nobody";
            Assert.NotNull(ModBattles.Check(battle, db, new HashSet<string>()));
            opps[0]!["bot"] = 0x32;

            // who starts it: some script of the game says "robattle 5, ..."
            var story = project.Story;
            var starts = ModBattles.AllScripts(story.ScriptSource, story.Scripts.Scripts.Count);
            Assert.NotEmpty(starts);
            Assert.All(starts.Keys, k => Assert.InRange(k, 0, 255));

            if (File.Exists(Exe))
            {
                ModBattles.Save(root, 5, battle);
                var psi = new ProcessStartInfo(Exe)
                {
                    WorkingDirectory = Path.GetDirectoryName(Exe)!, UseShellExecute = false, CreateNoWindow = true, RedirectStandardOutput = true,
                    ArgumentList = { "--mod-check", root },
                };
                using var p = Process.Start(psi)!;
                var said = p.StandardOutput.ReadToEnd();
                p.WaitForExit();
                Assert.True(said.Contains("battles: 1"), said);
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
