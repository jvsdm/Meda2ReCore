using Medabots.Data.Graphics;
using Medabots.Data.Maps;
using Medabots.Data.Mods;
using Medabots.Data.Rom;

namespace Medabots.Data.Tests;

/// <summary>
/// A Meda2 ReCore mod's songs (music/NNN.ogg) as the engine names and reads them, and the game's pictures given to a
/// mod as its own files (a sheet's and a portrait's PNG read back as the game reads a mod's, the same pixels).
/// </summary>
public class ModMusicTests
{
    private static byte[]? RokushoUs()
    {
        var path = Path.Combine(Environment.GetEnvironmentVariable("MEDABOTS_ROMS") ?? @"D:\claude-brain\Medabots", "Medabots - Rokusho (USA).gba");
        return File.Exists(path) ? File.ReadAllBytes(path) : null;
    }

    private static string TempDir()
    {
        var d = Path.Combine(Path.GetTempPath(), "mbstudio-music-" + Guid.NewGuid().ToString("N")[..8]);
        Directory.CreateDirectory(d);
        return d;
    }

    [Fact]
    public void Song_files_are_numbered_as_the_engine_reads_them()
    {
        Assert.Equal(5, ModMusic.NumberOf("005.ogg"));
        Assert.Equal(60, ModMusic.NumberOf("060.OGG"));
        Assert.Equal(-1, ModMusic.NumberOf("000.ogg"));   // the game's silence
        Assert.Equal(-1, ModMusic.NumberOf("255.ogg"));
        Assert.Equal(-1, ModMusic.NumberOf("5.ogg"));
        Assert.Equal(-1, ModMusic.NumberOf("0049.ogg"));
        Assert.Equal(-1, ModMusic.NumberOf("049.wav"));
        Assert.Equal("049.ogg", ModMusic.FileName(49));
    }

    [Fact]
    public void Ogg_vorbis_is_told_from_other_files()
    {
        var dir = TempDir();
        try
        {
            // an Ogg page header (27 bytes, 1 segment) then the Vorbis identification packet
            var ogg = new byte[64];
            "OggS"u8.CopyTo(ogg);
            ogg[26] = 1;
            ogg[27] = 30;
            ogg[28] = 1;
            "vorbis"u8.CopyTo(ogg.AsSpan(29));
            File.WriteAllBytes(Path.Combine(dir, "049.ogg"), ogg);
            var opus = (byte[])ogg.Clone();
            "OpusHd"u8.CopyTo(opus.AsSpan(28));
            File.WriteAllBytes(Path.Combine(dir, "050.ogg"), opus);
            File.WriteAllBytes(Path.Combine(dir, "051.ogg"), "RIFF....WAVEfmt "u8.ToArray().Concat(new byte[40]).ToArray());
            File.WriteAllText(Path.Combine(dir, "readme.txt"), "x");
            File.WriteAllBytes(Path.Combine(dir, "000.ogg"), ogg);
            Assert.Null(ModMusic.Check(Path.Combine(dir, "049.ogg")));
            Assert.Equal("an Ogg file but not Vorbis", ModMusic.Check(Path.Combine(dir, "050.ogg")));
            Assert.Equal("not an Ogg file", ModMusic.Check(Path.Combine(dir, "051.ogg")));
            Assert.Equal([49, 50, 51], ModMusic.Files(dir).Keys);
            Assert.Equal(54, ModMusic.NextFree(dir));
            File.WriteAllBytes(Path.Combine(dir, "054.ogg"), ogg);
            Assert.Equal(55, ModMusic.NextFree(dir));
        }
        finally
        {
            Directory.Delete(dir, true);
        }
    }

    [Fact]
    public void A_game_sheet_and_portrait_given_to_a_mod_read_back_the_same()
    {
        if (RokushoUs() is not { } rom)
        {
            return;
        }

        var dir = TempDir();
        try
        {
            var sprites = FieldSprites.For(RomIdentity.Read(rom).Base!, rom)!;
            foreach (var n in new[] { 1, 5, 40 })
            {
                var path = Path.Combine(dir, $"{n:D3}.png");
                File.WriteAllBytes(path, Formats.IndexedPng.Write(sprites.SheetImage(n)!));
                var (f, err) = ModArt.Read(path);
                Assert.Null(err);
                Assert.Null(ModArt.CheckSheet(f!));
                var game = Enumerable.Range(0, 4).SelectMany(d => Enumerable.Range(0, 3).Select(s => sprites.Frame(n, d, s)!)).ToList();
                // the mod's picture drawn as the game's would be: every direction and step, the same pixels
                sprites.AddModSheets(dir);
                var again = Enumerable.Range(0, 4).SelectMany(d => Enumerable.Range(0, 3).Select(s => sprites.Frame(n, d, s)!)).ToList();
                sprites.AddModSheets(Path.Combine(dir, "none"));
                for (var i = 0; i < game.Count; i++)
                {
                    Assert.Equal(game[i], again[i]);
                }

                File.Delete(path);
            }

            var portraits = new Portraits(rom);
            for (var set = 1; set < 12; set++)
            {
                if (portraits.SetImage(set) is not { } im)
                {
                    continue;
                }

                var path = Path.Combine(dir, $"{set:D3}.png");
                File.WriteAllBytes(path, Formats.IndexedPng.Write(im));
                var (f, err) = ModArt.Read(path);
                Assert.Null(err);
                Assert.Null(ModArt.CheckPortrait(f!));
                foreach (var face in portraits.FacesOf(set))
                {
                    var game = portraits.Render(set, face).Bgra;
                    var crop = ModArt.Crop(f!, face * 64, 0, 64, 64).Bgra;
                    for (var i = 0; i < game.Length; i += 4)
                    {
                        if (game[i + 3] != 0 || crop[i + 3] != 0) // transparent pixels may differ in colour
                        {
                            Assert.Equal(game.AsSpan(i, 4).ToArray(), crop.AsSpan(i, 4).ToArray());
                        }
                    }
                }
            }
        }
        finally
        {
            Directory.Delete(dir, true);
        }
    }
}
