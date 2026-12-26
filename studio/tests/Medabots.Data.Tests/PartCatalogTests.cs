using Medabots.Data.Database;
using Medabots.Data.Mods;

namespace Medabots.Data.Tests;

/// <summary>The skills (60 + 7 leg types) with the game's help, and every part with its skill (Rokusho US).</summary>
public class PartCatalogTests
{
    [Fact]
    public void Skills_and_parts_from_the_rom()
    {
        var path = Path.Combine(Environment.GetEnvironmentVariable("MEDABOTS_ROMS") ?? @"D:\claude-brain\Medabots", "Medabots - Rokusho (USA).gba");
        if (!File.Exists(path))
        {
            return;
        }

        var rom = File.ReadAllBytes(path);
        var skills = PartCatalog.ReadSkills(rom);
        Assert.Equal(67, skills.Count);
        Assert.Equal(100, skills[60].Id);
        Assert.All(skills, s => Assert.False(string.IsNullOrWhiteSpace(s.Name), $"skill {s.Id}"));
        Assert.True(skills.Count(s => s.Help.Length > 10) > 60, string.Join("\n", skills.Select(s => $"{s.Id} {s.Name}: {s.Help}")));
        Assert.DoesNotContain(skills, s => s.Help.Contains('<'));

        var db = MedabotDatabase.Extract(rom);
        var parts = PartCatalog.Parts(db, null);
        Assert.Equal(db.Count * 4, parts.Count);
        Assert.All(parts.Where(p => p.Kind == 3), p => Assert.InRange(p.Skill, 100, 106));
        // every head and arm skill a part uses is one of the 60
        Assert.All(parts.Where(p => p.Kind < 3), p => Assert.InRange(p.Skill, 0, 59));
        var total = skills.Sum(s => PartCatalog.WithSkill(parts, s.Id).Count());
        Assert.Equal(parts.Count, total);
    }
}
