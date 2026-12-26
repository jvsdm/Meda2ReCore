using System.Buffers.Binary;
using Medabots.Data.Formats;
using Medabots.Data.Gba;

namespace Medabots.Data.Mods;

/// <summary>
/// The pictures of a mod's Medals: medals/NNN_F.png (form F 0-4, 64x64: 0 as found, 1-4 the form each level of
/// "forms" gives) and medals/NNN_icon.png (16x16, only the game's Medal icon colours). The game's: gMedalSpriteGfx[30][5]
/// ("Le" 64x64; a form the game never drew points at the filler, the one of [29][4]) drawn with gCommonObjPalette, and
/// gMedalIconTiles (0x80 bytes a Medal) with gMedalsListBgPalette's bank 6. Rokusho US addresses.
/// </summary>
public static class ModMedalPictures
{
    private const int Gba = 0x08000000, SpriteGfxAt = 0x3AC494, ObjPaletteAt = 0x4E2E98, IconTilesAt = 0x4C21BC,
        IconPaletteAt = 0x4F2BA0 + 32 * 6;
    public const int Forms = 5, Size = 64, IconSize = 16;

    private static int Pointer(ReadOnlySpan<byte> rom, int id, int form) =>
        BinaryPrimitives.ReadInt32LittleEndian(rom[(SpriteGfxAt + 4 * (id * Forms + form))..]);

    /// <summary>Whether the game draws form f of Medal id.</summary>
    public static bool GameHasForm(ReadOnlySpan<byte> rom, int id, int form) =>
        Pointer(rom, id, form) != Pointer(rom, ModMedals.Count - 1, Forms - 1);

    public static GbaColor[] IconPalette(ReadOnlySpan<byte> rom) => GbaColor.ReadPalette(rom[IconPaletteAt..], 16);

    /// <summary>The game's form f of Medal id (index 0 transparent), or null when the game has none.</summary>
    public static IndexedImage? GameForm(byte[] rom, int id, int form)
    {
        if (!GameHasForm(rom, id, form))
        {
            return null;
        }

        var tiles = LeCompression.Any(rom, Pointer(rom, id, form) - Gba);
        var px = Gba4bpp.ToPixels(tiles.AsSpan(0, Math.Min(tiles.Length, 64 * 32)), 8, out _, out _);
        return new IndexedImage(Size, Size, px, GbaColor.ReadPalette(rom.AsSpan(ObjPaletteAt), 16));
    }

    public static IndexedImage GameIcon(byte[] rom, int id) =>
        new(IconSize, IconSize, Gba4bpp.ToPixels(rom.AsSpan(IconTilesAt + 0x80 * id, 0x80), 2, out _, out _), IconPalette(rom));

    public static string FormFile(string modRoot, int id, int form) => Path.Combine(ModMedals.Dir(modRoot), $"{id:D3}_{form}.png");

    public static string IconFile(string modRoot, int id) => Path.Combine(ModMedals.Dir(modRoot), $"{id:D3}_icon.png");

    /// <summary>The Medals with a picture in the mod.</summary>
    public static IEnumerable<int> Ids(string modRoot) =>
        !Directory.Exists(ModMedals.Dir(modRoot)) ? [] : Directory.EnumerateFiles(ModMedals.Dir(modRoot), "*.png")
            .Select(f => Name(Path.GetFileName(f), out var id) >= -1 ? id : -1).Where(id => id is >= 0 and < ModMedals.Count).Distinct();

    /// <summary>"006_2.png" form 2, "006_icon.png" -1; -2 not a picture's name.</summary>
    public static int Name(string file, out int id)
    {
        id = -1;
        if (file.Length < 8 || !file[..3].All(char.IsAsciiDigit) || file[3] != '_')
        {
            return -2;
        }

        id = int.Parse(file[..3]);
        var tail = file[4..];
        return tail == "icon.png" ? -1 : tail.Length == 5 && tail[0] is >= '0' and <= '4' && tail[1..] == ".png" ? tail[0] - '0' : -2;
    }

