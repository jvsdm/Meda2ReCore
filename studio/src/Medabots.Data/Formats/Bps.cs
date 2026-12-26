namespace Medabots.Data.Formats;

/// <summary>
/// BPS patches (byuu's format, what hacks are distributed as): source size, target size, then actions — SourceRead
/// (same bytes at the same position), TargetRead (new bytes), SourceCopy / TargetCopy (copy from elsewhere) — and the
/// CRC32 of source, target and patch. This writer finds runs equal at the same offset and copies of moved data
/// (graphics that shift when a blob grows) from the source by hashing 16-byte blocks.
/// </summary>
public static class Bps
{
    private const int Block = 16;

    public static byte[] Create(byte[] source, byte[] target)
    {
        var index = new Dictionary<ulong, int>();
        for (var i = 0; i + Block <= source.Length; i += 4)
        {
            index.TryAdd(Key(source, i), i);
        }

        var patch = new MemoryStream();
        patch.Write("BPS1"u8);
        Number(patch, (ulong)source.Length);
        Number(patch, (ulong)target.Length);
        Number(patch, 0);                                   // no metadata
        int pos = 0, literalStart = -1, sourceRel = 0;

        void FlushLiteral()
        {
            if (literalStart < 0)
            {
                return;
            }

            Action(patch, 1, pos - literalStart);           // TargetRead
            patch.Write(target, literalStart, pos - literalStart);
            literalStart = -1;
        }

        while (pos < target.Length)
        {
            var same = 0;
            while (pos + same < target.Length && pos + same < source.Length && source[pos + same] == target[pos + same])
            {
                same++;
            }

            if (same >= 8)
            {
                FlushLiteral();
                Action(patch, 0, same);                     // SourceRead
                pos += same;
                continue;
            }

            if (pos + Block <= target.Length && index.TryGetValue(Key(target, pos), out var from))
            {
                var len = 0;
                while (pos + len < target.Length && from + len < source.Length && source[from + len] == target[pos + len])
                {
                    len++;
                }

                if (len >= Block)
                {
                    FlushLiteral();
                    Action(patch, 2, len);                  // SourceCopy
                    var delta = from - sourceRel;
                    Number(patch, (ulong)(Math.Abs(delta) << 1 | (delta < 0 ? 1 : 0)));
                    sourceRel = from + len;
                    pos += len;
                    continue;
                }
            }

            if (literalStart < 0)
            {
                literalStart = pos;
            }

            pos++;
        }

        FlushLiteral();
        var body = patch.ToArray();
        var tail = new MemoryStream();
        tail.Write(body);
        WriteCrc(tail, source);
        WriteCrc(tail, target);
        WriteCrc(tail, tail.ToArray());
        return tail.ToArray();
    }

    /// <summary>Applies a patch (to check the writer, and for "apply patch" in the Studio).</summary>
    public static byte[] Apply(byte[] source, byte[] patch)
    {
        if (patch.Length < 16 || patch[0] != 'B' || patch[1] != 'P' || patch[2] != 'S' || patch[3] != '1')
        {
            throw new InvalidDataException("Not a BPS patch.");
        }

        var p = 4;
        var sourceSize = (int)Read(patch, ref p);
        var targetSize = (int)Read(patch, ref p);
        var metadata = (int)Read(patch, ref p);
        p += metadata;
        if (sourceSize != source.Length)
        {
            throw new InvalidDataException("The patch is for another ROM (size differs).");
        }

        var target = new byte[targetSize];
        int outPos = 0, sourceRel = 0, targetRel = 0;
        var end = patch.Length - 12;
        while (p < end)
        {
            var data = Read(patch, ref p);
            var command = (int)(data & 3);
            var length = (int)(data >> 2) + 1;
            switch (command)
            {
                case 0:
                    Array.Copy(source, outPos, target, outPos, length);
                    break;
                case 1:
                    Array.Copy(patch, p, target, outPos, length);
                    p += length;
                    break;
                case 2:
                case 3:
                    var off = Read(patch, ref p);
                    var delta = (int)(off >> 1) * ((off & 1) != 0 ? -1 : 1);
                    if (command == 2)
                    {
                        sourceRel += delta;
                        Array.Copy(source, sourceRel, target, outPos, length);
                        sourceRel += length;
                    }
                    else
                    {
                        targetRel += delta;
                        for (var i = 0; i < length; i++)
                        {
                            target[outPos + i] = target[targetRel++];
                        }
                    }

                    break;
            }

            outPos += length;
        }

        if (Checksum.Crc32(target) != BitConverter.ToUInt32(patch, patch.Length - 8))
        {
            throw new InvalidDataException("The patched ROM does not match the patch's checksum.");
        }

        return target;
    }

    private static ulong Key(byte[] data, int at) => BitConverter.ToUInt64(data, at) ^ BitConverter.ToUInt64(data, at + 8) * 0x9E3779B97F4A7C15;

    private static void Action(Stream s, int command, int length) => Number(s, (ulong)((length - 1) << 2 | command));

    private static void Number(Stream s, ulong value)
    {
        while (true)
        {
            var x = (byte)(value & 0x7F);
            value >>= 7;
            if (value == 0)
            {
                s.WriteByte((byte)(0x80 | x));
                return;
            }

            s.WriteByte(x);
            value--;
        }
    }

    private static ulong Read(byte[] data, ref int p)
    {
        ulong value = 0, shift = 1;
        while (true)
        {
            var x = data[p++];
            value += (ulong)(x & 0x7F) * shift;
            if ((x & 0x80) != 0)
            {
                return value;
            }

            shift <<= 7;
            value += shift;
        }
    }

    private static void WriteCrc(Stream s, byte[] data)
    {
        var crc = Checksum.Crc32(data);
        s.Write(BitConverter.GetBytes(crc));
    }
}
