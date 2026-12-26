using Medabots.Data.Maps;
using Medabots.Data.Mods;
using Medabots.Data.Project;

namespace Medabots.Data.Tests;

/// <summary>Pieces of one map brought into another's tileset (option A: the map's closest colours), and the cleanup.</summary>
public class MixTilesetsTests
{
    private static readonly string Rom = Path.Combine(Environment.GetEnvironmentVariable("MEDABOTS_ROMS") ?? @"D:\claude-brain\Medabots", "Medabots - Rokusho (USA).gba");

    private static StudioProject? NewMod(out string dir)
    {
        dir = Path.Combine(Path.GetTempPath(), "mbstudio-mix-" + Guid.NewGuid().ToString("N")[..8]);
        if (!File.Exists(Rom))
        {
            return null;
        }

        Directory.CreateDirectory(dir);
        return StudioProject.CreateMod(dir, "mix", "Mix", "test", Rom);
    }

    private static uint[] Cut(AreaSet set, Area a, string layer, int x0, int y0, int w, int h)
    {
        var cells = new uint[w * h];
        for (var y = 0; y < h; y++)
        {
            for (var x = 0; x < w; x++)
            {
                cells[y * w + x] = MapRenderer.GetMapCell(a, set.GfxData[layer], x0 + x, y0 + y);
            }
        }

        return cells;
    }

    [Fact]
    public void The_library_keeps_the_games_maps_apart_from_the_mods()
    {
        var p = NewMod(out var dir);
        try
        {
            if (p is null)
            {
                return;
            }

            Assert.NotNull(p.Library);
            Assert.Equal("Riverview City", p.Library!.Areas[0].Title);
            Assert.NotSame(p.Library.Areas[0], p.Areas.Areas[0]);
            Assert.NotSame(p.Library.GfxData[p.Library.Areas[0].Tiles!], p.Areas.GfxData[p.Areas.Areas[0].Tiles!]);
        }
        finally
        {
            Directory.Delete(dir, true);
        }
    }

    [Fact]
    public void A_piece_of_Medaropolis_comes_into_Riverview_in_Riverviews_colours()
    {
        var p = NewMod(out var dir);
        try
        {
            if (p is null)
            {
                return;
            }

            var (lib, hq, city) = (p.Library!, p.Library!.Areas[85], p.Areas.Areas[0]);
            var (w, h) = (8, 6);
            var layers = new uint[]?[] { Cut(lib, hq, hq.Tilemaps[0]!, 6, 0, w, h), Cut(lib, hq, hq.Tilemaps[1]!, 6, 0, w, h), null };
            var before = p.Areas.GfxData[city.Tiles!].Length / 32;
            var r = TilesetImport.BringPiece(lib, hq, layers, w, p.Areas, city);

            Assert.Null(r.Layers[2]);
            Assert.Equal(before + r.NewTiles, r.Tiles.Length / 32);
            Assert.True(r.ClosestTiles > 0, "Medaropolis' colours are not all Riverview's: some tiles take the closest");
            // the piece looks like itself: every drawn pixel close to the original's
            for (var l = 0; l < 2; l++)
            {
                var src = TilesetImport.RenderCells(lib.GfxData[hq.Tiles!], lib.GfxData[hq.Palette!], layers[l]!, w);
                var dst = TilesetImport.RenderCells(r.Tiles, r.Palette, r.Layers[l]!, w);
                for (var i = 0; i < src.Pixels.Length; i++)
                {
                    Assert.Equal(src.Pixels[i] >> 24, dst.Pixels[i] >> 24);   // transparent stays transparent
                    if (src.Pixels[i] >> 24 != 0)
                    {
                        int Gba(uint c) => (int)(c >> 19 & 31) | (int)(c >> 11 & 31) << 5 | (int)(c >> 3 & 31) << 10;
                        Assert.True(TilesetImport.Distance(Gba(src.Pixels[i]), Gba(dst.Pixels[i])) <= 400, $"layer {l} pixel {i}");
                    }
                }
            }

            // the whole facade does not fit Riverview's tileset as it is (815 tiles): the message says so
            var big = new uint[]?[] { Cut(lib, hq, hq.Tilemaps[0]!, 4, 0, 22, 12), Cut(lib, hq, hq.Tilemaps[1]!, 4, 0, 22, 12), null };
            var e = Assert.Throws<InvalidOperationException>(() => TilesetImport.BringPiece(lib, hq, big, 22, p.Areas, city));
            Assert.Contains("Too many tiles", e.Message);
        }
        finally
        {
            Directory.Delete(dir, true);
        }
    }

