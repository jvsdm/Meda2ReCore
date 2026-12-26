using System.Text.Json.Nodes;
using Medabots.Data.Formats;
using Medabots.Data.Maps;
using Medabots.Data.Mods;

namespace Medabots.Data.Tests;

/// <summary>
/// Free tilesets (Meda2 ReCore's "tileset_png"): a GBA map converted draws the same, saves as a PNG and .tm32 layers and
/// reads back the same; a picture of any colours goes in without banks or the 896-tile ceiling. Over the remake's mod
/// (MEDABOTS_MOD_M1CORE), as NativeModTests; passes without checking when it is not there.
/// </summary>
public class FreeTilesTests
{
    private static readonly string M1Core = Environment.GetEnvironmentVariable("MEDABOTS_MOD_M1CORE")
        ?? @"D:\claude-brain\Medabots\build\scratch\native_mods\build_native\mods\m1core";

    private static readonly bool[] All = [true, true, true];

    private static string TempDir()
    {
        var d = Path.Combine(Path.GetTempPath(), "mbstudio-free-" + Guid.NewGuid().ToString("N")[..8]);
        Directory.CreateDirectory(d);
        return d;
    }

    private static string[] LayerNames(int id) => [.. Enumerable.Range(0, 3).Select(k => $"{NativeMod.GfxPrefix}free_{id:D3}_{k}")];

    [Fact]
    public void A_map_converted_draws_the_same_and_reads_back()
    {
        if (!File.Exists(Path.Combine(M1Core, "manifest.json")))
        {
            return;
        }

        var dir = TempDir();
        try
        {
            NativeMod.Open(M1Core, null).WriteAllMaps(dir);
            var mod = NativeMod.Open(dir, null);
            var a = mod.Areas.Areas[2];
            var before = MapRenderer.Render(mod.Areas, a, All).Bgra;
            var dirty = FreeTiles.Convert(mod.Areas, a, NativeMod.GfxPrefix + "free_002", LayerNames(2));
            Assert.True(a.IsFree);
            Assert.Null(a.Tiles);
            Assert.Equal(before, MapRenderer.Render(mod.Areas, a, All).Bgra);

            mod.Save([2], dirty);
            var json = JsonNode.Parse(File.ReadAllText(Path.Combine(dir, "maps", "area_002", "area.json")))!;
            Assert.Equal("free_002", (string?)json["tileset_png"]);
            Assert.Null(json["tiles"]);
            Assert.Null(json["palette"]);
            Assert.True(File.Exists(Path.Combine(dir, "maps", "gfx", "free_002.png")));
            Assert.True(File.Exists(Path.Combine(dir, "maps", "gfx", "free_002_1.tm32")));

            var back = NativeMod.Open(dir, null);
            var b = back.Areas.Areas[2];
            Assert.True(b.IsFree);
            Assert.Equal(before, MapRenderer.Render(back.Areas, b, All).Bgra);
            // area 3 animates its water: the animated tiles become animations, a tile a frame, and read back
            var town = mod.Areas.Areas[3];
            mod.Save([3], FreeTiles.Convert(mod.Areas, town, NativeMod.GfxPrefix + "free_003", LayerNames(3)));
            Assert.NotEmpty(town.FreeAnimations);
            Assert.All(town.FreeAnimations, l => Assert.True(l.Length > 1));
            var town2 = NativeMod.Open(dir, null).Areas.Areas[3];
            Assert.Equal(town.FreeAnimations, town2.FreeAnimations);

            // a cell painted in the free layer stays a 32-bit cell
            var cell = FreeLayer.Cell(3, hflip: true);
            Assert.True(MapRenderer.SetMapCell(b, back.Areas.GfxData[b.Tilemaps[1]!], 1, 1, cell));
            Assert.Equal(cell, MapRenderer.GetMapCell(b, back.Areas.GfxData[b.Tilemaps[1]!], 1, 1));

            // a new map with that tileset: .tm32 layers, the ground filled with a free cell
            var fresh = MapEditing.NewArea(back.Areas, b, "new", 10, 8, cell, back.FreeAreaId(), NativeMod.MaxAreas - 1);
            Assert.True(fresh.IsFree);
            Assert.Equal(b.FreeTileset, fresh.FreeTileset);
            Assert.True(FreeLayer.Is(back.Areas.GfxData[fresh.Tilemaps[2]!]));
            Assert.Contains(cell, FreeLayer.Parse(back.Areas.GfxData[fresh.Tilemaps[2]!]).Cells);

            // a piece of one free tileset into another draws the same
            var piece = new uint[]?[] { null, [.. FreeLayer.Parse(back.Areas.GfxData[b.Tilemaps[1]!]).Cells.Where(c => c != 0).Take(30)], null };
            back.Areas.GfxData["other"] = [];
            var (layers, added) = FreeTiles.FromFree(back.Areas, b, piece, back.Areas, "other");
            Assert.True(added > 0);
            var (src, dst) = (MapRenderer.Painter(back.Areas, b), MapRenderer.Painter(back.Areas, new Area { FreeTileset = "other" }));
            var (f1, f2) = (new byte[30 * 8 * 8 * 4], new byte[30 * 8 * 8 * 4]);
            for (var i = 0; i < 30; i++)
            {
                src(piece[1]![i], f1, 240, i * 8, 0, false);
                dst(layers[1]![i], f2, 240, i * 8, 0, false);
            }

            Assert.Equal(f1, f2);

            // a map past the GBA's 512 px: up to 256x256 tiles of 16 px with a free tileset, saved and read back
            var big = MapEditing.NewArea(back.Areas, b, "big", 200, 150, cell, back.FreeAreaId(), NativeMod.MaxAreas - 1);
            Assert.Equal((400, 300), (big.Width, big.Height));
            Assert.True(MapRenderer.SetMapCell(big, back.Areas.GfxData[big.Tilemaps[1]!], 390, 290, cell));
            back.Save([big.Id], big.Tilemaps.Select(n => n!).ToList());
            var big2 = NativeMod.Open(dir, null).Areas.Areas[big.Id];
            Assert.Equal((400, 300), (big2.Width, big2.Height));
            Assert.Equal(200 * 150, big2.Collision!.Length);
            var bigJson = JsonNode.Parse(File.ReadAllText(Path.Combine(dir, "maps", $"area_{big.Id:D3}", "area.json")))!;
            Assert.NotNull(bigJson["tileanim"]);   // every area has one (a free tileset's animations step with it)
            var frame = MapRenderer.Render(back.Areas, big, All);
            Assert.Equal((3200, 2400), (frame.Width, frame.Height));
            Assert.Throws<InvalidOperationException>(() => MapEditing.NewArea(back.Areas, b, "too big", 257, 10, 0, back.FreeAreaId(), NativeMod.MaxAreas - 1));
            var gba = NativeMod.Open(M1Core, null);
            Assert.Throws<InvalidOperationException>(() => MapEditing.NewArea(gba.Areas, gba.Areas.Areas[2], "gba big", 40, 10, 0, gba.FreeAreaId(), NativeMod.MaxAreas - 1));
        }
        finally
        {
            Directory.Delete(dir, true);
        }
    }

