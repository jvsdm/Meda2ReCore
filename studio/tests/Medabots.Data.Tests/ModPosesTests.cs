using Medabots.Data.Graphics;
using Medabots.Data.Mods;

namespace Medabots.Data.Tests;

/// <summary>A mod's anim/poses: read, checked in Meda2 ReCore's words, written back, named by a move and played.</summary>
public class ModPosesTests
{
    private const string Uppercut = """
        {"ends": [6, 4, 10], "angles": {"core/17": [4000, -20000, -20000]}, "offsets": {"core/01": [[4, 0], [-2, 3], [0, 0]]}}
        """;

    private static byte[]? RokushoUs()
    {
        var path = Path.Combine(Environment.GetEnvironmentVariable("MEDABOTS_ROMS") ?? @"D:\claude-brain\Medabots", "Medabots - Rokusho (USA).gba");
        return File.Exists(path) ? File.ReadAllBytes(path) : null;
    }

    [Theory]
    [InlineData("""{"angles": {}}""", "\"ends\" must be a list of 1-64 keyframes (frames each, 1-255)")]
    [InlineData("""{"ends": [4, 0]}""", "\"ends\" must be a list of 1-64 keyframes (frames each, 1-255)")]
    [InlineData("""{"ends": [4], "angles": {"core/64": [1]}}""", "angles.core/64: not a mold (core/01-core/63)")]
    [InlineData("""{"ends": [4, 4], "angles": {"core/17": [1]}}""", "angles.core/17 needs 2 values, one per keyframe")]
    [InlineData("""{"ends": [4], "angles": {"core/17": [40000]}}""", "angles.core/17[0] out of range -32768 to 32767")]
    [InlineData("""{"ends": [4], "offsets": {"core/17": [[0, 200]]}}""", "offsets.core/17[0] must be [down, right], each -128 to 127")]
    public void Broken_poses_say_what_is_wrong(string json, string want) =>
        Assert.Equal(want, Assert.Throws<FormatException>(() => PoseScript.FromJson(json)).Message);

    [Fact]
    public void Keyframes_copied_swapped_removed_and_written_back()
    {
        var p = PoseScript.FromJson(Uppercut);
        p.Duplicate(1);
        Assert.Equal([6, 4, 4, 10], p.Ends);
        p.Set(17, 2, 100, 5, -6);
        p.Swap(0, 2);
        Assert.Equal((100, 5, -6), p.At(17, 0));
        Assert.Equal(4000, p.At(17, 2).Angle);
        p.Remove(0);
        var again = PoseScript.FromJson(p.ToJson());
        Assert.Equal(p.ToJson(), again.ToJson());
        Assert.Equal([4, 6, 10], again.Ends);
        Assert.Equal(new short[] { -20000, 4000, -20000 }, again.Angles(17));
    }

    [Fact]
    public void A_move_names_a_pose_of_the_mod()
    {
        var root = Path.Combine(Path.GetTempPath(), "poses_" + Guid.NewGuid().ToString("N"));
        try
        {
            ModPoses.Save(root, "uppercut", PoseScript.FromJson(Uppercut));
            const string text = "actor_pose 0, 3, uppercut, 5, 3, 5, 4\nwait_pose 0\nactor_home\nend\n";
            var s = MoveScript.FromText("up", text, ModPoses.Keys(root));
            Assert.Equal(text, s.ToText());
            ModMoves.Save(root, "up", s);
            Assert.Contains("[\"actor_pose\", 0, 3, \"uppercut\", 5, 3, 5, 4]", File.ReadAllText(ModMoves.FileOf(root, "up")));
            Assert.Null(ModMoves.Load(root)[0].Error);
            Assert.Equal(["up"], ModPoses.UsedBy(root, "uppercut"));
            ModPoses.Delete(root, "uppercut");
            Assert.Equal("anim/seq/up.json: ops[0]: the mod has no anim/poses/uppercut.json", ModMoves.Load(root)[0].Error);
            Assert.Equal("line 1: pose 47 out of range 0-46", Assert.Throws<FormatException>(() => MoveScript.FromText("x", "actor_pose 0, 47, 1, 1, 1, 1, 1\nend")).Message);
        }
        finally
        {
            Directory.Delete(root, true);
        }
    }

    [Fact]
    public void The_games_moves_pass_and_a_mods_pose_plays()
    {
        if (RokushoUs() is not { } rom)
        {
            return;
        }

        for (var m = 0; m < BotPoses.Moves; m++)
        {
            MoveScript.FromRom(rom, m).Check(); // a copy of it is where a mod's move starts
        }

        Assert.Equal(2, MoveScript.FromRom(rom, 2).Commands.Count(c => c.Name == "end")); // Rifle: the miss ends on its own

        var game = new BotPoses(rom);
        for (var i = 0; i < game.ScriptCount; i++) // a pose started from the game's plays as the game's
        {
            if (game.Ends(i).Length > 0)
            {
                var copy = game.WithMod([("copy", PoseScript.FromJson(game.Script(i).ToJson()))]);
                Assert.Equal(game.Play(i, null).Select(f => f.Rot.Take(50)), copy.Play(copy.ModScript("COPY"), null).Select(f => f.Rot.Take(50)));
                Assert.Equal(game.Play(i, null).Select(f => f.Down.Take(50)), copy.Play(copy.ModScript("copy"), null).Select(f => f.Down.Take(50)));
            }
        }

        var poses = game.WithMod([("uppercut", PoseScript.FromJson(Uppercut))]);
        var frames = new MovePlayer(rom, poses).Play(MoveScript.FromText("up", "actor_pose 0, 3, uppercut, 5, 3, 5, 4\nwait_pose 0\nend"), 1, 0);
        Assert.Equal(unchecked((ushort)-20000), frames[^1].Pose.Rot[17]);
        Assert.True(frames.Count >= 20);
    }
}
