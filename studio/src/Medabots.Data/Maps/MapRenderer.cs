using Medabots.Data.Gba;

namespace Medabots.Data.Maps;

/// <summary>
/// Draws an area the way the engine does: ground (layer 3), middle (layer 2), front (layer 1); colour 0 of every bank
/// is transparent on layers 1 and 2, and the ground starts from the backdrop (colour 0 of bank 0). Output: BGRA.
/// </summary>
public static class MapRenderer
{
    /// <summary>256 colours: the palette's banks (13 in the game; a mod's .pal may hold another count), black after.</summary>
    public static GbaColor[] Banks(byte[] data)
    {
        var colours = GbaColor.ReadPalette(data, Math.Min(data.Length / 2, 256));
        return colours.Length == 256 ? colours : [.. colours, .. new GbaColor[256 - colours.Length]];
    }

    public sealed record Frame(int Width, int Height, byte[] Bgra);

    public static Frame Render(AreaSet set, Area area, bool[] visible, int dimExcept = -1)
    {
        if (area.IsFree)
        {
            return RenderFree(set, area, visible, dimExcept);
        }

        var tiles = area.Tiles is null ? [] : set.GfxData[area.Tiles];
        var palette = area.Palette is null ? new GbaColor[256] : Banks(set.GfxData[area.Palette]);
        var layers = area.Tilemaps.Select(n => n is null ? null : MapLayer.Parse(set.GfxData[n])).ToArray();
        var w = area.Width * 8;
        var h = area.Height * 8;
        var px = new byte[w * h * 4];
        var bg = palette[0];
        for (var i = 0; i < w * h; i++)
        {
            px[i * 4] = bg.B;
            px[i * 4 + 1] = bg.G;
            px[i * 4 + 2] = bg.R;
            px[i * 4 + 3] = 255;
        }

        for (var l = 2; l >= 0; l--)
        {
            if (layers[l] is not { } layer || !visible[l])
            {
                continue;
            }

            var dim = dimExcept >= 0 && dimExcept != l;
            var (ox, oy) = Origin(area, layer.Width, layer.Height);
            for (var cy = 0; cy < Math.Min(layer.Height - oy, area.Height); cy++)
            {
                for (var cx = 0; cx < Math.Min(layer.Width - ox, area.Width); cx++)
                {
                    DrawCell(tiles, palette, layer.Cells[(cy + oy) * layer.Width + cx + ox], px, w, cx * 8, cy * 8, dim);
                }
            }
        }

        return new Frame(w, h, px);
    }

    /// <summary>A free area (<see cref="Area.FreeTileset"/>): its tiles in their own colours, 5 bits a channel as the game shows them.</summary>
    private static Frame RenderFree(AreaSet set, Area area, bool[] visible, int dimExcept)
    {
        var tiles = set.GfxData[area.FreeTileset!];
        var w = area.Width * 8;
        var h = area.Height * 8;
        var px = new byte[w * h * 4];
        var bg = Game5((uint)area.Backdrop | 0xFF000000);
        for (var i = 0; i < w * h; i++)
        {
            px[i * 4] = (byte)bg;
            px[i * 4 + 1] = (byte)(bg >> 8);
            px[i * 4 + 2] = (byte)(bg >> 16);
            px[i * 4 + 3] = 255;
        }

        for (var l = 2; l >= 0; l--)
        {
            if (area.Tilemaps[l] is not { } name || !visible[l])
            {
                continue;
            }

            var (lw, lh, cells) = FreeLayer.Parse(set.GfxData[name]);
            var (ox, oy) = Origin(area, lw, lh);
            var dim = dimExcept >= 0 && dimExcept != l;
            for (var cy = 0; cy < Math.Min(lh - oy, area.Height); cy++)
            {
                for (var cx = 0; cx < Math.Min(lw - ox, area.Width); cx++)
                {
                    DrawFreeCell(tiles, cells[(cy + oy) * lw + cx + ox], px, w, cx * 8, cy * 8, dim);
                }
            }
        }

        return new Frame(w, h, px);
    }

    /// <summary>Draws a cell of <paramref name="area"/>'s layers (its GBA tileset or its free one) into a BGRA frame.</summary>
    public delegate void CellPainter(uint cell, byte[] px, int stride, int x, int y, bool dim);

