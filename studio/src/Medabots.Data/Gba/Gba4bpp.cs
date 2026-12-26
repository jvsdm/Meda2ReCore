namespace Medabots.Data.Gba;

/// <summary>4bpp tiles (8x8, 32 bytes, low nibble = left pixel) and the colour formats around them.</summary>
public static class Gba4bpp
{
    public const int TileBytes = 32;

    /// <summary>Tiles laid out <paramref name="tilesPerRow"/> wide → one palette index per pixel, row by row.</summary>
    public static byte[] ToPixels(ReadOnlySpan<byte> tiles, int tilesPerRow, out int width, out int height)
    {
        var count = tiles.Length / TileBytes;
        var rows = (count + tilesPerRow - 1) / tilesPerRow;
        width = tilesPerRow * 8;
        height = Math.Max(1, rows) * 8;
        var pixels = new byte[width * height];
        for (var t = 0; t < count; t++)
        {
            int ox = t % tilesPerRow * 8, oy = t / tilesPerRow * 8;
            for (var i = 0; i < 64; i++)
            {
                var b = tiles[t * TileBytes + i / 2];
                pixels[(oy + i / 8) * width + ox + i % 8] = (byte)((i & 1) == 0 ? b & 0x0F : b >> 4);
            }
        }

        return pixels;
    }

    /// <summary>The inverse of <see cref="ToPixels"/>: <paramref name="tileCount"/> tiles read from the picture.</summary>
    public static byte[] FromPixels(ReadOnlySpan<byte> pixels, int width, int tileCount)
    {
        var tilesPerRow = width / 8;
        var tiles = new byte[tileCount * TileBytes];
        for (var t = 0; t < tileCount; t++)
        {
            int ox = t % tilesPerRow * 8, oy = t / tilesPerRow * 8;
            for (var i = 0; i < 64; i++)
            {
                var v = pixels[(oy + i / 8) * width + ox + i % 8] & 0x0F;
                tiles[t * TileBytes + i / 2] |= (byte)((i & 1) == 0 ? v : v << 4);
            }
        }

        return tiles;
    }
}

/// <summary>A colour as the GBA stores it: 15 bits, 5 per channel (bit 15 kept, some ROMs set it).</summary>
public readonly record struct GbaColor(ushort Raw)
{
    public byte R => (byte)((Raw & 31) << 3);
    public byte G => (byte)((Raw >> 5 & 31) << 3);
    public byte B => (byte)((Raw >> 10 & 31) << 3);

    public static GbaColor FromRgb(int r, int g, int b) => new((ushort)((r >> 3) | (g >> 3) << 5 | (b >> 3) << 10));

    public static GbaColor[] ReadPalette(ReadOnlySpan<byte> data, int colours)
    {
        var result = new GbaColor[colours];
        for (var i = 0; i < colours; i++)
        {
            result[i] = new GbaColor((ushort)(data[i * 2] | data[i * 2 + 1] << 8));
        }

        return result;
    }

    public static byte[] WritePalette(IReadOnlyList<GbaColor> colours)
    {
        var data = new byte[colours.Count * 2];
        for (var i = 0; i < colours.Count; i++)
        {
            data[i * 2] = (byte)colours[i].Raw;
            data[i * 2 + 1] = (byte)(colours[i].Raw >> 8);
        }

        return data;
    }
}
