using System.Buffers.Binary;
using System.IO.Compression;
using System.Text;
using Medabots.Data.Gba;

namespace Medabots.Data.Formats;

/// <summary>
/// Indexed PNG (colour type 3, bit depth 4 or 8): the picture format of pret projects. The palette lives in PLTE, so
/// an artist edits the picture in any editor and the GBA indices survive. Writes 4-bit when every index is below 16.
/// </summary>
public sealed record IndexedImage(int Width, int Height, byte[] Pixels, GbaColor[] Palette);

public static class IndexedPng
{
    private static readonly byte[] Signature = [0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A];

    public static byte[] Write(IndexedImage image)
    {
        var depth = image.Palette.Length <= 16 && image.Pixels.All(p => p < 16) ? 4 : 8;
        var rowBytes = depth == 4 ? (image.Width + 1) / 2 : image.Width;
        var raw = new byte[(rowBytes + 1) * image.Height];
        for (var y = 0; y < image.Height; y++)
        {
            var o = y * (rowBytes + 1);                       // filter byte 0 (none)
            for (var x = 0; x < image.Width; x++)
            {
                var p = image.Pixels[y * image.Width + x];
                if (depth == 8)
                {
                    raw[o + 1 + x] = p;
                }
                else
                {
                    raw[o + 1 + x / 2] |= (byte)((x & 1) == 0 ? p << 4 : p);
                }
            }
        }

        using var png = new MemoryStream();
        png.Write(Signature);
        var ihdr = new byte[13];
        BinaryPrimitives.WriteInt32BigEndian(ihdr, image.Width);
        BinaryPrimitives.WriteInt32BigEndian(ihdr.AsSpan(4), image.Height);
        ihdr[8] = (byte)depth;
        ihdr[9] = 3;
        Chunk(png, "IHDR", ihdr);
        Chunk(png, "PLTE", image.Palette.SelectMany(c => new[] { c.R, c.G, c.B }).ToArray());
        using (var z = new MemoryStream())
        {
            using (var zs = new ZLibStream(z, CompressionLevel.SmallestSize, leaveOpen: true))
            {
                zs.Write(raw);
            }

            Chunk(png, "IDAT", z.ToArray());
        }

        Chunk(png, "IEND", []);
        return png.ToArray();
    }

    public static IndexedImage Read(ReadOnlySpan<byte> file)
    {
        if (!file[..8].SequenceEqual(Signature))
        {
            throw new InvalidDataException("Not a PNG.");
        }

        int width = 0, height = 0, depth = 0, type = -1;
        GbaColor[] palette = [];
        using var idat = new MemoryStream();
        var pos = 8;
        while (pos < file.Length)
        {
            var length = BinaryPrimitives.ReadInt32BigEndian(file[pos..]);
            var name = Encoding.ASCII.GetString(file.Slice(pos + 4, 4));
            var body = file.Slice(pos + 8, length);
            switch (name)
            {
                case "IHDR":
                    width = BinaryPrimitives.ReadInt32BigEndian(body);
                    height = BinaryPrimitives.ReadInt32BigEndian(body[4..]);
                    depth = body[8];
                    type = body[9];
                    if (body[12] != 0)
                    {
                        throw new InvalidDataException("Interlaced PNG is not supported.");
                    }

                    break;
                case "PLTE":
                    palette = new GbaColor[length / 3];
                    for (var i = 0; i < palette.Length; i++)
                    {
                        palette[i] = GbaColor.FromRgb(body[i * 3], body[i * 3 + 1], body[i * 3 + 2]);
                    }

                    break;
                case "IDAT":
                    idat.Write(body);
                    break;
            }

            pos += 12 + length;
        }

        if (type != 3 || depth is not (4 or 8))
        {
            throw new InvalidDataException("The picture must be an indexed PNG (4 or 8 bits per pixel).");
        }

        idat.Position = 0;
        using var zs = new ZLibStream(idat, CompressionMode.Decompress);
        using var rawStream = new MemoryStream();
        zs.CopyTo(rawStream);
        var raw = rawStream.ToArray();
        var rowBytes = depth == 4 ? (width + 1) / 2 : width;
        var pixels = new byte[width * height];
        var prev = new byte[rowBytes];
        for (var y = 0; y < height; y++)
        {
            var filter = raw[y * (rowBytes + 1)];
            var row = raw.AsSpan(y * (rowBytes + 1) + 1, rowBytes).ToArray();
            Unfilter(filter, row, prev, depth == 4 ? 1 : 1);
            for (var x = 0; x < width; x++)
            {
                pixels[y * width + x] = depth == 8 ? row[x] : (byte)((x & 1) == 0 ? row[x / 2] >> 4 : row[x / 2] & 0x0F);
            }

            prev = row;
        }

        return new IndexedImage(width, height, pixels, palette);
    }

    private static void Unfilter(byte filter, byte[] row, byte[] prev, int bpp)
    {
        for (var i = 0; i < row.Length; i++)
        {
            int a = i >= bpp ? row[i - bpp] : 0, b = prev[i], c = i >= bpp ? prev[i - bpp] : 0;
            row[i] = filter switch
            {
                0 => row[i],
                1 => (byte)(row[i] + a),
                2 => (byte)(row[i] + b),
                3 => (byte)(row[i] + (a + b) / 2),
                4 => (byte)(row[i] + Paeth(a, b, c)),
                _ => throw new InvalidDataException($"Unknown PNG filter {filter}."),
            };
        }
    }

    private static int Paeth(int a, int b, int c)
    {
        int p = a + b - c, pa = Math.Abs(p - a), pb = Math.Abs(p - b), pc = Math.Abs(p - c);
        return pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
    }

    private static void Chunk(Stream s, string name, byte[] body)
    {
        Span<byte> len = stackalloc byte[4];
        BinaryPrimitives.WriteInt32BigEndian(len, body.Length);
        s.Write(len);
        var typed = Encoding.ASCII.GetBytes(name).Concat(body).ToArray();
        s.Write(typed);
        BinaryPrimitives.WriteUInt32BigEndian(len, Checksum.Crc32(typed));
        s.Write(len);
    }
}