    public static CellPainter Painter(AreaSet set, Area area)
    {
        if (area.IsFree)
        {
            var free = set.GfxData[area.FreeTileset!];
            return (c, px, stride, x, y, dim) => DrawFreeCell(free, c, px, stride, x, y, dim);
        }

        var tiles = area.Tiles is null ? [] : set.GfxData[area.Tiles];
        var palette = area.Palette is null ? new GbaColor[256] : Banks(set.GfxData[area.Palette]);
        return (c, px, stride, x, y, dim) => DrawCell(tiles, palette, c, px, stride, x, y, dim);
    }

    /// <summary>0xAARRGGBB with each channel cut to 5 bits, as the game keeps it (shown as the GBA colours are: value × 8).</summary>
    public static uint Game5(uint argb) => argb & 0xFFF8F8F8;

    /// <summary>A pixel of a free tileset (tiles of 64 ARGB words each), 0 past its end.</summary>
    public static uint FreePixel(byte[] tiles, int tile, int x, int y)
    {
        var o = (tile * 64 + y * 8 + x) * 4;
        return tile < 0 || o + 4 > tiles.Length ? 0 : BitConverter.ToUInt32(tiles, o);
    }

    public static void DrawFreeCell(byte[] tiles, uint cell, byte[] px, int stride, int x, int y, bool dim)
    {
        var t = FreeLayer.Tile(cell);
        if (t < 0)
        {
            return;
        }

        for (var ly = 0; ly < 8; ly++)
        {
            for (var lx = 0; lx < 8; lx++)
            {
                var c = FreePixel(tiles, t, (cell & FreeLayer.HFlip) != 0 ? 7 - lx : lx, (cell & FreeLayer.VFlip) != 0 ? 7 - ly : ly);
                var o = ((y + ly) * stride + x + lx) * 4;
                if (c >> 24 < 128 || o < 0 || o + 3 >= px.Length)
                {
                    continue;
                }

                c = Game5(c);
                var (b, g, r) = ((byte)c, (byte)(c >> 8), (byte)(c >> 16));
                px[o] = dim ? (byte)((b + px[o]) / 2) : b;
                px[o + 1] = dim ? (byte)((g + px[o + 1]) / 2) : g;
                px[o + 2] = dim ? (byte)((r + px[o + 2]) / 2) : r;
            }
        }
    }

    /// <summary>A free tileset as a sheet, <paramref name="columns"/> tiles a row.</summary>
    public static Frame RenderFreeTileset(byte[] tiles, int columns)
    {
        var count = tiles.Length / 256;
        var rows = Math.Max(1, (count + columns - 1) / columns);
        var (w, h) = (columns * 8, rows * 8);
        var px = new byte[w * h * 4];
        for (var i = 0; i < px.Length; i += 4)
        {
            (px[i], px[i + 1], px[i + 2], px[i + 3]) = (0x30, 0x2C, 0x2A, 255);
        }

        for (var t = 0; t < count; t++)
        {
            DrawFreeCell(tiles, FreeLayer.Cell(t), px, w, t % columns * 8, t / columns * 8, false);
        }

        return new Frame(w, h, px);
    }

    public static void DrawCell(byte[] tiles, GbaColor[] palette, uint cell, byte[] px, int stride, int x, int y, bool dim)
    {
        var c = new MapCell(cell);
        if (c.Tile == 0 || (c.Tile + 1) * Gba4bpp.TileBytes > tiles.Length)
        {
            return;
        }

        for (var ly = 0; ly < 8; ly++)
        {
            for (var lx = 0; lx < 8; lx++)
            {
                var sx = c.HFlip ? 7 - lx : lx;
                var sy = c.VFlip ? 7 - ly : ly;
                var b = tiles[c.Tile * Gba4bpp.TileBytes + sy * 4 + sx / 2];
                var index = (sx & 1) == 0 ? b & 0x0F : b >> 4;
                if (index == 0)
                {
                    continue;
                }

                var colour = palette[Math.Min(palette.Length - 1, c.Bank * 16 + index)];
                var o = ((y + ly) * stride + x + lx) * 4;
                if (o < 0 || o + 3 >= px.Length)
                {
                    continue;
                }

                px[o] = dim ? (byte)((colour.B + px[o]) / 2) : colour.B;
                px[o + 1] = dim ? (byte)((colour.G + px[o + 1]) / 2) : colour.G;
                px[o + 2] = dim ? (byte)((colour.R + px[o + 2]) / 2) : colour.R;
            }
        }
    }

