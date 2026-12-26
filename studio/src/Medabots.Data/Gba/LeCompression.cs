namespace Medabots.Data.Gba;

/// <summary>
/// The game's own compression, header "Le" + 3-byte size + 1 byte (src/engine/decompress.c, lz_decompress_bytes):
/// a flag byte gives four 2-bit commands, low bits first: 0 = copy (u16: distance &amp; 0xFFF + 5, count >> 12 + 3),
/// 1 = short copy (u8: distance &amp; 3 + 1, count >> 2 + 2), 2 = one literal, 3 = three literals.
/// </summary>
public static class LeCompression
{
    public static bool IsLe(ReadOnlySpan<byte> data, int at) => at + 6 <= data.Length && data[at] == (byte)'L' && data[at + 1] == (byte)'e';

    public static byte[] Decompress(ReadOnlySpan<byte> data, int at)
    {
        if (!IsLe(data, at))
        {
            throw new InvalidDataException($"No Le block at 0x{at:X}");
        }

        var size = data[at + 2] | data[at + 3] << 8 | data[at + 4] << 16;
        var output = new byte[size];
        var o = 0;
        var i = at + 6;
        while (o < size)
        {
            var flags = data[i++];
            for (var n = 0; n < 4 && o < size; n++, flags >>= 2)
            {
                switch (flags & 3)
                {
                    case 0:
                    {
                        var token = data[i] | data[i + 1] << 8;
                        i += 2;
                        var back = o - ((token & 0xFFF) + 5);
                        for (var c = (token >> 12) + 3; c > 0 && o < size; c--)
                        {
                            output[o++] = output[back++];
                        }

                        break;
                    }

                    case 1:
                    {
                        var token = data[i++];
                        var back = o - ((token & 3) + 1);
                        for (var c = (token >> 2) + 2; c > 0 && o < size; c--)
                        {
                            output[o++] = output[back++];
                        }

                        break;
                    }

                    case 2:
                        output[o++] = data[i++];
                        break;
                    default:
                        for (var c = 0; c < 3 && o < size; c++)
                        {
                            output[o++] = data[i++];
                        }

                        break;
                }
            }
        }

        return output;
    }

    /// <summary>Le or BIOS LZ77, whichever the data is (the game's loaders take both).</summary>
    public static byte[] Any(ReadOnlySpan<byte> data, int at) => IsLe(data, at) ? Decompress(data, at) : Lz77.Decompress(data, at);
}
