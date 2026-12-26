using System.IO.Compression;

namespace Medabots.Data.Mods;

/// <summary>
/// A mod made ready to share: a .zip with one folder, the mod's id, holding what the game reads. Unzipped into the
/// game's mods/ folder it is the mod. Left out: the Studio's own folder (studio/: stamps), hidden files and folders,
/// backups (*.bak, *~) and the playtest's leftovers.
/// </summary>
public static class ModPackage
{
    /// <summary>The files that go in, mod-relative with '/' (sorted).</summary>
    public static List<string> Files(string modRoot)
    {
        var root = Path.GetFullPath(modRoot);
        var list = new List<string>();
        foreach (var f in Directory.EnumerateFiles(root, "*", SearchOption.AllDirectories))
        {
            var rel = Path.GetRelativePath(root, f).Replace('\\', '/');
            var parts = rel.Split('/');
            if (parts.Any(p => p.StartsWith('.')) || parts[0] is "studio" or "playtest" ||
                rel.EndsWith(".bak", StringComparison.OrdinalIgnoreCase) || rel.EndsWith('~') || parts[^1] is "Thumbs.db" or "desktop.ini")
            {
                continue;
            }

            list.Add(rel);
        }

        list.Sort(StringComparer.Ordinal);
        return list;
    }

    public const int SnapshotsKept = 20;

    /// <summary>Where a mod's snapshots go: studio/snapshots/ (left out of packages and of the game).</summary>
    public static string SnapshotDir(string modRoot) => Path.Combine(modRoot, "studio", "snapshots");

    /// <summary>The mod as it is now, a dated .zip in studio/snapshots/ (the oldest past 20 deleted); its path.</summary>
    public static string Snapshot(string modRoot, string id, DateTime? when = null)
    {
        var dir = SnapshotDir(modRoot);
        Directory.CreateDirectory(dir);
        var path = Path.Combine(dir, $"{id}_{when ?? DateTime.Now:yyyy-MM-dd_HHmmss}.zip");
        Write(modRoot, id, path);
        foreach (var old in Snapshots(modRoot).Skip(SnapshotsKept))
        {
            File.Delete(old);
        }

        return path;
    }

    /// <summary>The snapshots, newest first.</summary>
    public static List<string> Snapshots(string modRoot) =>
        Directory.Exists(SnapshotDir(modRoot)) ? [.. Directory.GetFiles(SnapshotDir(modRoot), "*.zip").OrderDescending(StringComparer.Ordinal)] : [];

    /// <summary>Writes the .zip (replacing it); returns the number of files and their bytes.</summary>
    public static (int Files, long Bytes) Write(string modRoot, string id, string zipPath)
    {
        var files = Files(modRoot);
        if (File.Exists(zipPath))
        {
            File.Delete(zipPath);
        }

        long bytes = 0;
        using var zip = ZipFile.Open(zipPath, ZipArchiveMode.Create);
        foreach (var rel in files)
        {
            var src = Path.Combine(modRoot, rel);
            zip.CreateEntryFromFile(src, $"{id}/{rel}", CompressionLevel.Optimal);
            bytes += new FileInfo(src).Length;
        }

        return (files.Count, bytes);
    }
}
