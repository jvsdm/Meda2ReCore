using System.Text;
using Medabots.Data.Gba;

namespace Medabots.Data.Formats;

/// <summary>
/// JASC-PAL, the palette text format of pret projects (Paint Shop Pro; GIMP, Aseprite and Porymap read it).
/// Colours are 8-bit per channel in the file; the GBA keeps 5 bits, so a 5-bit colour written as c&lt;&lt;3 reads back exactly.
/// The GBA's spare bit 15 is not representable and is dropped (the original palettes are checked to have it clear).
/// </summary>
public static class JascPalette
{
    public static string Write(IReadOnlyList<GbaColor> colours)
    {
        var sb = new StringBuilder("JASC-PAL\r\n0100\r\n");
        sb.Append(colours.Count).Append("\r\n");
        foreach (var c in colours)
        {
            sb.Append(c.R).Append(' ').Append(c.G).Append(' ').Append(c.B).Append("\r\n");
        }

        return sb.ToString();
    }

    public static GbaColor[] Read(string text)
    {
        var lines = text.Split('\n', StringSplitOptions.TrimEntries | StringSplitOptions.RemoveEmptyEntries);
        if (lines.Length < 3 || lines[0] != "JASC-PAL")
        {
            throw new InvalidDataException("Not a JASC-PAL file.");
        }

        var count = int.Parse(lines[2]);
        var colours = new GbaColor[count];
        for (var i = 0; i < count; i++)
        {
            var p = lines[3 + i].Split(' ', StringSplitOptions.RemoveEmptyEntries).Select(int.Parse).ToArray();
            colours[i] = GbaColor.FromRgb(p[0], p[1], p[2]);
        }

        return colours;
    }
}
