using Medabots.Data.Mods;
using Medabots.Data.Project;

namespace Medabots.Data.Tests;

/// <summary>
/// Find everywhere in a new mod over Rokusho US: a line of the game leads to the script that says it and the maps
/// that run that script; a number finds that script; the mod's own lines, main.lua and scripts are found too
/// (when the ROM is there; passes without it).
/// </summary>
public class ProjectSearchTests
{
    private static string? RokushoUs()
    {
        var path = Path.Combine(Environment.GetEnvironmentVariable("MEDABOTS_ROMS") ?? @"D:\claude-brain\Medabots", "Medabots - Rokusho (USA).gba");
        return File.Exists(path) ? path : null;
    }

    [Fact]
    public void A_line_leads_to_its_script_and_its_map()
    {
        if (RokushoUs() is not { } rom)
        {
            return;
        }

        var root = Path.Combine(Path.GetTempPath(), "mbs_find_" + Guid.NewGuid().ToString("N"));
        try
        {
            var project = StudioProject.CreateMod(root, "findme", "Find me", "test", rom);
            var search = new ProjectSearch(project);

            // script 205 (Dr. Aki's first talk) says line 0, 23 ("Good afternoon, ...")
            Assert.Contains(205, search.Says[(2, 23)]);
            var hits = search.Find("Good afternoon");
            var line = Assert.Single(hits, h => h.Kind == HitKind.GameLine && h.Bank == 2 && h.Id == 23);
            Assert.Equal(205, line.Script);
            Assert.Contains(hits, h => h.Kind == HitKind.Place && h.Script == 205);

            var byNumber = search.Find("205");
            Assert.Contains(byNumber, h => h.Kind == HitKind.Script && h.Script == 205);
            Assert.Contains(byNumber, h => h.Kind == HitKind.Map && h.Area == 205 || h.Kind == HitKind.Place);

            // the mod's own things
            var lang = ModMessageFile.Load(ModMessageFile.FileOf(root, "en-US"));
            lang.Set("hello", "A marmalade sandwich");
            lang.Save();
            File.WriteAllText(ModLua.FileOf(root), "return function(mod)\n  -- marmalade\nend\n");
            ModEvents.Save(root, 300, "message mod, 1 ; marmalade\nend\n");
            var mine = new ProjectSearch(project).Find("marmalade");
            Assert.Contains(mine, h => h.Kind == HitKind.ModLine && h.Key == "hello");
            Assert.Contains(mine, h => h.Kind == HitKind.Lua && h.Line == 2);
            Assert.Contains(mine, h => h.Kind == HitKind.Script && h.Mod && h.Script == 300);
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