    /// <summary>The tileset as a sheet (16 tiles per row) drawn with one palette bank.</summary>
    public static Frame RenderTileset(byte[] tiles, GbaColor[] palette, int bank)
    {
        var count = tiles.Length / Gba4bpp.TileBytes;
        var rows = Math.Max(1, (count + 15) / 16);
        var w = 128;
        var h = rows * 8;
        var px = new byte[w * h * 4];
        for (var i = 0; i < px.Length; i += 4)
        {
            px[i] = 0x30;
            px[i + 1] = 0x2C;
            px[i + 2] = 0x2A;
            px[i + 3] = 255;
        }

        for (var t = 0; t < count; t++)
        {
            DrawCell(tiles, palette, (uint)(t | bank << 12), px, w, t % 16 * 8, t / 16 * 8, false);
        }

        return new Frame(w, h, px);
    }

    /// <summary>
    /// Where the map starts in its layers, in 8 px cells. A map smaller than the screen (15 × 10 tiles of 16 px) is
    /// centred: the engine puts its origin at (15 - tiles wide) × 8 px, and the game draws the room that far into a wider
    /// layer (a room 10 tiles wide: column 5 of a 30-cell layer). A layer without that room around it starts at 0.
    /// </summary>
    public static (int X, int Y) Origin(Area area, int layerWidth, int layerHeight)
    {
        var ox = Math.Max(0, 15 - area.Width / 2);
        var oy = Math.Max(0, 10 - area.Height / 2);
        return (layerWidth >= area.Width + ox ? ox : 0, layerHeight >= area.Height + oy ? oy : 0);
    }

    private static (int X, int Y) Origin(Area area, byte[] layerBlob)
    {
        var (w, h, _, _) = Shape(layerBlob);
        return Origin(area, w, h);
    }

    /// <summary>A layer blob's size in cells, where its cells start and their size: the engine's u16 or a .tm32's u32.</summary>
    public static (int Width, int Height, int Header, int CellBytes) Shape(byte[] layerBlob) => FreeLayer.Is(layerBlob)
        ? (BitConverter.ToInt32(layerBlob, 4), BitConverter.ToInt32(layerBlob, 8), FreeLayer.HeaderBytes, 4)
        : (BitConverter.ToInt32(layerBlob, 0), BitConverter.ToInt32(layerBlob, 4), MapLayer.HeaderBytes, 2);

    /// <summary>A cell of the map (map coordinates, 8 px) in one of its layers: <see cref="SetCell"/> past the origin.</summary>
    public static bool SetMapCell(Area area, byte[] layerBlob, int x, int y, uint value)
    {
        if (x < 0 || y < 0 || x >= area.Width || y >= area.Height)
        {
            return false;
        }

        var (ox, oy) = Origin(area, layerBlob);
        return SetCell(layerBlob, x + ox, y + oy, value);
    }

    public static uint GetMapCell(Area area, byte[] layerBlob, int x, int y)
    {
        if (x < 0 || y < 0 || x >= area.Width || y >= area.Height)
        {
            return 0;
        }

        var (ox, oy) = Origin(area, layerBlob);
        return GetCell(layerBlob, x + ox, y + oy);
    }

    /// <summary>Sets one cell of a layer blob (engine form) in place.</summary>
    public static bool SetCell(byte[] layerBlob, int x, int y, uint value)
    {
        var (width, height, header, size) = Shape(layerBlob);
        if (x < 0 || y < 0 || x >= width || y >= height)
        {
            return false;
        }

        var o = header + (y * width + x) * size;
        if (GetCell(layerBlob, x, y) == value)
        {
            return false;
        }

        for (var b = 0; b < size; b++)
        {
            layerBlob[o + b] = (byte)(value >> (8 * b));
        }

        return true;
    }

    public static uint GetCell(byte[] layerBlob, int x, int y)
    {
        var (width, height, header, size) = Shape(layerBlob);
        if (x < 0 || y < 0 || x >= width || y >= height)
        {
            return 0u;
        }

        var o = header + (y * width + x) * size;
        return size == 4 ? BitConverter.ToUInt32(layerBlob, o) : BitConverter.ToUInt16(layerBlob, o);
    }
}