    [Fact]
    public void The_cleanup_takes_out_unused_tiles_and_renumbers_the_maps()
    {
        var p = NewMod(out var dir);
        try
        {
            if (p is null)
            {
                return;
            }

            var city = p.Areas.Areas[0];
            p.Mod!.TakeGraphics(city);
            var tiles = city.Tiles!;
            var count = p.Areas.GfxData[tiles].Length / 32;
            // three junk tiles at the end, one a stamp keeps
            p.Areas.GfxData[tiles] = [.. p.Areas.GfxData[tiles], .. new byte[96]];
            var stamp = new SavedStamp("keep", StampBook.TilesetKey(tiles), 1, 1, [null, [(uint)(count + 2 | 3 << 12)], null], Imported: true);
            var drawn = MapRenderer.Render(p.Areas, city, [true, true, true]).Bgra.ToArray();

            uint[] brush = [(uint)(count + 1 | 1 << 10)];   // the brush, unsaved, keeps its tile too
            var r = TilesetCleanup.RemoveUnused(p.Areas, tiles, [stamp], [null, brush]);
            Assert.NotNull(r);
            Assert.True(r!.Removed >= 1);
            Assert.Equal(p.Areas.GfxData[tiles].Length / 32, r.Tiles);
            Assert.Equal(drawn, MapRenderer.Render(p.Areas, city, [true, true, true]).Bgra);   // the city looks the same
            var kept = r.Stamps.Single().Layers[1]![0];
            Assert.Equal(3u, kept >> 12);
            Assert.True((kept & 0x3FF) < r.Tiles);
            var b = r.Renumber(brush[0]);
            Assert.Equal(1u << 10, b & 0xFC00);
            Assert.True((b & 0x3FF) < r.Tiles && (b & 0x3FF) != (kept & 0x3FF));
            Assert.Null(TilesetCleanup.RemoveUnused(p.Areas, tiles, r.Stamps, [[b]]));
        }
        finally
        {
            Directory.Delete(dir, true);
        }
    }
    [Fact]
    public void A_new_map_can_take_the_tileset_of_a_2_Core_map()
    {
        var p = NewMod(out var dir);
        try
        {
            if (p is null)
            {
                return;
            }

            var (lib, hq) = (p.Library!, p.Library!.Areas[85]);
            // the 2 Core uses its 192 areas: the new map is the port's first new area
            var id = p.Mod!.FreeAreaId();
            Assert.Equal(NativeMod.GameAreas, id);
            var area = MapEditing.NewArea(p.Areas, p.Areas.Areas[2], "HQ street", 15, 10, 0, id);
            p.DirtyLayers.UnionWith(p.Mod.GiveTilesetOf(area, lib, hq));
            p.DirtyLayers.UnionWith(area.Tilemaps.Where(n => n is not null).Select(n => n!));
            p.DirtyAreas.Add(area.Id);
            p.LayoutChanged = true;
            // the TROOP sign, as Medaropolis draws it, on the new map's middle layer: its tileset is Medaropolis', so the
            // piece comes as it is (no tile added, the same cells), even with no map of the palette using a bank yet
            var sign = Cut(lib, hq, hq.Tilemaps[1]!, 12, 4, 4, 2);
            var brought = TilesetImport.BringPiece(lib, hq, [null, sign, null], 4, p.Areas, area);
            Assert.Equal(0, brought.NewTiles);
            Assert.Equal(sign, brought.Layers[1]);
            for (var i = 0; i < sign.Length; i++)
            {
                MapRenderer.SetMapCell(area, p.Areas.GfxData[area.Tilemaps[1]!], 2 + i % 4, 2 + i / 4, sign[i]);
            }

            p.Save();
            var again = StudioProject.OpenMod(dir, Rom);
            var back = again.Areas.Areas[area.Id];
            Assert.Equal("HQ street", back.Title);
            Assert.Equal(lib.GfxData[hq.Tiles!], again.Areas.GfxData[back.Tiles!]);
            Assert.Equal(lib.GfxData[hq.Palette!], again.Areas.GfxData[back.Palette!]);
            Assert.Equal(sign, Cut(again.Areas, back, back.Tilemaps[1]!, 2, 2, 4, 2));
            // the 2 Core's own Medaropolis is untouched in the mod
            Assert.Equal(lib.GfxData[hq.Tiles!], again.Areas.GfxData[again.Areas.Areas[85].Tiles!]);
        }
        finally
        {
            Directory.Delete(dir, true);
        }
    }
}
