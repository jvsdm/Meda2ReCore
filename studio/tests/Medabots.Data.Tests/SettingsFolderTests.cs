using Medabots.Data.Project;

namespace Medabots.Data.Tests;

/// <summary>The Studio's new name (Meda2Studio): the settings folder of the old name copied once, the old one kept.</summary>
public class SettingsFolderTests
{
    [Fact]
    public void Old_folder_copied_once()
    {
        var root = Directory.CreateTempSubdirectory("mb_settings_");
        try
        {
            var oldDir = Path.Combine(root.FullName, "MedabotsStudio");
            var newDir = Path.Combine(root.FullName, "Meda2Studio");
            Directory.CreateDirectory(Path.Combine(oldDir, "snap"));
            File.WriteAllText(Path.Combine(oldDir, "settings.json"), "{\"emulator\": \"x\"}");
            File.WriteAllText(Path.Combine(oldDir, "snap", "a.txt"), "a");

            SettingsFolder.CopyOld(oldDir, newDir);
            Assert.Equal("{\"emulator\": \"x\"}", File.ReadAllText(Path.Combine(newDir, "settings.json")));
            Assert.Equal("a", File.ReadAllText(Path.Combine(newDir, "snap", "a.txt")));
            Assert.True(File.Exists(Path.Combine(oldDir, "settings.json")));

            // once: what the new folder holds is never overwritten by the old one
            File.WriteAllText(Path.Combine(newDir, "settings.json"), "{}");
            SettingsFolder.CopyOld(oldDir, newDir);
            Assert.Equal("{}", File.ReadAllText(Path.Combine(newDir, "settings.json")));
        }
        finally
        {
            root.Delete(true);
        }
    }

    [Fact]
    public void No_old_folder_nothing_made()
    {
        var root = Directory.CreateTempSubdirectory("mb_settings_");
        try
        {
            SettingsFolder.CopyOld(Path.Combine(root.FullName, "MedabotsStudio"), Path.Combine(root.FullName, "Meda2Studio"));
            Assert.False(Directory.Exists(Path.Combine(root.FullName, "Meda2Studio")));
        }
        finally
        {
            root.Delete(true);
        }
    }
}
