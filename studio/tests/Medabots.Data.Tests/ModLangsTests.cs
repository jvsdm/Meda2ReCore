using System.Text.Json.Nodes;
using Medabots.Data.Mods;

namespace Medabots.Data.Tests;

public class ModLangsTests
{
    [Theory]
    [InlineData("fr", true)]
    [InlineData("pt-PT", true)]
    [InlineData("zh-Hant", true)]
    [InlineData("f", false)]
    [InlineData("francais", false)]
    [InlineData("fr-", false)]
    [InlineData("", false)]
    public void Codes(string code, bool ok) => Assert.Equal(ok, ModLangs.Valid(code));

    [Fact]
    public void CanonAndRoom()
    {
        Assert.Equal("pt-BR", ModLangs.Canon(" PT_br "));
        Assert.Equal("zh-Hant", ModLangs.Canon("zh-hant"));
        Assert.Equal(14, ModLangs.Room("PSYCHO MISSILE"));
        Assert.Equal(14, ModLangs.Room(new string('メ', 12)));
        Assert.Equal(8, ModLangs.Room("Mk2 メタ"));
    }

    [Fact]
    public void OtherLanguagesSurviveAMedalSave()
    {
        var names = JsonNode.Parse("""{"en-US": "Viper", "fr": "Vipère"}""");
        Assert.Equal(["en-US", "pt-BR", "es", "ja", "fr"], ModLangs.Of(names));
    }
}
