using System.IO.Compression;
using Medabots.Data.Mods;

namespace Medabots.Data.Tests;

/// <summary>A mod packaged to share: one folder named by its id, what the game reads, none of the Studio's own files.</summary>
public class ModPackageTests
{
    [Fact]
    public void The_zip_holds_the_mod_in_a_folder_of_its_id()
    {
        var root = Path.Combine(Path.GetTempPath(), "mbstudio-pkg-" + Guid.NewGuid().ToString("N")[..8]);
        var mod = Path.Combine(root, "whatever_folder");
        try
        {
            foreach (var (rel, text) in new[]
                     {
                         ("manifest.json", "{}"), ("bots/a.json", "{}"), ("maps/area_002/area.json", "{}"), ("music/054.ogg", "OggS"),
                         ("studio/stamps.json", "[]"), (".git/HEAD", "x"), ("maps/area_002/area.json.bak", "old"), ("lang/en-US/messages.txt~", "old"),
                     })
            {
                var p = Path.Combine(mod, rel);
                Directory.CreateDirectory(Path.GetDirectoryName(p)!);
                File.WriteAllText(p, text);
            }

            Assert.Equal(["bots/a.json", "manifest.json", "maps/area_002/area.json", "music/054.ogg"], ModPackage.Files(mod));
            var zip = Path.Combine(root, "out.zip");
            var (files, _) = ModPackage.Write(mod, "my_mod", zip);
            Assert.Equal(4, files);
            using var z = ZipFile.OpenRead(zip);
            Assert.Equal(["my_mod/bots/a.json", "my_mod/manifest.json", "my_mod/maps/area_002/area.json", "my_mod/music/054.ogg"],
                z.Entries.Select(e => e.FullName).Order(StringComparer.Ordinal));
        }
        finally
        {
            Directory.Delete(root, true);
        }
    }

    [Fact]
    public void Snapshots_are_dated_and_kept_to_20()
    {
        var root = Directory.CreateTempSubdirectory("snap").FullName;
        try
        {
            File.WriteAllText(Path.Combine(root, "manifest.json"), "{}");
            var first = ModPackage.Snapshot(root, "m", new DateTime(2026, 12, 18, 1, 2, 3));
            Assert.EndsWith("m_2026-12-18_010203.zip", first);
            using (var zip = System.IO.Compression.ZipFile.OpenRead(first))
            {
                Assert.Equal(["m/manifest.json"], zip.Entries.Select(e => e.FullName));
            }

            for (var k = 0; k < 22; k++)
            {
                ModPackage.Snapshot(root, "m", new DateTime(2026, 12, 19).AddMinutes(k));
            }

            var all = ModPackage.Snapshots(root);
            Assert.Equal(ModPackage.SnapshotsKept, all.Count);
            Assert.EndsWith("m_2026-12-19_002100.zip", all[0]);
            Assert.DoesNotContain(first, all);
            Assert.DoesNotContain(ModPackage.Files(root), f => f.StartsWith("studio/"));
        }
        finally
        {
            Directory.Delete(root, true);
        }
    }
}