    /// <summary>
    /// What Meda2 ReCore refuses in a picture (its words), or null: the size, more than 15 colours and transparent.
    /// An icon in the game icons' colours is drawn as the game's; with colours of its own (OwnColours) Meda2 ReCore
    /// draws it in them.
    /// </summary>
    public static string? Check(ReadOnlySpan<byte> png, bool icon, ReadOnlySpan<byte> rom)
    {
        var size = icon ? IconSize : Size;
        var colours = new List<uint>();
        int w, h;
        try
        {
            var ix = IndexedPng.Read(png); // indexed: index 0 transparent, 1-15 the colours
            (w, h) = (ix.Width, ix.Height);
            if (w == size && h == size)
            {
                if (ix.Pixels.Max() is var top and > 15)
                {
                    return $"colour index {top} > 15 (up to 16 colours, 0 = transparent)";
                }

                colours.AddRange(ix.Pixels.Where(p => p > 0).Distinct().Select(p => Rgb(ix.Palette[p])));
            }
        }
        catch (Exception)
        {
            var im = RgbaPng.Read(png);
            (w, h) = (im.Width, im.Height);
            colours.AddRange(im.Pixels.Where(p => p >> 24 >= 128).Select(p => p & 0xF8F8F8).Distinct());
            if (w == size && h == size && colours.Count > 15)
            {
                return "more than 15 opaque colours (15 + transparent)";
            }
        }

        if (w != size || h != size)
        {
            return $"must be {size}x{size}, is {w}x{h}";
        }

        return null;
    }

    /// <summary>An icon with a colour that is not one of the game icons' (Meda2 ReCore then draws it in its own).</summary>
    public static bool OwnColours(ReadOnlySpan<byte> png, ReadOnlySpan<byte> rom)
    {
        var game = IconPalette(rom).Skip(1).Select(Rgb).ToHashSet();
        try
        {
            var ix = IndexedPng.Read(png);
            return ix.Pixels.Where(p => p > 0).Distinct().Any(p => !game.Contains(Rgb(ix.Palette[p])));
        }
        catch (Exception)
        {
            return RgbaPng.Read(png).Pixels.Where(p => p >> 24 >= 128).Any(p => !game.Contains(p & 0xF8F8F8));
        }
    }

    private static uint Rgb(GbaColor c) => (uint)(c.R << 16 | c.G << 8 | c.B);

    /// <summary>The new Medals (030 on) with a picture in the mod.</summary>
    public static IEnumerable<int> NewIds(string modRoot) =>
        !Directory.Exists(ModMedals.Dir(modRoot)) ? [] : Directory.EnumerateFiles(ModMedals.Dir(modRoot), "*.png")
            .Select(f => Name(Path.GetFileName(f), out var id) >= -1 ? id : -1).Where(id => id is >= ModMedals.Count and < ModMedals.MaxId).Distinct();

    /// <summary>
    /// A new Medal's missing picture, in Meda2 ReCore's words, or null: without a "like" its form 0 and icon; then every
    /// form it reaches that neither the mod nor its "like" draws.
    /// </summary>
    public static string? MissingNew(string modRoot, ReadOnlySpan<byte> rom, int id, int? like, int[] forms)
    {
        if (like is null && (!File.Exists(FormFile(modRoot, id, 0)) || !File.Exists(IconFile(modRoot, id))))
        {
            return $"medals/{id:D3}: a new Medal without \"like\" needs medals/{id:D3}_0.png and medals/{id:D3}_icon.png";
        }

        for (var f = 0; f < 4; f++)
        {
            if (forms[f] > 0 && !File.Exists(FormFile(modRoot, id, f + 1)) && (like is not { } k || !GameHasForm(rom, k, f + 1)))
            {
                return $"medals/{id:D3}: form {f + 1} (level {forms[f]}) has no picture: the game has none, give medals/{id:D3}_{f + 1}.png";
            }
        }

        return null;
    }

    /// <summary>
    /// A form the Medal reaches (its levels) that neither the game nor the mod draws, in Meda2 ReCore's words; null: none.
    /// </summary>
    public static string? MissingForm(string modRoot, ReadOnlySpan<byte> rom, int id, int[] forms)
    {
        for (var f = 0; f < 4; f++)
        {
            if (forms[f] > 0 && !File.Exists(FormFile(modRoot, id, f + 1)) && !GameHasForm(rom, id, f + 1))
            {
                return $"medals/{id:D3}: form {f + 1} (level {forms[f]}) has no picture: the game has none, give medals/{id:D3}_{f + 1}.png";
            }
        }

        return null;
    }
}
