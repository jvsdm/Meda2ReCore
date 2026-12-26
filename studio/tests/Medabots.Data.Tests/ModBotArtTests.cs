using Medabots.Data.Formats;
using Medabots.Data.Gba;
using Medabots.Data.Mods;

namespace Medabots.Data.Tests;

/// <summary>
/// A Meda2 ReCore mod bot's own pictures (bots/&lt;key&gt;/art/&lt;part&gt;_&lt;n&gt;.png, Medabots-Native docs/MODS.md
/// "Art"): a PNG imported takes the bot's 16 colours (the nearest; transparent = colour 0) at the piece's size, and
/// reads back as those indices.
/// </summary>
public class ModBotArtTests
{
    private static readonly GbaColor[] Pal = Enumerable.Range(0, 16).Select(i => GbaColor.FromRgb(i * 16, 255 - i * 16, i * 8)).ToArray();

    [Fact]
    public void Imported_in_the_bot_colours_and_read_back()
    {
        var root = Directory.CreateTempSubdirectory("mb_art_");
        try
        {
            // 16x16: left half transparent, right half a colour close to colour 5
            var px = new uint[16 * 16];
            for (var i = 0; i < px.Length; i++)
            {
                px[i] = i % 16 < 8 ? 0u : 0xFF000000u | (uint)(Pal[5].R + 2) << 16 | (uint)(Pal[5].G + 1) << 8 | Pal[5].B;
            }

            var png = RgbaPng.Write(new RgbaImage(16, 16, px));
            Assert.Null(ModBotArt.Import(root.FullName, "finch", 0, 1, 16, 16, png, Pal));
            var file = ModBotArt.FileOf(root.FullName, "finch", 0, 1);
            Assert.Equal(Path.Combine(root.FullName, "bots", "finch", "art", "head_1.png"), file);

            // the file holds the bot's exact colours (what the game compares, 5 bits a channel)
            var saved = RgbaPng.Read(File.ReadAllBytes(file));
            Assert.Equal((uint)0xFF000000 | (uint)Pal[5].R << 16 | (uint)Pal[5].G << 8 | Pal[5].B, saved.Pixels[15]);
            Assert.Equal(0u, saved.Pixels[0] >> 24);

            var art = ModBotArt.Load(root.FullName, "finch", Pal);
            Assert.Equal([(0, 1)], art.Keys.ToArray());
            Assert.Equal(0, art[(0, 1)][0]);
            Assert.Equal(5, art[(0, 1)][15]);

            // another size: refused with the piece's
            Assert.Contains("16x16", ModBotArt.Import(root.FullName, "finch", 3, 0, 16, 16, RgbaPng.Write(new RgbaImage(8, 8, new uint[64])), Pal));
            // the Medachange form's pieces: form_<part>_<n>.png, apart from the bot's own
            Assert.Null(ModBotArt.Import(root.FullName, "finch", 3, 0, 16, 16, png, Pal, form: true));
            Assert.True(File.Exists(Path.Combine(root.FullName, "bots", "finch", "art", "form_legs_0.png")));
            Assert.Equal([(3, 0)], ModBotArt.Load(root.FullName, "finch", Pal, form: true).Keys.ToArray());
            Assert.Equal([(0, 1)], ModBotArt.Load(root.FullName, "finch", Pal).Keys.ToArray());
            ModBotArt.Remove(root.FullName, "finch", 3, 0, form: true);
            Assert.Empty(ModBotArt.Load(root.FullName, "finch", Pal, form: true));

            ModBotArt.Remove(root.FullName, "finch", 0, 1);
            Assert.Empty(ModBotArt.Load(root.FullName, "finch", Pal));
        }
        finally
        {
            root.Delete(true);
        }
    }
}
