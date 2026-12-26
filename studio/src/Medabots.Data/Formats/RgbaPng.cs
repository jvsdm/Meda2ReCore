using System.Buffers.Binary;
using System.IO.Compression;
using System.Text;

namespace Medabots.Data.Formats;

/// <summary>A picture in true colour: <see cref="Pixels"/> row by row, 0xAARRGGBB.</summary>
public sealed record RgbaImage(int Width, int Height, uint[] Pixels);

/// <summary>
/// Any PNG an artist saves (grey, RGB, palette, with or without alpha, 1 to 16 bits) read to true colour, and RGBA
/// written. Interlaced PNGs are refused with a message (rare in pixel art; re-save without interlace).
/// </summary>
public static class RgbaPng
{
    private static readonly byte[] Signature = [0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A];

    public static RgbaImage Read(ReadOnlySpan<byte> file)
    {
        if (file.Length < 8 || !file[..8].SequenceEqual(Signature))
        {
            throw new InvalidDataException("Not a PNG.");
        }

        int width = 0, height = 0, depth = 0, type = -1, interlace = 0;
        uint[] palette = [];
        int[]? keyColour = null;                       // tRNS of grey / RGB: the transparent colour
        using var idat = new MemoryStream();
        var pos = 8;
        while (pos + 8 <= file.Length)
        {
            var length = BinaryPrimitives.ReadInt32BigEndian(file[pos..]);
            var name = Encoding.ASCII.GetString(file.Slice(pos + 4, 4));
            var body = file.Slice(pos + 8, length);
            switch (name)
            {
                case "IHDR":
                    width = BinaryPrimitives.ReadInt32BigEndian(body);
                    height = BinaryPrimitives.ReadInt32BigEndian(body[4..]);
                    (depth, type, interlace) = (body[8], body[9], body[12]);
                    break;
                case "PLTE":
                    palette = new uint[length / 3];
                    for (var i = 0; i < palette.Length; i++)
                    {
                        palette[i] = 0xFF000000u | (uint)body[i * 3] << 16 | (uint)body[i * 3 + 1] << 8 | body[i * 3 + 2];
                    }

                    break;
                case "tRNS":
                    if (type == 3)
                    {
                        for (var i = 0; i < length && i < palette.Length; i++)
                        {
                            palette[i] = (palette[i] & 0xFFFFFF) | (uint)body[i] << 24;
                        }
                    }
                    else if (type == 0)
                    {
                        keyColour = [BinaryPrimitives.ReadUInt16BigEndian(body)];
                    }
                    else if (type == 2)
                    {
                        keyColour = [BinaryPrimitives.ReadUInt16BigEndian(body), BinaryPrimitives.ReadUInt16BigEndian(body[2..]), BinaryPrimitives.ReadUInt16BigEndian(body[4..])];
                    }

                    break;
                case "IDAT":
                    idat.Write(body);
                    break;
            }

            pos += 12 + length;
            if (name == "IEND")
            {
                break;
            }
        }

        if (width <= 0 || height <= 0)
        {
            throw new InvalidDataException("PNG without a header.");
        }

        if (interlace != 0)
        {
            throw new InvalidDataException("Interlaced PNG: save it again without interlace.");
        }

        var channels = type switch { 0 => 1, 2 => 3, 3 => 1, 4 => 2, 6 => 4, _ => throw new InvalidDataException($"PNG colour type {type}.") };
        var bitsPerPixel = channels * depth;
        var stride = (width * bitsPerPixel + 7) / 8;
        var bpp = Math.Max(1, bitsPerPixel / 8);
        idat.Position = 0;
        using var z = new ZLibStream(idat, CompressionMode.Decompress);
        var raw = new byte[(stride + 1) * height];
        z.ReadExactly(raw);

        var rows = new byte[stride * height];
        var prior = new byte[stride];
        for (var y = 0; y < height; y++)
        {
            var filter = raw[y * (stride + 1)];
            var line = rows.AsSpan(y * stride, stride);
            raw.AsSpan(y * (stride + 1) + 1, stride).CopyTo(line);
            for (var i = 0; i < stride; i++)
            {
                int a = i >= bpp ? line[i - bpp] : 0, b = prior[i], c = i >= bpp ? prior[i - bpp] : 0;
                line[i] += filter switch
                {
                    0 => 0,
                    1 => (byte)a,
                    2 => (byte)b,
                    3 => (byte)((a + b) / 2),
                    4 => (byte)Paeth(a, b, c),
                    _ => throw new InvalidDataException($"PNG filter {filter}."),
                };
            }

            line.CopyTo(prior);
        }

        var pixels = new uint[width * height];
        var max = (1 << depth) - 1;
        for (var y = 0; y < height; y++)
        {
            var line0 = y * stride;
            for (var x = 0; x < width; x++)
            {
                int Sample(int k)                       // channel k of pixel x, as it is stored
                {
                    var bit = (x * channels + k) * depth;
                    return depth switch
                    {
                        16 => rows[line0 + bit / 8] << 8 | rows[line0 + bit / 8 + 1],
                        8 => rows[line0 + bit / 8],
                        _ => rows[line0 + bit / 8] >> (8 - depth - bit % 8) & max,
                    };
                }

                byte Eight(int v) => (byte)(depth == 16 ? v >> 8 : v * 255 / max);
                uint argb;
                switch (type)
                {
                    case 3:
                        var index = Sample(0);
                        argb = index < palette.Length ? palette[index] : 0;
                        break;
                    case 0:
                    case 4:
                        var g = Sample(0);
                        var alpha = type == 4 ? Eight(Sample(1)) : keyColour is { } kg && kg[0] == g ? (byte)0 : (byte)255;
                        argb = (uint)alpha << 24 | (uint)Eight(g) * 0x010101u;
                        break;
                    default:
                        int r = Sample(0), gg = Sample(1), bb = Sample(2);
                        var al = type == 6 ? Eight(Sample(3)) : keyColour is { } k && k[0] == r && k[1] == gg && k[2] == bb ? (byte)0 : (byte)255;
                        argb = (uint)al << 24 | (uint)Eight(r) << 16 | (uint)Eight(gg) << 8 | Eight(bb);
                        break;
                }

                pixels[y * width + x] = argb;
            }
        }

        return new RgbaImage(width, height, pixels);
    }

