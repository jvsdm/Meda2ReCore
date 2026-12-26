using System.Text.Json.Nodes;
using Medabots.Data.Formats;
using Medabots.Data.Gba;
using Medabots.Data.Maps;
using Medabots.Data.Mods;

namespace Medabots.Data.Tests;

/// <summary>A PNG added to a map's tileset (TilesetImport) and the PNG reader under it.</summary>
public class TilesetImportTests
{
    private static readonly string M1Core = Environment.GetEnvironmentVariable("MEDABOTS_MOD_M1CORE")
        ?? @"D:\claude-brain\Medabots\build\scratch\native_mods\build_native\mods\m1core";

    private const uint Clear = 0;

    /// <summary>A colour the GBA has exactly (5 bits a channel), as 0xAARRGGBB.</summary>
    private static uint Gba(int r5, int g5, int b5) => 0xFF000000u | (uint)(r5 << 3) << 16 | (uint)(g5 << 3) << 8 | (uint)(b5 << 3);

    private static byte[] Palette13(params (int Bank, int Index, uint Colour)[] colours)
    {
        var pal = new byte[13 * 32];
        foreach (var (bank, index, c) in colours)
        {
            var g = GbaColor.FromRgb((int)(c >> 16 & 0xFF), (int)(c >> 8 & 0xFF), (int)(c & 0xFF)).Raw;
            pal[(bank * 16 + index) * 2] = (byte)g;
            pal[(bank * 16 + index) * 2 + 1] = (byte)(g >> 8);
        }

        return pal;
    }

    /// <summary>What the game draws, back as 0xAARRGGBB (0 where nothing is drawn).</summary>
    private static uint[] Drawn(TilesetImportResult r)
    {
        var palette = MapRenderer.Banks(r.Palette);
        var (w, h) = (r.Width * 8, r.Height * 8);
        var result = new uint[w * h];
        for (var i = 0; i < r.Cells.Length; i++)
        {
            var c = new MapCell(r.Cells[i]);
            if (c.Tile == 0)
            {
                continue;
            }

            for (var p = 0; p < 64; p++)
            {
                var (lx, ly) = (p % 8, p / 8);
                var (sx, sy) = (c.HFlip ? 7 - lx : lx, c.VFlip ? 7 - ly : ly);
                var b = r.Tiles[c.Tile * 32 + sy * 4 + sx / 2];
                var index = (sx & 1) == 0 ? b & 0xF : b >> 4;
                if (index != 0)
                {
                    var col = palette[c.Bank * 16 + index];
                    result[(i / r.Width * 8 + ly) * w + i % r.Width * 8 + lx] = 0xFF000000u | (uint)col.R << 16 | (uint)col.G << 8 | col.B;
                }
            }
        }

        return result;
    }

    [Fact]
    public void Png_reads_back_true_colour_and_palette_pictures()
    {
        var pixels = Enumerable.Range(0, 12).Select(i => i % 3 == 0 ? Clear : 0xFF000000u | (uint)(i * 20) << 16 | 0x00FF00u | (uint)i).ToArray();
        var image = new RgbaImage(4, 3, pixels);
        Assert.Equal(pixels, RgbaPng.Read(RgbaPng.Write(image)).Pixels);

        var indexed = IndexedPng.Write(new IndexedImage(2, 1, [0, 1], [new GbaColor(0), GbaColor.FromRgb(248, 0, 0)]));
        var back = RgbaPng.Read(indexed);
        Assert.Equal(0xFFF80000u, back.Pixels[1]);
    }

    [Fact]
    public void A_mirrored_tile_is_stored_once_and_the_colours_go_to_a_free_bank()
    {
        // two 8 px tiles: a diagonal of three colours, then the same mirrored; the right half of the picture's row
        var (red, green, blue) = (Gba(31, 0, 0), Gba(0, 31, 0), Gba(0, 0, 31));
        var px = new uint[16 * 8];
        for (var y = 0; y < 8; y++)
        {
            for (var x = 0; x < 8; x++)
            {
                var c = x == y ? red : x > y ? green : x == 0 ? blue : Clear;
                px[y * 16 + x] = c;
                px[y * 16 + 15 - x] = c;
            }
        }

        var tiles = new byte[2 * 32];
        tiles[32] = 0x11;                                   // tile 1: something else
        var palette = Palette13((0, 1, Gba(10, 10, 10)));
        var r = TilesetImport.Import(new RgbaImage(16, 8, px), tiles, palette, free: [12, 13], shared: [0]);

        Assert.Equal((2, 1), (r.Width, r.Height));
        Assert.Equal((1, 1), (r.NewTiles, r.ReusedTiles));
        Assert.Equal(3, r.Tiles.Length / 32);
        Assert.Equal([12], r.BanksFilled);
        Assert.False(r.Reduced);
        var (a, b) = (new MapCell(r.Cells[0]), new MapCell(r.Cells[1]));
        Assert.Equal((2, 12, false), (a.Tile, a.Bank, a.HFlip));
        Assert.Equal((2, 12, true), (b.Tile, b.Bank, b.HFlip));
        Assert.Equal(px, Drawn(r));                        // the game draws the picture exactly
        Assert.Equal(13 * 32, r.Palette.Length);
    }

