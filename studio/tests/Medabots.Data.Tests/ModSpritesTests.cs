using System.Text.Json.Nodes;
using Medabots.Data.Formats;
using Medabots.Data.Gba;
using Medabots.Data.Graphics;
using Medabots.Data.Maps;
using Medabots.Data.Mods;
using Medabots.Data.Rom;

namespace Medabots.Data.Tests;

/// <summary>
/// A Meda2 ReCore mod's field sheets and portraits: the pictures read as the game reads them, a map's sheet list names
/// any sheet ({"sheet": N}, written and read back), the mod's sheets drawn in place of the game's or as new ones.
/// Over the remake's mod and the original ROM when they are there (as NativeModTests); passes without them.
/// </summary>
public class ModSpritesTests
{
    private static readonly string M1Core = Environment.GetEnvironmentVariable("MEDABOTS_MOD_M1CORE")
        ?? @"D:\claude-brain\Medabots\build\scratch\native_mods\build_native\mods\m1core";

    private static readonly string Rom = Environment.GetEnvironmentVariable("MEDABOTS_ROM_US")
        ?? @"D:\claude-brain\Medabots-Native\baserom.gba";

    private static string TempDir()
    {
        var d = Path.Combine(Path.GetTempPath(), "mbstudio-art-" + Guid.NewGuid().ToString("N")[..8]);
        Directory.CreateDirectory(d);
        return d;
    }

    private static void Solid(string path, int w, int h, uint argb) =>
        File.WriteAllBytes(path, RgbaPng.Write(new RgbaImage(w, h, Enumerable.Repeat(argb, w * h).ToArray())));

    [Fact]
    public void File_names_are_numbers_as_the_game_reads_them()
    {
        Assert.Equal(5, ModArt.NumberOf("005.png", ModArt.MaxSheet));
        Assert.Equal(1200, ModArt.NumberOf("1200.png", ModArt.MaxSheet));
        Assert.Equal(-1, ModArt.NumberOf("5.png", ModArt.MaxSheet));
        Assert.Equal(-1, ModArt.NumberOf("0400.png", ModArt.MaxSheet));
        Assert.Equal(-1, ModArt.NumberOf("65535.png", ModArt.MaxSheet));
        Assert.Equal(-1, ModArt.NumberOf("255.png", ModArt.MaxPortrait));
        Assert.Equal(-1, ModArt.NumberOf("hero.png", ModArt.MaxSheet));
    }

    [Fact]
    public void Pictures_read_as_the_game_reads_them()
    {
        var dir = TempDir();
        try
        {
            // indexed: index 0 is transparent whatever its colour; colours at 5 bits a channel
            var pal = Enumerable.Range(0, 16).Select(i => GbaColor.FromRgb(i * 16, 255 - i * 9, 100)).ToArray();
            var ix = new IndexedImage(192, 24, [.. Enumerable.Range(0, 192 * 24).Select(i => (byte)(i % 16))], pal);
            File.WriteAllBytes(Path.Combine(dir, "a.png"), IndexedPng.Write(ix));
            var (f, err) = ModArt.Read(Path.Combine(dir, "a.png"));
            Assert.Null(err);
            Assert.Null(ModArt.CheckSheet(f!));
            Assert.Equal(0, f!.Bgra[3]);                       // pixel 0: index 0
            Assert.Equal(255, f.Bgra[7]);                      // pixel 1: index 1, opaque
            Assert.Equal(pal[1].R, f.Bgra[6]);

            // true colour: 15 opaque colours and transparent go in; a 16th opaque one is refused
            var px = Enumerable.Range(0, 64 * 64).Select(i => i % 16 == 0 ? 0u : 0xFF000000u | (uint)(i % 16) << 19).ToArray();
            File.WriteAllBytes(Path.Combine(dir, "p.png"), RgbaPng.Write(new RgbaImage(64, 64, px)));
            (f, err) = ModArt.Read(Path.Combine(dir, "p.png"));
            Assert.Null(err);
            Assert.Null(ModArt.CheckPortrait(f!));
            px[0] = 0xFF00FF00;
            File.WriteAllBytes(Path.Combine(dir, "p16.png"), RgbaPng.Write(new RgbaImage(64, 64, px)));
            Assert.Contains("more than 15 opaque colours", ModArt.Read(Path.Combine(dir, "p16.png")).Error);

            Solid(Path.Combine(dir, "wide.png"), 640, 64, 0xFF102030);
            Assert.Contains("1 to 9 faces", ModArt.CheckPortrait(ModArt.Read(Path.Combine(dir, "wide.png")).Frame!));
            Assert.Contains("must be 192x24", ModArt.CheckSheet(ModArt.Read(Path.Combine(dir, "p.png")).Frame!));

            Directory.CreateDirectory(Path.Combine(dir, "sheets"));
            Solid(Path.Combine(dir, "sheets", "336.png"), 192, 24, 0xFFFF0000);
            Assert.Equal(337, ModArt.NextFree(Path.Combine(dir, "sheets"), ModArt.GameSheets, ModArt.MaxSheet));
        }
        finally
        {
            Directory.Delete(dir, true);
        }
    }