    /// <summary>The picture as an 8-bit RGBA PNG.</summary>
    public static byte[] Write(RgbaImage image)
    {
        using var png = new MemoryStream();
        png.Write(Signature);
        var header = new byte[13];
        BinaryPrimitives.WriteInt32BigEndian(header, image.Width);
        BinaryPrimitives.WriteInt32BigEndian(header.AsSpan(4), image.Height);
        (header[8], header[9]) = (8, 6);
        Chunk(png, "IHDR", header);
        using (var data = new MemoryStream())
        {
            using (var z = new ZLibStream(data, CompressionLevel.Optimal, leaveOpen: true))
            {
                var line = new byte[1 + image.Width * 4];
                for (var y = 0; y < image.Height; y++)
                {
                    for (var x = 0; x < image.Width; x++)
                    {
                        var p = image.Pixels[y * image.Width + x];
                        (line[1 + x * 4], line[2 + x * 4], line[3 + x * 4], line[4 + x * 4]) = ((byte)(p >> 16), (byte)(p >> 8), (byte)p, (byte)(p >> 24));
                    }

                    z.Write(line);
                }
            }

            Chunk(png, "IDAT", data.ToArray());
        }

        Chunk(png, "IEND", []);
        return png.ToArray();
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
        BinaryPrimitives.WriteUInt32BigEndian(len, Crc(typed));
        s.Write(len);
    }

    private static uint Crc(byte[] data)
    {
        var crc = 0xFFFFFFFFu;
        foreach (var b in data)
        {
            crc ^= b;
            for (var k = 0; k < 8; k++)
            {
                crc = (crc & 1) != 0 ? 0xEDB88320u ^ (crc >> 1) : crc >> 1;
            }
        }

        return crc ^ 0xFFFFFFFFu;
    }
}