    [Fact]
    public void Art_in_the_games_colours_takes_the_games_bank()
    {
        var (dark, light) = (Gba(4, 4, 8), Gba(20, 20, 24));
        var px = Enumerable.Range(0, 64).Select(i => i % 2 == 0 ? dark : light).ToArray();
        var palette = Palette13((5, 3, dark), (5, 7, light));
        var r = TilesetImport.Import(new RgbaImage(8, 8, px), new byte[32], palette, free: [12], shared: [0, 5]);
        Assert.Empty(r.BanksFilled);
        Assert.Equal([5], r.BanksShared);
        Assert.Equal(5, new MapCell(r.Cells[0]).Bank);
        Assert.Equal(px, Drawn(r));
    }

    [Fact]
    public void Too_many_colours_are_merged_until_they_fit()
    {
        // 64 shades in one tile: one bank holds 15
        var px = Enumerable.Range(0, 64).Select(i => Gba(i / 2, i / 4, 31 - i / 2)).ToArray();
        var r = TilesetImport.Import(new RgbaImage(8, 8, px), new byte[32], Palette13(), free: [12], shared: []);
        Assert.True(r.Reduced);
        Assert.True(r.ColoursAfter <= 15);
        var drawn = Drawn(r);
        Assert.All(drawn, c => Assert.NotEqual(0u, c));     // nothing turned transparent
        // each pixel stays close to its colour (merged with neighbours of the gradient, not with the far end)
        for (var i = 0; i < 64; i++)
        {
            int dr = (int)(drawn[i] >> 16 & 0xFF) - (int)(px[i] >> 16 & 0xFF), db = (int)(drawn[i] & 0xFF) - (int)(px[i] & 0xFF);
            Assert.True(Math.Abs(dr) <= 40 && Math.Abs(db) <= 40, $"pixel {i}");
        }
    }

    [Fact]
    public void Too_many_tiles_or_no_free_bank_say_why()
    {
        var px = Enumerable.Range(0, 16 * 8).Select(i => Gba(i % 31, (i / 16) * 3, 5)).ToArray();
        var full = new byte[(TilesetImport.MaxTiles - 1) * 32];
        var tooMany = Assert.Throws<InvalidOperationException>(() => TilesetImport.Import(new RgbaImage(16, 8, px), full, Palette13(), [12], []));
        Assert.Contains("Too many tiles", tooMany.Message);

        var noBank = Assert.Throws<InvalidOperationException>(() => TilesetImport.Import(new RgbaImage(16, 8, px), new byte[32], Palette13(), [], []));
        Assert.Contains("No free colour bank", noBank.Message);
    }

