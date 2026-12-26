namespace Medabots.Data.Formats;

/// <summary>
/// IPS patches (the oldest format, what many patchers still take): "PATCH", records of a 3-byte offset, a 2-byte size
/// and the bytes (size 0: a run of one byte), "EOF", then the target's size when it is shorter than the source.
/// Offsets are 24 bits: a target past 16 MiB has no IPS. No checksum: the player must use the right ROM.
/// </summary>
public static class Ips
{
    public const int MaxSize = 1 << 24;
    private const int Eof = 0x454F46; // "EOF": a record cannot start there
    private const int MaxRecord = 0xFFFF;

    public static byte[] Create(byte[] source, byte[] target)
    {
        if (target.Length > MaxSize)
        {
            throw new InvalidOperationException($"The ROM is {target.Length} bytes: IPS reaches 16 MiB at most (use BPS or UPS).");
        }

        var patch = new MemoryStream();
        patch.Write("PATCH"u8);
        bool Differs(int i) => i >= source.Length || target[i] != source[i];
        var pos = 0;
        while (pos < target.Length)
        {
            if (!Differs(pos))
            {
                pos++;
                continue;
            }

            // a run of differences, joining gaps of up to 5 equal bytes (a new record costs 5)
            var start = pos == Eof ? pos - 1 : pos;
            var last = pos;
            for (var end = pos + 1; end < target.Length && end - start < MaxRecord; end++)
            {
                if (Differs(end))
                {
                    last = end;
                }
                else if (end - last > 5)
                {
                    break;
                }
            }

            var length = Math.Min(last + 1 - start, MaxRecord);
            Record(patch, start, target.AsSpan(start, length));
            pos = start + length;
        }

        patch.Write("EOF"u8);
        if (target.Length < source.Length)
        {
            Write24(patch, target.Length);
        }

        return patch.ToArray();
    }

    private static void Record(Stream s, int offset, ReadOnlySpan<byte> data)
    {
        // a long run of one byte goes as RLE
        if (data.Length >= 8 && data.IndexOfAnyExcept(data[0]) < 0)
        {
            Write24(s, offset);
            s.WriteByte(0);
            s.WriteByte(0);
            s.WriteByte((byte)(data.Length >> 8));
            s.WriteByte((byte)data.Length);
            s.WriteByte(data[0]);
            return;
        }

        Write24(s, offset);
        s.WriteByte((byte)(data.Length >> 8));
        s.WriteByte((byte)data.Length);
        s.Write(data);
    }

    private static void Write24(Stream s, int v)
    {
        s.WriteByte((byte)(v >> 16));
        s.WriteByte((byte)(v >> 8));
        s.WriteByte((byte)v);
    }

    public static byte[] Apply(byte[] source, byte[] patch)
    {
        if (patch.Length < 8 || !patch.AsSpan(0, 5).SequenceEqual("PATCH"u8))
        {
            throw new InvalidDataException("Not an IPS patch.");
        }

        var output = new List<byte>(source);
        var p = 5;
        while (true)
        {
            if (p + 3 > patch.Length)
            {
                throw new InvalidDataException("The IPS patch ends without EOF.");
            }

            var offset = (patch[p] << 16) | (patch[p + 1] << 8) | patch[p + 2];
            if (offset == Eof)
            {
                p += 3;
                break;
            }

            var size = (patch[p + 3] << 8) | patch[p + 4];
            p += 5;
            byte[] data;
            if (size == 0)
            {
                var run = (patch[p] << 8) | patch[p + 1];
                data = Enumerable.Repeat(patch[p + 2], run).ToArray();
                p += 3;
            }
            else
            {
                data = patch.AsSpan(p, size).ToArray();
                p += size;
            }

            while (output.Count < offset + data.Length)
            {
                output.Add(0);
            }

            for (var i = 0; i < data.Length; i++)
            {
                output[offset + i] = data[i];
            }
        }

        if (p + 3 <= patch.Length)
        {
            var size = (patch[p] << 16) | (patch[p + 1] << 8) | patch[p + 2];
            if (size < output.Count)
            {
                output.RemoveRange(size, output.Count - size);
            }
        }

        return [.. output];
    }
}
