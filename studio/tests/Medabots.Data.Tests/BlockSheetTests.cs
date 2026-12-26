using Medabots.Data.Maps;
using Medabots.Data.Mods;

namespace Medabots.Data.Tests;

/// <summary>The block palette (BlockSheet) and the stamps (StampBook).</summary>
public class BlockSheetTests
{
    private static readonly string M1Core = Environment.GetEnvironmentVariable("MEDABOTS_MOD_M1CORE")
        ?? @"D:\claude-brain\Medabots\build\scratch\native_mods\build_native\mods\m1core";

    [Fact]
    public void The_room_is_in_the_palette_whole_and_on_its_footing()
    {
        if (!File.Exists(Path.Combine(M1Core, "manifest.json")))
        {
            return;
        }

        var mod = NativeMod.Open(M1Core, null);
        var room = mod.Areas.Areas[2];
        var sheet = BlockSheet.Build(mod.Areas, room, [0, 1]);
        Assert.Equal((0, 2), sheet.Bands[0]);
        Assert.True(sheet.Width % 2 == 0 && sheet.Height % 2 == 0);
        Assert.All(sheet.Bands, b => Assert.Equal(0, b.Row % 2));

        var layers = new[] { mod.Areas.GfxData[room.Tilemaps[0]!], mod.Areas.GfxData[room.Tilemaps[1]!] };
        bool Drawn(int x, int y) => layers.Any(l => (MapRenderer.GetMapCell(room, l, x, y) & 0x3FF) != 0);
        var xs = Enumerable.Range(0, room.Width).Where(x => Enumerable.Range(0, room.Height).Any(y => Drawn(x, y))).ToList();
        var ys = Enumerable.Range(0, room.Height).Where(y => Enumerable.Range(0, room.Width).Any(x => Drawn(x, y))).ToList();
        var (x0, y0) = (xs.Min() & ~1, ys.Min() & ~1);

        // the room's walls sit half a 16 px block off (a side wall on cell column 1): nothing of it is cut or dropped
        Assert.Contains(xs.Min(), new[] { 1 });
        for (var y = 0; y < room.Height; y++)
        {
            for (var x = 0; x < room.Width; x++)
            {
                for (var l = 0; l < 2; l++)
                {
                    var cell = MapRenderer.GetMapCell(room, layers[l], x, y);
                    if ((cell & 0x3FF) != 0)
                    {
                        Assert.Equal(cell, sheet.At(l, x - x0, y - y0));
                        Assert.Equal(x & 1, (x - x0) & 1);   // the same footing
                        Assert.Equal(y & 1, (y - y0) & 1);
                    }
                }
            }
        }

        // a rectangle gives the cells of both layers; the ground is not painted
        var cellsOf = sheet.Cells(1, 0, 4, 1);
        Assert.Null(cellsOf[2]);
        Assert.Equal(8, cellsOf[0]!.Length);
        Assert.Equal(sheet.At(1, 4, 1), cellsOf[1]![1 * 4 + 3]);
    }

    [Fact]
    public void Stamps_survive_their_file()
    {
        var dir = Path.Combine(Path.GetTempPath(), "mbstudio-stamps-" + Guid.NewGuid().ToString("N")[..8]);
        try
        {
            var path = Path.Combine(dir, "studio", "stamps.json");
            var book = StampBook.Load(path);
            book.Add(new SavedStamp("TV", StampBook.TilesetKey("mod/tiles_60FCAC"), 4, 4, [Enumerable.Repeat(0x2005u, 16).ToArray(), null, null], 1, 0));
            book.Add(new SavedStamp("Rug", "tiles_000001", 2, 2, [null, null, [1, 2, 3, 4]]));
            Assert.Throws<ArgumentException>(() => book.Add(new SavedStamp("Bad", "x", 2, 2, [null, null, null])));

            var back = StampBook.Load(path);
            Assert.Equal(2, back.Stamps.Count);
            var tv = Assert.Single(back.For("tiles_60FCAC"));
            Assert.Equal(("TV", 4, 4, 1, 0), (tv.Name, tv.Width, tv.Height, tv.GridX, tv.GridY));
            Assert.Equal((ushort)0x2005, tv.Layers[0]![15]);
            Assert.Null(tv.Layers[1]);
            Assert.Single(back.For("mod/tiles_000001"));

            back.Remove(tv);
            Assert.Single(StampBook.Load(path).Stamps);
        }
        finally
        {
            if (Directory.Exists(dir))
            {
                Directory.Delete(dir, true);
            }
        }
    }
}
