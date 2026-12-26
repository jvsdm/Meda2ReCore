using Medabots.Data.Formats;
using Medabots.Data.Gba;

namespace Medabots.Data.Mods;

/// <summary>
/// A Meda2 ReCore mod bot's own pictures, piece by piece (Medabots-Native docs/MODS.md "Art"):
/// bots/&lt;key&gt;/art/&lt;part&gt;_&lt;n&gt;.png is piece n of the part, at the base piece's size, every pixel transparent
/// or one of the bot's 16 colours (the game compares them at 5 bits a channel).
/// </summary>
public static class ModBotArt
{
    public static readonly string[] Parts = ["head", "right_arm", "left_arm", "legs"];

    /// <param name="form">a piece of the bot's Medachange form (form_&lt;part&gt;_&lt;n&gt;.png)</param>
    public static string FileOf(string modRoot, string key, int kind, int piece, bool form = false) =>
        Path.Combine(modRoot, "bots", key, "art", $"{(form ? "form_" : "")}{Parts[kind]}_{piece}.png");

    /// <summary>The bot's own pictures as colour indices (W * H, row by row) by (part kind, piece).</summary>
    public static Dictionary<(int Kind, int Piece), byte[]> Load(string modRoot, string key, GbaColor[] palette, bool form = false)
    {
        var art = new Dictionary<(int Kind, int Piece), byte[]>();
        var dir = Path.Combine(modRoot, "bots", key, "art");
        if (!Directory.Exists(dir))
        {
            return art;
        }

        foreach (var f in Directory.EnumerateFiles(dir, "*.png"))
        {
            var stem = Path.GetFileNameWithoutExtension(f);
            if (stem.StartsWith("form_", StringComparison.Ordinal) != form)
            {
                continue;
            }

            stem = form ? stem[5..] : stem;
            var cut = stem.LastIndexOf('_');
            var kind = cut > 0 ? Array.IndexOf(Parts, stem[..cut]) : -1;
            if (kind < 0 || !int.TryParse(stem[(cut + 1)..], out var piece))
            {
                continue;
            }

            try
            {
                art[(kind, piece)] = Indices(RgbaPng.Read(File.ReadAllBytes(f)), palette);
            }
            catch (InvalidDataException)
            {
            }
        }

        return art;
    }

    // colour 0 for transparent, else the nearest of colours 1-15
    private static byte[] Indices(RgbaImage im, GbaColor[] palette)
    {
        var idx = new byte[im.Width * im.Height];
        for (var i = 0; i < idx.Length; i++)
        {
            var p = im.Pixels[i];
            if (p >> 24 < 128)
            {
                continue;
            }

            var (r, g, b) = ((int)(p >> 16) & 255, (int)(p >> 8) & 255, (int)p & 255);
            var best = 1;
            var bestD = int.MaxValue;
            for (var c = 1; c < 16; c++)
            {
                var d = (palette[c].R - r) * (palette[c].R - r) + (palette[c].G - g) * (palette[c].G - g) + (palette[c].B - b) * (palette[c].B - b);
                if (d < bestD)
                {
                    (best, bestD) = (c, d);
                }
            }

            idx[i] = (byte)best;
        }

        return idx;
    }

    /// <summary>
    /// A PNG made piece <paramref name="piece"/> of the part, in the bot's colours (each pixel the nearest; under half
    /// opaque, transparent). Null, or why it was not (another size, not a PNG).
    /// </summary>
    public static string? Import(string modRoot, string key, int kind, int piece, int w, int h, byte[] pngFile, GbaColor[] palette, bool form = false)
    {
        RgbaImage im;
        try
        {
            im = RgbaPng.Read(pngFile);
        }
        catch (InvalidDataException e)
        {
            return e.Message;
        }

        if (im.Width != w || im.Height != h)
        {
            return $"the piece is {w}x{h}; the picture is {im.Width}x{im.Height}";
        }

        var idx = Indices(im, palette);
        var px = idx.Select(i => i == 0 ? 0u : 0xFF000000u | (uint)palette[i].R << 16 | (uint)palette[i].G << 8 | palette[i].B).ToArray();
        var file = FileOf(modRoot, key, kind, piece, form);
        Directory.CreateDirectory(Path.GetDirectoryName(file)!);
        File.WriteAllBytes(file, RgbaPng.Write(new RgbaImage(w, h, px)));
        return null;
    }

    /// <summary>The piece back to the base's picture.</summary>
    public static void Remove(string modRoot, string key, int kind, int piece, bool form = false)
    {
        var file = FileOf(modRoot, key, kind, piece, form);
        if (File.Exists(file))
        {
            File.Delete(file);
        }
    }
}
