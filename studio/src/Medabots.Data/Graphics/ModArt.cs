using Medabots.Data.Formats;
using Medabots.Data.Maps;

namespace Medabots.Data.Graphics;

/// <summary>
/// A Meda2 ReCore mod's field sheets and portraits (docs/MODS.md of the Native, "Field sheets" and "Portraits"):
/// sheets/NNN.png (192x24, 12 frames of 16x24; 336 and up are new sheets) and portraits/NNN.png (64x64 a face, 1 to 9
/// faces side by side; 176-254 are new characters). Read as the game reads them: 16 colours, an indexed picture's
/// index 0 transparent, else alpha under 128 transparent and up to 15 opaque colours, 5 bits a channel.
/// </summary>
public static class ModArt
{
    public const int GameSheets = 336, MaxSheet = 65534, GamePortraits = 176, MaxPortrait = 254;

    /// <summary>The number of a picture's file name (005.png, 1200.png), or -1: three digits at least, no leading zero past three.</summary>
    public static int NumberOf(string fileName, int max)
    {
        if (!fileName.EndsWith(".png", StringComparison.Ordinal))
        {
            return -1;
        }

        var d = fileName[..^4];
        if (d.Length < 3 || !d.All(char.IsAsciiDigit) || (d.Length > 3 && d[0] == '0') || !int.TryParse(d, out var n))
        {
            return -1;
        }

        return n <= max ? n : -1;
    }

    /// <summary>The file name of picture <paramref name="n"/>.</summary>
    public static string FileName(int n) => $"{n:D3}.png";

    /// <summary>The pictures of a folder by number (files with another name are left out).</summary>
    public static SortedDictionary<int, string> Files(string dir, int min, int max)
    {
        var found = new SortedDictionary<int, string>();
        if (!Directory.Exists(dir))
        {
            return found;
        }

        foreach (var f in Directory.EnumerateFiles(dir, "*.png"))
        {
            var n = NumberOf(Path.GetFileName(f), max);
            if (n >= min)
            {
                found[n] = f;
            }
        }

        return found;
    }

    /// <summary>
    /// The picture as BGRA, colours at 5 bits a channel and transparent pixels at alpha 0, as the game shows it; an
    /// error (the reason, as the game's check words it) when the game would refuse it.
    /// </summary>
    public static (MapRenderer.Frame? Frame, string? Error) Read(string path)
    {
        byte[] file;
        try
        {
            file = File.ReadAllBytes(path);
        }
        catch (IOException e)
        {
            return (null, e.Message);
        }

        try
        {
            var ix = IndexedPng.Read(file);
            var px = new byte[ix.Width * ix.Height * 4];
            for (var i = 0; i < ix.Pixels.Length; i++)
            {
                var v = ix.Pixels[i];
                if (v > 15)
                {
                    return (null, $"colour index {v} > 15 (up to 16 colours, 0 = transparent)");
                }

                if (v == 0)
                {
                    continue;
                }

                var c = ix.Palette[v];
                (px[i * 4], px[i * 4 + 1], px[i * 4 + 2], px[i * 4 + 3]) = ((byte)(c.B & 0xF8), (byte)(c.G & 0xF8), (byte)(c.R & 0xF8), 255);
            }

            return (new MapRenderer.Frame(ix.Width, ix.Height, px), null);
        }
        catch (Exception e) when (e is InvalidDataException or NotSupportedException or IndexOutOfRangeException or ArgumentException)
        {
            // not an indexed PNG of 4 or 8 bits: read as true colour
        }

        RgbaImage im;
        try
        {
            im = RgbaPng.Read(file);
        }
        catch (InvalidDataException e)
        {
            return (null, e.Message);
        }

        var bgra = new byte[im.Width * im.Height * 4];
        var colours = new HashSet<uint>();
        for (var i = 0; i < im.Pixels.Length; i++)
        {
            var p = im.Pixels[i];
            if (p >> 24 < 128)
            {
                continue;
            }

            byte r = (byte)((p >> 16) & 0xF8), g = (byte)((p >> 8) & 0xF8), b = (byte)(p & 0xF8);
            colours.Add((uint)(r << 16 | g << 8 | b));
            (bgra[i * 4], bgra[i * 4 + 1], bgra[i * 4 + 2], bgra[i * 4 + 3]) = (b, g, r, 255);
        }

        return colours.Count > 15
            ? (null, "more than 15 opaque colours (15 + transparent)")
            : (new MapRenderer.Frame(im.Width, im.Height, bgra), null);
    }

    /// <summary>Why a sheet's picture would be refused, or null.</summary>
    public static string? CheckSheet(MapRenderer.Frame f) =>
        f.Width == 192 && f.Height == 24 ? null : $"must be 192x24 (12 frames of 16x24), is {f.Width}x{f.Height}";

    /// <summary>Why a portrait's picture would be refused, or null.</summary>
    public static string? CheckPortrait(MapRenderer.Frame f) =>
        f.Height == 64 && f.Width % 64 == 0 && f.Width / 64 is >= 1 and <= 9
            ? null
            : $"must be 64 high and 64 a face wide, 1 to 9 faces (64-576), is {f.Width}x{f.Height}";

    /// <summary>A part of a picture (a frame of a sheet, a face of a portrait).</summary>
    public static MapRenderer.Frame Crop(MapRenderer.Frame f, int x, int y, int w, int h, bool mirror = false)
    {
        var px = new byte[w * h * 4];
        for (var yy = 0; yy < h; yy++)
        {
            for (var xx = 0; xx < w; xx++)
            {
                var sx = x + (mirror ? w - 1 - xx : xx);
                if (sx < f.Width && y + yy < f.Height)
                {
                    Array.Copy(f.Bgra, ((y + yy) * f.Width + sx) * 4, px, (yy * w + xx) * 4, 4);
                }
            }
        }

        return new MapRenderer.Frame(w, h, px);
    }

    /// <summary>
    /// The first free number for a new picture of a mod: past the game's (<paramref name="first"/>) and the mod's own.
    /// -1 when every number up to <paramref name="max"/> is taken.
    /// </summary>
    public static int NextFree(string dir, int first, int max)
    {
        var taken = Files(dir, first, max);
        for (var n = first; n <= max; n++)
        {
            if (!taken.ContainsKey(n) && n != 0xFF)
            {
                return n;
            }
        }

        return -1;
    }
}
