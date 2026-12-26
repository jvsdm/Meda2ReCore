using Medabots.Data.Database;
using Medabots.Data.Text;

namespace Medabots.Data.Tests;

/// <summary>The glossary: the game's names from the ROM (en-US) and the translation project (es, pt-BR, ja).</summary>
public class GlossaryTests
{
    [Fact]
    public void Names_in_every_language()
    {
        Assert.Equal("Riverview Town", Glossary.Clean("<FA FF>\"Riverview Town\"|Where we live.<FF 04>"));
        Assert.Equal("Sword", Glossary.Clean("Sword"));
        var roms = Environment.GetEnvironmentVariable("MEDABOTS_ROMS") ?? @"D:\claude-brain\Medabots";
        var path = Path.Combine(roms, "Medabots - Rokusho (USA).gba");
        var tr = Environment.GetEnvironmentVariable("MEDABOTS_TRANSLATION") ?? @"D:\claude-brain\Medabots-Translation";
        if (!File.Exists(path) || !Directory.Exists(tr))
        {
            return;
        }

        var rom = File.ReadAllBytes(path);
        var terms = Glossary.Read(rom, tr, null, MedabotDatabase.Extract(rom));
        var sword = terms.First(t => t.Group == "Skills" && t.Id == 0);
        Assert.Equal("Sword", sword.Of("en-US"));
        Assert.Equal("Espada", sword.Of("pt-BR"));
        Assert.Equal("Espada", sword.Of("es"));
        Assert.Equal("ソード", sword.Of("ja"));
        var place = terms.First(t => t.Group == "Places" && t.Id == 0);
        Assert.DoesNotContain("<", place.Of("pt-BR"));
        Assert.DoesNotContain("|", place.Of("pt-BR"));
        Assert.Contains("Riverview", place.Of("pt-BR"));
        Assert.Equal(120, terms.Count(t => t.Group == "Medabots"));
        Assert.All(terms.Where(t => t.Group != "Medabots"), t => Assert.False(string.IsNullOrEmpty(t.Of("en-US")), $"{t.Group} {t.Id}"));
        var csv = Glossary.ToCsv(terms);
        Assert.StartsWith("group,id,en-US,es,pt-BR,ja\n", csv);
    }
}
