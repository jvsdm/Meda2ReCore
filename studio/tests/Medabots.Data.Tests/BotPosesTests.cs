using Medabots.Data.Graphics;

namespace Medabots.Data.Tests;

/// <summary>
/// A Medabot in a battle pose, as the game places its pieces (sprite_engine.c with the pose's interpolation). The
/// expected sprites are those of the Medabots tools' reference renderer (tools/anim_render.py --dump, checked against
/// mGBA): Metabee (43) at (120, 110), left side. Passes without the ROM.
/// </summary>
public class BotPosesTests
{
    private static byte[]? RokushoUs()
    {
        var path = Path.Combine(Environment.GetEnvironmentVariable("MEDABOTS_ROMS") ?? @"D:\claude-brain\Medabots", "Medabots - Rokusho (USA).gba");
        return File.Exists(path) ? File.ReadAllBytes(path) : null;
    }

    // node, y, x, w, h, z, pa, pb, pc, pd
    private static readonly int[][] Neutral =
    [
        [18, 107, 88, 32, 32, 189, 256, 0, 0, 256], [17, 84, 88, 32, 32, 190, 256, 0, 0, 256],
        [10, 71, 109, 32, 32, 199, 256, 0, 0, 256], [9, 97, 112, 16, 16, 200, 256, 0, 0, 256],
        [24, 117, 101, 32, 32, 203, 256, 0, 0, 256], [23, 112, 106, 16, 16, 204, 256, 0, 0, 256],
        [20, 109, 112, 16, 16, 205, 256, 0, 0, 256], [22, 117, 109, 32, 32, 205, 256, 0, 0, 256],
        [21, 111, 117, 16, 16, 206, 256, 0, 0, 256], [15, 104, 124, 32, 32, 209, 256, 0, 0, 256],
        [14, 83, 121, 32, 32, 210, 256, 0, 0, 256],
    ];

    private static readonly int[][] Pose7End =
    [
        [18, 102, 78, 32, 32, 189, 181, -181, 181, 181], [17, 78, 72, 32, 32, 190, 243, 80, -80, 243],
        [10, 70, 99, 32, 32, 199, 228, 115, -115, 228], [9, 93, 95, 16, 16, 200, 255, -6, 6, 255],
        [24, 111, 82, 32, 32, 203, 162, 197, -197, 162], [23, 108, 92, 16, 16, 204, 234, -103, 103, 234],
        [20, 104, 94, 16, 16, 205, 251, 49, -49, 251], [22, 108, 103, 32, 32, 205, 244, -74, 74, 244],
        [21, 105, 103, 16, 16, 206, 92, -238, 238, 92], [15, 94, 106, 32, 32, 209, 167, -193, 193, 167],
        [14, 87, 101, 32, 32, 210, 228, 115, -115, 228],
    ];

    private static readonly int[][] Pose13End =
    [
        [18, 106, 81, 32, 32, 189, 234, -103, 103, 234], [17, 83, 77, 32, 32, 190, 254, 31, -31, 254],
        [10, 72, 101, 32, 32, 199, 236, 97, -97, 236], [9, 96, 101, 16, 16, 200, 252, -43, 43, 252],
        [24, 113, 89, 32, 32, 203, 162, 197, -197, 162], [23, 110, 98, 16, 16, 204, 231, -109, 109, 231],
        [20, 107, 101, 16, 16, 205, 254, 31, -31, 254], [22, 115, 109, 32, 32, 205, 252, -43, 43, 252],
        [21, 109, 110, 16, 16, 206, 167, -193, 193, 167], [15, 100, 120, 32, 32, 209, 238, -92, 92, 238],
        [14, 80, 108, 32, 32, 210, 222, -126, 126, 222],
    ];

    private static int[][] Sprites(BotRenderer r, PoseFrame? pose) =>
        r.Layout([43, 43, 43, 43], pose, 120, 110).Select(s => new[] { s.Node, s.Y, s.X, s.W, s.H, s.Z, s.Pa, s.Pb, s.Pc, s.Pd }).ToArray();

    [Fact]
    public void Neutral_as_the_game()
    {
        if (RokushoUs() is not { } rom)
        {
            return;
        }

        Assert.Equal(Neutral, Sprites(new BotRenderer(rom), null));
    }

    [Fact]
    public void Pose_scripts_end_as_the_game()
    {
        if (RokushoUs() is not { } rom)
        {
            return;
        }

        var poses = new BotPoses(rom);
        Assert.Equal([2, 4, 8], poses.Ends(7));
        Assert.Equal([12, 4, 8, 4], poses.Ends(13));
        var frames7 = poses.Play(7, null).ToList();
        Assert.Equal(14, frames7.Count);
        Assert.Equal(Pose7End, Sprites(new BotRenderer(rom), frames7[^1]));
        Assert.Equal(Pose13End, Sprites(new BotRenderer(rom), poses.Play(13, null).Last()));
    }

    [Fact]
    public void Pieces_and_own_art()
    {
        if (RokushoUs() is not { } rom)
        {
            return;
        }

        var r = new BotRenderer(rom);
        // Metabee's head: two pieces (nodes 9 and 10, as the game lists them); its legs five (nodes 20-24)
        var head = r.Pieces(43, 0);
        Assert.Equal([9, 10], head.Select(p => p.Node).ToArray());
        Assert.Equal((16, 16), (head[0].W, head[0].H));
        Assert.Equal(5, r.Pieces(43, 3).Count);

        // a mod's picture of head piece 0, all colour 1: those pixels drawn in colour 1, where the piece is
        var pal = r.HeadPalette(43);
        var art = new Dictionary<(int Kind, int Piece), byte[]> { [(0, 0)] = Enumerable.Repeat((byte)1, 16 * 16).ToArray() };
        var plain = r.Render([43, 43, 43, 43], null, 128, pal);
        var own = r.Render([43, 43, 43, 43], null, 128, pal, art: art);
        int Count(Medabots.Data.Maps.MapRenderer.Frame f) => Enumerable.Range(0, 128 * 128)
            .Count(i => f.Bgra[i * 4 + 3] != 0 && f.Bgra[i * 4 + 2] == pal[1].R && f.Bgra[i * 4 + 1] == pal[1].G && f.Bgra[i * 4] == pal[1].B);
        Assert.True(Count(own) >= Count(plain) + 16 * 16 / 2, $"{Count(plain)} -> {Count(own)}");
    }

    [Fact]
    public void A_move_asks_each_part_for_its_lines()
    {
        if (RokushoUs() is not { } rom)
        {
            return;
        }

        var poses = new BotPoses(rom);
        // SWORD's swing before the game tests the outcome (its next pose is in a branch); head, right arm, left arm
        Assert.Equal([[0], [1], [2]], Enumerable.Range(0, 3).Select(slot => poses.MoveLines(0, slot)).ToArray());
        Assert.Equal([14], poses.MoveLines(2, 1));
        Assert.Equal([13], poses.MoveLines(6, 0));
        Assert.Equal(46, poses.PoseScript(14, 43));
        Assert.Equal(44, poses.PoseScript(13, 43));
    }
}
