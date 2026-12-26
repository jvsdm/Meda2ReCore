using Medabots.Data.Graphics;

namespace Medabots.Data.Tests;

/// <summary>
/// A move script (gBattleSeqScripts, or a mod's anim/seq/&lt;name&gt;.json) read as commands, written back, and played
/// for one Medabot: its poses and where it is each frame (actor_dash, actor_move by the game's motion tables,
/// actor_home), the move taken as a hit. Passes without the ROM.
/// </summary>
public class MovePlayerTests
{
    private static byte[]? RokushoUs()
    {
        var path = Path.Combine(Environment.GetEnvironmentVariable("MEDABOTS_ROMS") ?? @"D:\claude-brain\Medabots", "Medabots - Rokusho (USA).gba");
        return File.Exists(path) ? File.ReadAllBytes(path) : null;
    }

    private const string Shoryuken = """
        {"name": "SHORYUKEN", "ops": [
          ["actor_pose", 0, 0, 1, 2, 0, 2, 1], ["wait_pose", 0], ["actor_dash", 4], ["wait_frames", 26], ["wait_pose", 0],
          ["actor_pose", 0, 3, 4, 5, 3, 5, 4], ["actor_move", 6, 0, 12],
          ["test_missed"], ["branch", 128, 129, 129, 129],
          ["label", 128], ["target_pose", 0, 32, 32, 32, 32, 32, 32], ["goto", 130],
          ["label", 129], ["target_pose", 0, 43, 43, 43, 43, 43, 43],
          ["label", 130], ["wait_frames", 14], ["actor_move", 6, 16, 12], ["wait_frames", 14],
          ["actor_pose", 0, 42, 42, 42, 42, 42, 42], ["actor_move", 10, 24, 40], ["wait_frames", 6], ["wait_pose", 0], ["actor_home"], ["end"]]}
        """;

    [Fact]
    public void JsonRoundTrip()
    {
        var s = MoveScript.FromJson(Shoryuken);
        Assert.Equal("SHORYUKEN", s.Name);
        Assert.Equal(24, s.Commands.Count);
        Assert.Equal(new MoveCommand("actor_move", [6, 0, 12]), s.Commands[6]);
        Assert.Equal(new MoveCommand("label", [128]), s.Commands[9]);
        var again = MoveScript.FromJson(s.ToJson());
        Assert.Equal(s.Commands, again.Commands);
        Assert.Equal(s.Name, again.Name);
    }

    [Fact]
    public void TextRoundTrip()
    {
        var s = MoveScript.FromJson(Shoryuken);
        var text = s.ToText();
        Assert.StartsWith("actor_pose 0, 0, 1, 2, 0, 2, 1\n", text.Replace("\r", ""));
        Assert.Contains("\nlabel 128\n", text.Replace("\r", ""));
        Assert.Equal(s.Commands, MoveScript.FromText("SHORYUKEN", text).Commands);
        var e = Assert.Throws<FormatException>(() => MoveScript.FromText("x", "wait_pose 0\n\n// a note\nactor_move 6, 0\nend"));
        Assert.StartsWith("line 4: actor_move takes 3 operands, not 2", e.Message);
        e = Assert.Throws<FormatException>(() => MoveScript.FromText("x", "wait_frames six\nend"));
        Assert.StartsWith("line 1: \"six\" is not a number", e.Message);
    }

    [Fact]
    public void WrongCommandsAreNamed()
    {
        var e = Assert.Throws<FormatException>(() => MoveScript.FromJson("""{"ops": [["jump_around", 1], ["end"]]}"""));
        Assert.Contains("ops[0]: \"jump_around\" is not a command", e.Message);
        e = Assert.Throws<FormatException>(() => MoveScript.FromJson("""{"ops": [["actor_move", 6, 0], ["end"]]}"""));
        Assert.Contains("ops[0]: actor_move takes 3 operands, not 2", e.Message);
        e = Assert.Throws<FormatException>(() => MoveScript.FromJson("""{"ops": [["goto", 140], ["end"]]}"""));
        Assert.Contains("ops[0]: goto 140: the script has no label 140", e.Message);
        e = Assert.Throws<FormatException>(() => MoveScript.FromJson("""{"ops": [["wait_frames", 6]]}"""));
        Assert.Contains("the last command must be end", e.Message);
    }

    [Fact]
    public void RomMoveReads()
    {
        if (RokushoUs() is not { } rom)
        {
            return;
        }

        var hammer = MoveScript.FromRom(rom, 1);
        Assert.Equal(new MoveCommand("actor_pose", [0, 9, 10, 11, 9, 11, 10]), hammer.Commands[0]);
        Assert.Equal(new MoveCommand("label", [133]), hammer.Commands[6]);
        Assert.Equal("end", hammer.Commands[^1].Name);
        Assert.Equal(59, hammer.Commands.Count);
    }

    [Fact]
    public void ShoryukenRisesFallsAndHopsBack()
    {
        if (RokushoUs() is not { } rom)
        {
            return;
        }

        var frames = new MovePlayer(rom, new BotPoses(rom)).Play(MoveScript.FromJson(Shoryuken), 1, 0);
        Assert.True(frames.Count > 60);
        var dash = frames.Max(f => f.X);
        Assert.True(dash > 60, $"the dash: {dash} px");
        // the rise: 12 frames of 3 px up; then 12 down to the ground, where it hit; then hopping back (5 px a frame)
        Assert.Equal(-36, frames.Min(f => f.Y));
        var top = frames.FindIndex(f => f.Y == -36);
        var landed = frames.FindIndex(top, f => f.Y == 0);
        Assert.True(landed > top, string.Join(" ", frames.Select(f => $"{f.X},{f.Y}")));
        Assert.Equal(dash, frames[landed].X);
        Assert.Contains(frames.Skip(landed), f => f.Y == 0 && f.X < dash - 20);
        Assert.Equal((0, 0), (frames[^1].X, frames[^1].Y)); // then home
        Assert.All(frames, f => Assert.NotNull(f.Pose));
    }

    [Fact]
    public void HomeGoesBack()
    {
        if (RokushoUs() is not { } rom)
        {
            return;
        }

        var frames = new MovePlayer(rom, new BotPoses(rom)).Play(MoveScript.FromRom(rom, 1), 1, 0);
        Assert.True(frames.Max(f => f.X) > 40, string.Join(" ", frames.Select(f => $"{f.X},{f.Y}"))); // its move back cuts the dash
        Assert.Contains(frames, f => f.X < 0); // 5 px a frame back (direction 24)
        Assert.Equal((0, 0), (frames[^1].X, frames[^1].Y));
    }
}
