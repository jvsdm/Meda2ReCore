using Medabots.Data.Mods;
using Medabots.Data.Project;

namespace Medabots.Data.Tests;

/// <summary>A mod made with problems on purpose: the Studio names each one and where it is (when the ROM is there).</summary>
public class ModProblemsTests
{
    private static string? RokushoUs()
    {
        var path = Path.Combine(Environment.GetEnvironmentVariable("MEDABOTS_ROMS") ?? @"D:\claude-brain\Medabots", "Medabots - Rokusho (USA).gba");
        return File.Exists(path) ? path : null;
    }

    [Fact]
    public void Each_problem_is_named_with_its_place()
    {
        if (RokushoUs() is not { } rom)
        {
            return;
        }

        var root = Path.Combine(Path.GetTempPath(), "mbs_problems_" + Guid.NewGuid().ToString("N"));
        try
        {
            var project = StudioProject.CreateMod(root, "broken", "Broken", "test", rom);
            var en = ModMessageFile.Load(ModMessageFile.FileOf(root, "en-US"));
            en.Set("hi", "Hello");
            en.Set("1", "A line for a script");
            en.Set("snow", "Snowman ☃");
            en.Set("lonely", "Nothing says me");
            en.Save();
            Directory.CreateDirectory(Path.Combine(root, "lang", "pt-BR"));
            var pt = ModMessageFile.Load(ModMessageFile.FileOf(root, "pt-BR"));
            pt.Set("hi", "Olá");
            pt.Save();
            File.WriteAllText(ModLua.FileOf(root),
                "return function(mod)\n  mod.scenes:replace(205, function(s)\n    s:say(\"hi\")\n    s:say(\"ghost\")\n    s:sya(\"hi\")\n    s:say(\"snow\")\n  end)\nend\n");
            ModEvents.Save(root, 300, "message mod, 1\nmessage mod, 9\nend\n");

            var found = ModProblems.Find(project);
            string Of(Severity s, string part) => Assert.Single(found, p => p.Severity == s && p.Message.Contains(part, StringComparison.Ordinal)).Message;

            Assert.Contains("main.lua:4", Of(Severity.Error, "\"ghost\""));
            Assert.Equal(5, Assert.Single(found, p => p.Message.Contains("s:sya", StringComparison.Ordinal)).Where.Line);
            Assert.Contains("events/0300.evt:2", Of(Severity.Error, "\"9\""));
            Assert.DoesNotContain(found, p => p.Message.Contains("\"1\"", StringComparison.Ordinal) && p.Severity == Severity.Error);
            Of(Severity.Warning, "font has no ☃");
            Of(Severity.Note, "line lonely: no scene");
            Of(Severity.Note, "line snow: pt-BR does not have it");
            Assert.Equal(Severity.Error, found[0].Severity);
        }
        finally
        {
            if (Directory.Exists(root))
            {
                Directory.Delete(root, true);
            }
        }
    }
}