    [Fact]
    public void A_picture_in_bank_13_makes_the_area_load_14_banks()
    {
        if (!File.Exists(Path.Combine(M1Core, "manifest.json")))
        {
            return;
        }

        var dir = Path.Combine(Path.GetTempPath(), "mbstudio-import-" + Guid.NewGuid().ToString("N")[..8]);
        try
        {
            CopyDir(M1Core, dir);
            var mod = NativeMod.Open(dir, null);
            var room = mod.Areas.Areas[2];
            var free = TilesetImport.FreeBanks(mod.Areas, room.Palette!);
            Assert.Contains(12, free);
            Assert.Contains(13, free);

            // one tile of two new colours; bank 12 taken on purpose so it goes to 13
            var px = Enumerable.Range(0, 64).Select(i => i < 32 ? Gba(31, 16, 0) : Gba(0, 16, 31)).ToArray();
            var r = TilesetImport.Import(new RgbaImage(8, 8, px), mod.Areas.GfxData[room.Tiles!], mod.Areas.GfxData[room.Palette!], [13], []);
            var changed = mod.TakeGraphics(room).ToHashSet();
            mod.Areas.GfxData[room.Tiles!] = r.Tiles;
            mod.Areas.GfxData[room.Palette!] = r.Palette;
            changed.UnionWith([room.Tiles!, room.Palette!]);
            var layer = mod.Areas.GfxData[room.Tilemaps[1]!];
            MapRenderer.SetMapCell(room, layer, 4, 4, r.Cells[0]);
            changed.Add(room.Tilemaps[1]!);
            mod.Save([2], changed);

            var json = JsonNode.Parse(File.ReadAllText(Path.Combine(dir, "maps", "area_002", "area.json")))!;
            Assert.Equal(14, (int)json["palette_banks"]!);
            var pal = File.ReadAllBytes(Path.Combine(dir, "maps", "gfx", (string)json["palette"]! + ".pal"));
            Assert.True(pal.Length >= 14 * 32);

            var back = NativeMod.Open(dir, null);
            var again = back.Areas.Areas[2];
            Assert.Equal(14, again.PaletteBanks);
            Assert.Equal(r.Cells[0], MapRenderer.GetMapCell(again, back.Areas.GfxData[again.Tilemaps[1]!], 4, 4));
            Assert.Equal(r.Tiles, back.Areas.GfxData[again.Tiles!]);
        }
        finally
        {
            if (Directory.Exists(dir))
            {
                Directory.Delete(dir, true);
            }
        }
    }

    [Fact]
    public void A_new_map_can_have_a_tileset_of_its_own()
    {
        if (!File.Exists(Path.Combine(M1Core, "manifest.json")))
        {
            return;
        }

        var dir = Path.Combine(Path.GetTempPath(), "mbstudio-own-" + Guid.NewGuid().ToString("N")[..8]);
        try
        {
            CopyDir(M1Core, dir);
            var mod = NativeMod.Open(dir, null);
            var px = Enumerable.Range(0, 16 * 16).Select(i => (i / 4 + i / 64) % 2 == 0 ? Gba(5, 20, 5) : Gba(3, 14, 3)).ToArray();
            var r = TilesetImport.NewTileset(new RgbaImage(16, 16, px));
            Assert.Equal([0], r.BanksFilled);
            Assert.Equal(0, new MapCell(r.Cells[0]).Bank);

            var id = mod.FreeAreaId()!.Value;
            var area = MapEditing.NewArea(mod.Areas, mod.Areas.Areas[2], "Own", 15, 10, 0, id);
            var changed = mod.GiveOwnTileset(area, r).ToHashSet();
            MapRenderer.SetMapCell(area, mod.Areas.GfxData[area.Tilemaps[2]!], 0, 0, r.Cells[0]);
            changed.UnionWith(area.Tilemaps.Select(n => n!));
            mod.Save([id], changed);

            var json = JsonNode.Parse(File.ReadAllText(Path.Combine(dir, "maps", $"area_{id:D3}", "area.json")))!;
            Assert.Equal($"tiles_a{id:D3}", (string)json["tiles"]!);
            Assert.Equal($"palette_a{id:D3}", (string)json["palette"]!);
            Assert.Null(json["animtiles"]);
            Assert.Equal($"area_{id:D3}", (string)json["tileanim"]!);    // its own, turned off
            Assert.True(File.Exists(Path.Combine(dir, "maps", "gfx", $"tiles_a{id:D3}.lz")));

            var back = NativeMod.Open(dir, null);
            var again = back.Areas.Areas[id];
            Assert.Equal(NativeMod.NoAnimation, again.TileAnim);
            Assert.Equal(new byte[] { 0x00, 0xFF }, again.SpriteSheets);   // the player's sheet first
            Assert.Equal(r.Tiles, back.Areas.GfxData[again.Tiles!]);
            Assert.Equal(r.Cells[0], MapRenderer.GetMapCell(again, back.Areas.GfxData[again.Tilemaps[2]!], 0, 0));
        }
        finally
        {
            if (Directory.Exists(dir))
            {
                Directory.Delete(dir, true);
            }
        }
    }

    private static void CopyDir(string from, string to)
    {
        foreach (var d in Directory.GetDirectories(from, "*", SearchOption.AllDirectories))
        {
            Directory.CreateDirectory(d.Replace(from, to));
        }

        Directory.CreateDirectory(to);
        foreach (var f in Directory.GetFiles(from, "*", SearchOption.AllDirectories))
        {
            File.Copy(f, f.Replace(from, to));
        }
    }
}
