using Medabots.Data.Graphics;
using Medabots.Data.Mods;

namespace Medabots.Data.Tests;

/// <summary>A mod's anim/seq moves: saved, read back by key, a broken file reported, deleted.</summary>
public class ModMovesTests
{
    [Fact]
    public void PartAnim()
    {
        var bot = new System.Text.Json.Nodes.JsonObject { ["base"] = 1 };
        ModBots.SetAnim(bot, 1, "shoryuken");
        Assert.Equal("shoryuken", (string?)ModBots.Anim(bot, 1));
        Assert.Equal(133, ModBots.MoveIndex(ModBots.Anim(bot, 1), ["other", "Shoryuken"], 7));
        Assert.Equal(7, ModBots.MoveIndex(ModBots.Anim(bot, 0), ["shoryuken"], 7)); // none: its skill's
        Assert.Equal(7, ModBots.MoveIndex("gone", ["shoryuken"], 7));
        ModBots.SetAnim(bot, 1, 2);
        Assert.Equal(2, ModBots.MoveIndex(ModBots.Anim(bot, 1), [], 7));
        ModBots.SetAnim(bot, 1, null);
        Assert.Null(bot["parts"]);
    }

    [Fact]
    public void SaveLoadDelete()
    {
        var root = Directory.CreateTempSubdirectory("mb_moves_").FullName;
        try
        {
            var s = MoveScript.FromText("UPPER", "actor_pose 0, 3, 4, 5, 3, 5, 4\nactor_move 6, 0, 12\nwait_frames 12\nactor_home\nend");
            ModMoves.Save(root, "upper", s);
            File.WriteAllText(ModMoves.FileOf(root, "Broken"), """{"ops": [["fly", 1], ["end"]]}""");
            var moves = ModMoves.Load(root);
            Assert.Equal(["broken", "upper"], moves.Select(m => m.Key));
            Assert.Equal("anim/seq/Broken.json: ops[0]: \"fly\" is not a command", moves[0].Error);
            Assert.Equal(s.Commands, moves[1].Script!.Commands);
            Assert.Equal("UPPER", moves[1].Script!.Name);
            Assert.Throws<FormatException>(() => ModMoves.Save(root, "bad", MoveScript.FromJson("""{"ops": [["end"]]}""") is var b && b.Commands.Count == 1 ? new MoveScript() : b));
            ModMoves.Delete(root, "upper");
            Assert.Single(ModMoves.Load(root));
            Assert.True(ModMoves.ValidKey("shoryu-ken_2"));
            Assert.False(ModMoves.ValidKey("sho ryu"));
        }
        finally
        {
            Directory.Delete(root, true);
        }
    }
}
