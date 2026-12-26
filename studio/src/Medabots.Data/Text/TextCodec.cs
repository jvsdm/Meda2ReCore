using System.Globalization;
using System.Text;

namespace Medabots.Data.Text;

/// <summary>
/// A message of the game as text. Characters are glyphs of the font (<see cref="Maps.GameText.Encoding"/>); the control
/// codes of src/text/message.c are written as tags:
/// <code>
/// line break            FD          a real line break in the text (a break at the very end is &lt;br&gt;)
/// &lt;page&gt;                FC          wait for A / B and clear the box (the line break written after it is not FD)
/// &lt;wait n&gt;              F7 n        wait n frames (255 = print the rest at once)
/// &lt;pause n&gt;             FA n        wait n frames, A / B skips
/// &lt;font&gt;                F8          switch the alternate font on / off
/// &lt;var n&gt;               F9 n        print a string variable (0 = the player's name, 1-4 = item, part...)
/// &lt;portrait side set i&gt; FB s t i    show the speaker's portrait (set 255 = none)
/// &lt;skip&gt;                FE          ignored by the game
/// &lt;end n&gt;               FF n        end of message, mode n (mode 0 is implicit at the end of the text)
/// &lt;XX&gt;                  XX          any other byte, in hex
/// </code>
/// </summary>
public static class TextCodec
{
    private static readonly string Font = Maps.GameText.Encoding;
    private static readonly Dictionary<char, byte> ByChar = BuildByChar();

    private static Dictionary<char, byte> BuildByChar()
    {
        var d = new Dictionary<char, byte>();
        for (var i = 0; i < Font.Length; i++)
        {
            d.TryAdd(Font[i], (byte)i);           // the first one wins (0x00 is the space; 0x4F is a second space)
        }

        return d;
    }

    /// <summary>True when the game's font has a glyph for <paramref name="c"/>.</summary>
    public static bool InFont(char c) => ByChar.ContainsKey(c);

    /// <summary>How long the message at <paramref name="at"/> is (up to and including its FF mode).</summary>
    public static int Length(ReadOnlySpan<byte> data, int at)
    {
        var p = at;
        while (p < data.Length)
        {
            var b = data[p];
            p += b switch
            {
                0xF7 or 0xF9 or 0xFA => 2,
                0xFB => 4,
                0xFF => 2,
                _ => 1,
            };
            if (b == 0xFF)
            {
                return Math.Min(p, data.Length) - at;
            }
        }

        return data.Length - at;
    }

    public static string Decode(ReadOnlySpan<byte> span) => Decode(span.ToArray());

    public static string Decode(byte[] msg)
    {
        var sb = new StringBuilder();
        var i = 0;
        int Arg(int k) => i + k < msg.Length ? msg[i + k] : 0;
        while (i < msg.Length)
        {
            var b = msg[i];
            switch (b)
            {
                case 0xFD:
                    sb.Append('\n');
                    i++;
                    break;
                case 0xFC:
                    sb.Append("<page>\n");
                    i++;
                    break;
                case 0xF7:
                    sb.Append($"<wait {Arg(1)}>");
                    i += 2;
                    break;
                case 0xFA:
                    sb.Append($"<pause {Arg(1)}>");
                    i += 2;
                    break;
                case 0xF8:
                    sb.Append("<font>");
                    i++;
                    break;
                case 0xF9:
                    sb.Append($"<var {Arg(1)}>");
                    i += 2;
                    break;
                case 0xFB:
                    sb.Append($"<portrait {Arg(1)} {Arg(2)} {Arg(3)}>");
                    i += 4;
                    break;
                case 0xFE:
                    sb.Append("<skip>");
                    i++;
                    break;
                case 0xFF:
                    var mode = Arg(1);
                    if (i + 2 < msg.Length || mode != 0 || i + 1 >= msg.Length)
                    {
                        sb.Append(i + 1 < msg.Length ? $"<end {mode}>" : "<end>");
                    }

                    i += 2;
                    break;
                default:
                    if (b < Font.Length && ByChar[Font[b]] == b)
                    {
                        sb.Append(Font[b]);
                    }
                    else
                    {
                        sb.Append($"<{b:X2}>");
                    }

                    i++;
                    break;
            }
        }

        // a line break at the very end would vanish in a text file
        var n = 0;
        while (n < sb.Length && sb[sb.Length - 1 - n] == '\n' && !EndsWithPage(sb, sb.Length - 1 - n))
        {
            n++;
        }

        if (n > 0)
        {
            sb.Length -= n;
            sb.Append(string.Concat(Enumerable.Repeat("<br>", n)));
        }

        return sb.ToString();
    }

    private static bool EndsWithPage(StringBuilder sb, int newlineAt) =>
        newlineAt >= 6 && sb.ToString(newlineAt - 6, 6) == "<page>";

    /// <summary>Text → bytes. Unless the text ends with an &lt;end n&gt;, FF 00 closes it.</summary>
    public static byte[] Encode(string text, string where = "")
    {
        text = text.Replace("\r", "");
        var o = new List<byte>();
        var ended = false;
        for (var i = 0; i < text.Length; i++)
        {
            var c = text[i];
            ended = false;
            if (c == '\n')
            {
                o.Add(0xFD);
                continue;
            }

            if (c != '<')
            {
                if (!ByChar.TryGetValue(c, out var g))
                {
                    throw new FormatException($"{where}: '{c}' is not in the game's font");
                }

                o.Add(g);
                continue;
            }

            var close = text.IndexOf('>', i);
            if (close < 0)
            {
                throw new FormatException($"{where}: '<' without '>'");
            }

            var tag = text[(i + 1)..close].Trim();
            i = close;
            var parts = tag.Split(' ', StringSplitOptions.RemoveEmptyEntries);
            int N(int k) => parts.Length > k && int.TryParse(parts[k], NumberStyles.Integer, CultureInfo.InvariantCulture, out var v) && v is >= 0 and <= 255
                ? v : throw new FormatException($"{where}: <{tag}> needs a number 0-255 at {k}");
            switch (parts.Length == 0 ? "" : parts[0])
            {
                case "br":
                    o.Add(0xFD);
                    break;
                case "page":
                    o.Add(0xFC);
                    if (i + 1 < text.Length && text[i + 1] == '\n')
                    {
                        i++;
                    }

                    break;
                case "wait":
                    o.AddRange([0xF7, (byte)N(1)]);
                    break;
                case "pause":
                    o.AddRange([0xFA, (byte)N(1)]);
                    break;
                case "font":
                    o.Add(0xF8);
                    break;
                case "var":
                    o.AddRange([0xF9, (byte)N(1)]);
                    break;
                case "portrait":
                    o.AddRange([0xFB, (byte)N(1), (byte)N(2), (byte)N(3)]);
                    break;
                case "skip":
                    o.Add(0xFE);
                    break;
                case "end":
                    if (parts.Length == 1)
                    {
                        o.Add(0xFF);                  // a lone FF: the last byte of the data
                    }
                    else
                    {
                        o.AddRange([0xFF, (byte)N(1)]);
                    }

                    ended = true;
                    break;
                default:
                    if (tag.Length == 2 && byte.TryParse(tag, NumberStyles.HexNumber, CultureInfo.InvariantCulture, out var raw))
                    {
                        o.Add(raw);
                        break;
                    }

                    throw new FormatException($"{where}: unknown tag <{tag}>");
            }
        }

        if (!ended)
        {
            o.AddRange([0xFF, 0x00]);
        }

        return [.. o];
    }
}
