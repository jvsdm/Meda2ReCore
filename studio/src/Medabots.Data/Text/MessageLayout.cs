using Medabots.Data.Gba;
using Medabots.Data.Maps;
using Medabots.Data.Rom;

namespace Medabots.Data.Text;

/// <summary>The message font of the ROM: glyphs (8x16, two 4bpp tiles each), widths in pixels and the window palette.</summary>
public sealed class GameFont
{
    public required byte[] Glyphs { get; init; }
    public required byte[] Widths { get; init; }       // [code] = width in pixels
    public required GbaColor[] Palette { get; init; }

    /// <summary>gFontGlyphs, gFontWidths (u8[256][2], [0] = width), gTextWindowObjPalette. Rokusho US only for now (F6).</summary>
    public static GameFont? For(BaseGame game, ReadOnlySpan<byte> rom)
    {
        if (game.Id != "rokusho-us")
        {
            return null;
        }

        const int glyphs = 0x4C01C8, widths = 0x3B4C88, palette = 0x4C6998;
        var w = new byte[256];
        for (var i = 0; i < 256; i++)
        {
            w[i] = rom[widths + 2 * i];
        }

        return new GameFont { Glyphs = rom.Slice(glyphs, 0xF7 * 64).ToArray(), Widths = w, Palette = GbaColor.ReadPalette(rom[palette..], 16) };
    }
}

/// <summary>
/// Lays a message out as the game does (src/text/message.c): the box is 208 px wide with two lines; a word (up to and
/// with the space after it) that does not fit goes to the next line, and past the second line the game waits for A and
/// starts a new page; FD breaks the line, FC starts a new page.
/// </summary>
public static class MessageLayout
{
    public const int BoxWidth = 0xD0, LineHeight = 16, Lines = 2;

    public sealed record Glyph(byte Code, int X);

    public sealed class Page
    {
        public List<Glyph>[] Lines { get; } = [[], []];
        public bool Overflow { get; set; }               // the game broke this page by itself (the text did not fit)
    }

    public static List<Page> Layout(byte[] msg, GameFont font, string playerName = "Ikki")
    {
        var pages = new List<Page> { new() };
        int line = 0, pen = 0;
        var text = new List<byte>();
        var name = playerName.Select(c => TextCodec.Encode(c.ToString())[0]).ToArray();

        // expand the string variables and drop the codes that do not print
        var codes = new List<byte>();
        for (var i = 0; i < msg.Length;)
        {
            var b = msg[i];
            switch (b)
            {
                case 0xF7 or 0xFA:
                    i += 2;
                    break;
                case 0xF8 or 0xFE:
                    i++;
                    break;
                case 0xF9:
                    codes.AddRange(i + 1 < msg.Length && msg[i + 1] == 0 ? name : TextCodec.Encode("ITEM")[..^2]);
                    i += 2;
                    break;
                case 0xFB:
                    i += 4;
                    break;
                case 0xFF:
                    i = msg.Length;
                    break;
                default:
                    codes.Add(b);
                    i++;
                    break;
            }
        }

        void NewLine(bool byGame)
        {
            pen = 0;
            if (line == 0)
            {
                line = 1;
                return;
            }

            pages[^1].Overflow |= byGame;
            pages.Add(new Page());
            line = 0;
        }

        var p = 0;
        while (p < codes.Count)
        {
            var c = codes[p];
            if (c == 0xFD)
            {
                NewLine(false);
                p++;
                continue;
            }

            if (c == 0xFC)
            {
                pages.Add(new Page());
                (line, pen) = (0, 0);
                p++;
                continue;
            }

            // the word: this glyph, the next ones up to a code, and the space after it
            var width = font.Widths[c];
            var k = p + 1;
            while (k < codes.Count && codes[k] < 0xF8)
            {
                if (codes[k] == 0)
                {
                    width += font.Widths[0];
                    k++;
                    break;
                }

                width += font.Widths[codes[k]];
                k++;
            }

            if (pen + width > BoxWidth && pen > 0)
            {
                NewLine(true);
            }

            for (; p < k; p++)
            {
                pages[^1].Lines[line].Add(new Glyph(codes[p], pen));
                pen += font.Widths[codes[p]];
            }
        }

        return pages;
    }

    /// <summary>One page as BGRA pixels (208 x 32), the window's colours.</summary>
    public static MapRenderer.Frame Render(Page page, GameFont font)
    {
        int w = BoxWidth, h = LineHeight * Lines;
        var px = new byte[w * h * 4];
        var bg = font.Palette[1];
        for (var i = 0; i < w * h; i++)
        {
            (px[i * 4], px[i * 4 + 1], px[i * 4 + 2], px[i * 4 + 3]) = (bg.B, bg.G, bg.R, 255);
        }

        for (var l = 0; l < Lines; l++)
        {
            foreach (var g in page.Lines[l])
            {
                if (g.Code * 64 + 64 > font.Glyphs.Length)
                {
                    continue;
                }

                for (var y = 0; y < 16; y++)
                {
                    for (var x = 0; x < 8; x++)
                    {
                        var at = g.Code * 64 + (y / 8) * 32 + (y % 8) * 4 + x / 2;
                        var v = (font.Glyphs[at] >> (x % 2 * 4)) & 15;
                        var dx = g.X + x;
                        if (v <= 1 || dx >= w)
                        {
                            continue;
                        }

                        var c = font.Palette[v];
                        var o = ((l * LineHeight + y) * w + dx) * 4;
                        (px[o], px[o + 1], px[o + 2], px[o + 3]) = (c.B, c.G, c.R, 255);
                    }
                }
            }
        }

        return new MapRenderer.Frame(w, h, px);
    }
}