    [Fact]
    public void A_maps_sheet_list_names_any_sheet_and_reads_back()
    {
        if (!File.Exists(Path.Combine(M1Core, "manifest.json")))
        {
            return;
        }

        var dir = TempDir();
        try
        {
            NativeMod.Open(M1Core, null).WriteAllMaps(dir);
            var mod = NativeMod.Open(dir, null);
            var a = mod.Areas.Areas[2];
            var before = MapEditing.SheetSlots(a.Owners.TryGetValue(AreaDataKind.SpriteSheets, out var o) ? mod.Areas.Areas[o] : a);
            Assert.All(before, c => Assert.True(c < MapEditing.WideCode));

            // a sheet the list has already: its slot; a game sheet 1-191: its byte; a new one: {"sheet": N}
            if (before.FindIndex(c => c is >= 1 and <= 0xBF) is var had and >= 0)
            {
                Assert.Equal(had, MapEditing.UseSheet(mod.Areas, a, before[had], true));
            }

            Assert.Throws<InvalidOperationException>(() => MapEditing.UseSheet(mod.Areas, a, 400, wideAllowed: false));
            var slot = MapEditing.UseSheet(mod.Areas, a, 400, true);
            Assert.Equal(before.Count, slot);
            Assert.Equal(MapEditing.WideCode + 400, MapEditing.SheetSlots(a)[slot]);
            Assert.Equal(1, a.SpriteSheets![slot]);
            Assert.Equal(0xFF, a.SpriteSheets[slot + 1]);

            mod.Save([2], []);
            var json = JsonNode.Parse(File.ReadAllText(Path.Combine(dir, "maps", "area_002", "sprites.json")))!;
            Assert.Null(json["hex"]);
            Assert.Equal(400, (int)json["sprites"]![slot]!["sheet"]!);

            var back = NativeMod.Open(dir, null).Areas.Areas[2];
            Assert.Equal(MapEditing.SheetSlots(a), MapEditing.SheetSlots(back));

            // the field loads 14 sheets at most
            for (var n = 401; MapEditing.SheetSlots(a).Count < MapEditing.MaxSheetSlots; n++)
            {
                MapEditing.UseSheet(mod.Areas, a, n, true);
            }

            Assert.Throws<InvalidOperationException>(() => MapEditing.UseSheet(mod.Areas, a, 999, true));
            Assert.Throws<ArgumentOutOfRangeException>(() => MapEditing.UseSheet(mod.Areas, a, 255, true));
        }
        finally
        {
            Directory.Delete(dir, true);
        }
    }

    [Fact]
    public void The_mods_sheets_are_drawn()
    {
        if (!File.Exists(Rom))
        {
            return;
        }

        var rom = File.ReadAllBytes(Rom);
        if (RomIdentity.Read(rom).Base is not { } game || FieldSprites.For(game, rom) is not { } sprites)
        {
            return;
        }

        var dir = TempDir();
        try
        {
            var game1 = sprites.Frame(1, 1);
            Solid(Path.Combine(dir, "001.png"), 192, 24, 0xFF0000F8);     // replaces sheet 1: blue
            Solid(Path.Combine(dir, "400.png"), 192, 24, 0xFFF80000);     // a new one: red
            Solid(Path.Combine(dir, "401.png"), 100, 24, 0xFFF80000);     // the game would refuse it
            var refused = sprites.AddModSheets(dir);
            Assert.Single(refused);
            Assert.Contains("401.png", refused[0]);
            Assert.NotEqual(game1, sprites.Frame(1, 1));
            Assert.Equal(0xF8, sprites.Frame(1, 1)![0]);                   // B of BGRA
            Assert.Equal(0xF8, sprites.Frame(400, 2)![2]);                 // R of BGRA, the side frame mirrored
            Assert.Null(sprites.Frame(401, 1));
            Assert.Equal(400, sprites.ResolveSlot(MapEditing.WideCode + 400));
            Assert.Equal(5, sprites.ResolveSlot(5));
        }
        finally
        {
            Directory.Delete(dir, true);
        }
    }
}