    [Fact]
    public void A_picture_of_any_colours_goes_in_past_896_tiles()
    {
        var set = new AreaSet { BaseGameId = "none" };
        set.GfxData["t"] = [];
        // 480x256: 1920 tiles, a gradient of thousands of colours; its right half the left half mirrored
        var (w, h) = (480, 256);
        var px = new uint[w * h];
        for (var y = 0; y < h; y++)
        {
            for (var x = 0; x < w / 2; x++)
            {
                var c = 0xFF000000 | (uint)(x * 255 / 240) << 16 | (uint)(y * 255 / 256) << 8 | (uint)((x ^ y) & 0xFF);
                px[y * w + x] = c;
                px[y * w + w - 1 - x] = c;
            }
        }

        var piece = FreeTiles.AddPicture(set, "t", new RgbaImage(w, h, px));
        Assert.Equal((60, 32), (piece.Width, piece.Height));
        Assert.True(piece.NewTiles > 896, $"{piece.NewTiles} tiles");
        Assert.True(piece.ReusedTiles >= 960);   // the mirrored half reuses the left's tiles, flipped
        Assert.Equal(piece.NewTiles, FreeTiles.Count(set.GfxData["t"]));
        var (left, right) = (piece.Cells[10 * 60 + 20], piece.Cells[10 * 60 + 39]);   // column 20 and its mirror
        Assert.Equal(FreeLayer.Tile(left), FreeLayer.Tile(right));
        Assert.NotEqual(0u, right & FreeLayer.HFlip);

        // drawn back, the picture at 5 bits a channel
        var area = new Area { Id = 0, Width = 60, Height = 32, FreeTileset = "t" };
        set.GfxData["l0"] = FreeLayer.New(60, 32, piece.Cells);
        area.Tilemaps[2] = "l0";
        var frame = MapRenderer.Render(set, area, All);
        for (var i = 0; i < px.Length; i += 997)
        {
            var want = MapRenderer.Game5(px[i]);
            Assert.Equal(((byte)want, (byte)(want >> 8), (byte)(want >> 16)), (frame.Bgra[i * 4], frame.Bgra[i * 4 + 1], frame.Bgra[i * 4 + 2]));
        }

        // the same picture again adds nothing
        Assert.Equal(0, FreeTiles.AddPicture(set, "t", new RgbaImage(w, h, px)).NewTiles);
    }
}
