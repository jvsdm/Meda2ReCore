namespace Medabots.Data.Gba;

/// <summary>
/// GBA BIOS LZ77 (type 0x10): 4-byte header (0x10, 24-bit decompressed size), then groups of a flag byte and 8
/// blocks, MSB first; flag bit 1 = back reference (2 bytes: length-3 in the high nibble, distance-1 in 12 bits).
/// </summary>
public static class Lz77
{
    public const byte Type = 0x10;

    /// <summary>Decompresses at <paramref name="offset"/>; <paramref name="consumed"/> = compressed bytes read (no padding).</summary>
    public static byte[] Decompress(ReadOnlySpan<byte> data, int offset, out int consumed)
    {
        if (data[offset] != Type)
        {
            throw new InvalidDataException($"Not LZ77 at 0x{offset:X} (type 0x{data[offset]:X2}).");
        }

        var size = data[offset + 1] | (data[offset + 2] << 8) | (data[offset + 3] << 16);
        var output = new byte[size];
        var src = offset + 4;
        var dst = 0;
        while (dst < size)
        {
            var flags = data[src++];
            for (var bit = 7; bit >= 0 && dst < size; bit--)
            {
                if ((flags & (1 << bit)) == 0)
                {
                    output[dst++] = data[src++];
                    continue;
                }

                var length = (data[src] >> 4) + 3;
                var distance = (((data[src] & 0x0F) << 8) | data[src + 1]) + 1;
                src += 2;
                if (distance > dst)
                {
                    throw new InvalidDataException($"LZ77 back reference before the start at 0x{offset:X}.");
                }

                for (var i = 0; i < length && dst < size; i++, dst++)
                {
                    output[dst] = output[dst - distance];
                }
            }
        }

        consumed = src - offset;
        return output;
    }

    public static byte[] Decompress(ReadOnlySpan<byte> data, int offset = 0) => Decompress(data, offset, out _);

    /// <summary>How a compressor picks among equally long matches.</summary>
    public enum MatchPreference { Nearest, Farthest }

    /// <summary>
    /// Greedy compressor (longest match first). <paramref name="minDistance"/> = 2 keeps the output safe for
    /// 16-bit VRAM writes (the BIOS VRAM routine cannot copy from distance 1). Output is padded to 4 bytes.
    /// </summary>
    public static byte[] Compress(ReadOnlySpan<byte> input, MatchPreference preference = MatchPreference.Nearest, int minDistance = 2, bool pad = true)
    {
        var output = new List<byte>(input.Length + input.Length / 8 + 8)
        {
            Type, (byte)input.Length, (byte)(input.Length >> 8), (byte)(input.Length >> 16)
        };
        var pos = 0;
        while (pos < input.Length)
        {
            var flagIndex = output.Count;
            output.Add(0);
            byte flags = 0;
            for (var bit = 7; bit >= 0 && pos < input.Length; bit--)
            {
                var (length, distance) = FindMatch(input, pos, preference, minDistance);
                if (length >= 3)
                {
                    flags |= (byte)(1 << bit);
                    output.Add((byte)(((length - 3) << 4) | ((distance - 1) >> 8)));
                    output.Add((byte)(distance - 1));
                    pos += length;
                }
                else
                {
                    output.Add(input[pos++]);
                }
            }

            output[flagIndex] = flags;
        }

        while (pad && output.Count % 4 != 0)
        {
            output.Add(0);
        }

        return output.ToArray();
    }

    private static (int Length, int Distance) FindMatch(ReadOnlySpan<byte> input, int pos, MatchPreference preference, int minDistance)
    {
        var maxLength = Math.Min(18, input.Length - pos);
        int bestLength = 0, bestDistance = 0;
        var maxDistance = Math.Min(4096, pos);
        for (var distance = minDistance; distance <= maxDistance; distance++)
        {
            var length = 0;
            while (length < maxLength && input[pos + length] == input[pos + length - distance])
            {
                length++;
            }

            var better = preference == MatchPreference.Nearest ? length > bestLength : length >= bestLength;
            if (better && length > 0)
            {
                bestLength = length;
                bestDistance = distance;
            }
        }

        return (bestLength, bestDistance);
    }
}
