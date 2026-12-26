namespace Medabots.Data.Project;

/// <summary>The Studio's per-user settings folder across its rename (MedabotsStudio to Meda2Studio).</summary>
public static class SettingsFolder
{
    /// <summary>The old folder copied to the new one when the new one does not exist yet; the old one is kept.</summary>
    public static void CopyOld(string oldDir, string newDir)
    {
        if (Directory.Exists(newDir) || !Directory.Exists(oldDir))
        {
            return;
        }

        foreach (var f in Directory.EnumerateFiles(oldDir, "*", SearchOption.AllDirectories))
        {
            var to = Path.Combine(newDir, Path.GetRelativePath(oldDir, f));
            Directory.CreateDirectory(Path.GetDirectoryName(to)!);
            File.Copy(f, to);
        }
    }
}
