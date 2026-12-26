using Medabots.Data.Mods;

namespace Medabots.Data.Tests;

/// <summary>A mod's lang/&lt;code&gt;/messages.txt kept line by line, and a line as the game's message bytes.</summary>
public class ModMessagesTests
{
    [Fact]
    public void Edits_keep_comments_blank_lines_and_order()
    {
        var dir = Path.Combine(Path.GetTempPath(), "mbstudio-lines-" + Guid.NewGuid().ToString("N")[..8]);
        try
        {
            var path = ModMessageFile.FileOf(dir, "en-US");
            Directory.CreateDirectory(Path.GetDirectoryName(path)!);
            File.WriteAllText(path, "# lines\nhello = Hi!|You there.\n\n0 = <FB 00 13 00>Numbered = yes\nbroken line\n");
            var f = ModMessageFile.Load(path);
            Assert.Equal(["hello", "0"], f.Keys);
            Assert.Equal("<FB 00 13 00>Numbered = yes", f.Get("0"));   // the first " = " splits
            Assert.Equal([(5, "broken line")], f.Bad);
            f.Set("hello", "Hello!");
            f.Set("bye", "Bye.");
            f.Rename("0", "aki");
            f.Save();
            Assert.Equal("# lines\nhello = Hello!\n\naki = <FB 00 13 00>Numbered = yes\nbroken line\nbye = Bye.\n", File.ReadAllText(path));
            f.Set("bye", "");
            f.Save();
            Assert.DoesNotContain("bye", File.ReadAllText(path));
            Assert.Equal(["en-US"], ModMessageFile.Langs(dir));
        }
        finally
        {
            Directory.Delete(dir, true);
        }
    }

    [Fact]
    public void A_line_becomes_the_game_bytes()
    {
        var bytes = ModMessageFile.ToGame("<FB 00 13 00>A|B||C", out var missing);
        Assert.Empty(missing);
        var a = Maps.GameText.Encoding.IndexOf('A');
        var b = Maps.GameText.Encoding.IndexOf('B');
        var c = Maps.GameText.Encoding.IndexOf('C');
        Assert.Equal(new byte[] { 0xFB, 0x00, 0x13, 0x00, (byte)a, 0xFD, (byte)b, 0xFC, (byte)c, 0xFF, 0x00 }, bytes);
        ModMessageFile.ToGame("Olá ★", out missing);
        Assert.Contains('★', missing);
    }

    [Fact]
    public void Keys_the_game_takes()
    {
        Assert.True(ModMessageFile.ValidKey("hello_2"));
        Assert.True(ModMessageFile.ValidKey("12"));
        Assert.False(ModMessageFile.ValidKey(" x"));
        Assert.False(ModMessageFile.ValidKey("a = b"));
        Assert.False(ModMessageFile.ValidKey("#x"));
    }
}
