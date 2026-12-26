namespace Medabots.Data.Formats;

/// <summary>
/// UPS patches (byuu's format before BPS): "UPS1", the source and target sizes, then hunks — a skip (bytes that stay)
/// and the XOR of the bytes that change, ended by a 0 — and the CRC32 of source, target and patch. A UPS patch also
/// undoes itself (applied to the target it gives the source); this one is applied one way.
/// </summary>
public static class Ups
{
    public static byte[] Create(byte[] source, byte[] target)
    {
        var patch = new MemoryStream();
        patch.Write("UPS1"u8);
        Number(patch, (ulong)source.Length);
        Number(patch, (ulong)target.Length);
        byte At(byte[] d, int i) => i < d.Length ? d[i] : (byte)0;
        var length = Math.Max(source.Length, target.Length);
        int pos = 0, last = 0;
        while (pos < length)
        {
            if (At(source, pos) == At(target, pos))
            {
                pos++;
                continue;
            }

            Number(patch, (ulong)(pos - last));
            while (pos < length && At(source, pos) != At(target, pos))
            {
                patch.WriteByte((byte)(At(source, pos) ^ At(target, pos)));
                pos++;
            }

            patch.WriteByte(0);
            pos++; // the 0 stands for one byte that stays
            last = pos;
        }

        patch.Write(BitConverter.GetBytes(Checksum.Crc32(source)));
        patch.Write(BitConverter.GetBytes(Checksum.Crc32(target)));
        var body = patch.ToArray();
        patch.Write(BitConverter.GetBytes(Checksum.Crc32(body)));
        return patch.ToArray();
    }

    public static byte[] Apply(byte[] source, byte[] patch)
    {
        if (patch.Length < 16 || !patch.AsSpan(0, 4).SequenceEqual("UPS1"u8))
        {
            throw new InvalidDataException("Not a UPS patch.");
        }

        if (Checksum.Crc32(patch.AsSpan(0, patch.Length - 4)) != BitConverter.ToUInt32(patch, patch.Length - 4))
        {
            throw new InvalidDataException("The UPS patch is damaged (its checksum differs).");
        }

        if (Checksum.Crc32(source) != BitConverter.ToUInt32(patch, patch.Length - 12))
        {
            throw new InvalidDataException("The patch is for another ROM (its checksum differs).");
        }

        var p = 4;
        var sourceSize = (int)Read(patch, ref p);
        var targetSize = (int)Read(patch, ref p);
        if (sourceSize != source.Length)
        {
            throw new InvalidDataException("The patch is for another ROM (size differs).");
        }

        var output = new byte[Math.Max(sourceSize, targetSize)];
        source.CopyTo(output, 0);
        var pos = 0;
        var end = patch.Length - 12;
        while (p < end)
        {
            pos += (int)Read(patch, ref p);
            while (p < end)
            {
                var x = patch[p++];
                if (x == 0)
                {
                    pos++;
                    break;
                }

                output[pos++] ^= x;
            }
        }

        var target = output.AsSpan(0, targetSize).ToArray();
        if (Checksum.Crc32(target) != BitConverter.ToUInt32(patch, patch.Length - 8))
        {
            throw new InvalidDataException("The patched ROM's checksum differs: wrong source ROM or a damaged patch.");
        }

        return target;
    }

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

    private static ulong Read(byte[] patch, ref int p)
    {
        ulong value = 0, shift = 1;
        while (true)
        {
            var x = patch[p++];
            value += (ulong)(x & 0x7F) * shift;
            if ((x & 0x80) != 0)
            {
                return value;
            }

            shift <<= 7;
            value += shift;
        }
    }
}
