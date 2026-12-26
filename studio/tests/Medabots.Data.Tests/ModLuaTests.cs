using Medabots.Data.Mods;

namespace Medabots.Data.Tests;

/// <summary>A mod's main.lua as the Studio reads and grows it: its scenes, a new scene, the calls it does not know.</summary>
public class ModLuaTests
{
    private const string Sample = """
        return function(mod)
          mod.scenes:replace(205, function(s)   -- the first talk with Dr. Aki
            s:say_game(0, 23)
          end)
          mod.scenes:replace(0x0CE, function(s)
            s:say("hello -- not a comment")
          end)
        end
        """;

    [Fact]
    public void Scenes_are_found_with_their_line()
    {
        Assert.Equal([(205, 2), (0xCE, 5)], ModLua.Scenes(Sample));
    }

    [Fact]
    public void A_new_scene_goes_before_the_last_end()
    {
        var (text, line) = ModLua.AddScene(Sample, 300);
        Assert.Equal([(205, 2), (0xCE, 5), (300, 8)], ModLua.Scenes(text));
        Assert.Equal(9, line);
        Assert.EndsWith("  end)\nend", text.TrimEnd());

        var (fresh, _) = ModLua.AddScene("", 7);
        Assert.Equal([(7, 4)], ModLua.Scenes(fresh));
        Assert.Throws<FormatException>(() => ModLua.AddScene("-- nothing here\n", 1));
    }

    [Fact]
    public void Calls_the_scene_api_does_not_have_are_named()
    {
        var text = Sample + "\ns:sya(\"x\")  -- s:nope() in a comment\nprint(\"s:nope(\")\n";
        Assert.Equal([(9, "sya")], ModLua.UnknownCalls(text));
        Assert.Equal(19, ModLua.ErrorLine("error: main.lua:19: ')' expected near 's'"));
        Assert.Null(ModLua.ErrorLine("ok: 0 bots"));
    }
}
