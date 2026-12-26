using Medabots.Data.Mods;

namespace Medabots.Data.Tests;

/// <summary>Two mod folders: added, removed and changed files, keys inside .json, lines inside messages.txt.</summary>
public class ModDiffTests
{
    [Fact]
    public void What_changed_between_two_mods()
    {
        var root = Path.Combine(Path.GetTempPath(), "mbs_diff_" + Guid.NewGuid().ToString("N"));
        var (a, b) = (Path.Combine(root, "a"), Path.Combine(root, "b"));
        try
        {
            foreach (var d in new[] { a, b })
            {
                Directory.CreateDirectory(Path.Combine(d, "battles"));
                Directory.CreateDirectory(Path.Combine(d, "lang", "en-US"));
                File.WriteAllText(Path.Combine(d, "manifest.json"), "{\"id\":\"m\",\"version\":\"1.0\"}");
                File.WriteAllText(Path.Combine(d, "same.png"), "same");
            }

            File.WriteAllText(Path.Combine(b, "manifest.json"), "{ \"id\": \"m\", \"version\": \"1.0\" }"); // spacing only
            File.WriteAllText(Path.Combine(a, "battles", "005.json"), "{\"opponents\":[{\"bot\":7,\"level\":7}],\"message\":4}");
            File.WriteAllText(Path.Combine(b, "battles", "005.json"), "{\"opponents\":[{\"bot\":7,\"level\":9}],\"rotation\":[1,2]}");
            File.WriteAllText(Path.Combine(a, "battles", "006.json"), "{}");
            File.WriteAllText(Path.Combine(b, "battles", "300.json"), "{}");
            File.WriteAllText(Path.Combine(a, "lang", "en-US", "messages.txt"), "hello = Hi\nbye = Bye\n");
            File.WriteAllText(Path.Combine(b, "lang", "en-US", "messages.txt"), "hello = Hello!\nnew = New line\n");
            Directory.CreateDirectory(Path.Combine(b, ".git"));
            File.WriteAllText(Path.Combine(b, ".git", "HEAD"), "x");

            var list = ModDiff.Compare(a, b);
            Assert.DoesNotContain(list, c => c.File.Contains(".git") || c.File == "same.png");
            Assert.Equal("only spacing or order", Assert.Single(list, c => c.File == "manifest.json").Details.Single());
            var b5 = Assert.Single(list, c => c.File == "battles/005.json");
            Assert.Equal("battles", b5.Group);
            Assert.Contains("opponents[0].level: 7 → 9", b5.Details);
            Assert.Contains("message: − 4", b5.Details);
            Assert.Contains("rotation: + [1,2]", b5.Details);
            Assert.Equal("Removed", Assert.Single(list, c => c.File == "battles/006.json").Kind);
            Assert.Equal("Added", Assert.Single(list, c => c.File == "battles/300.json").Kind);
            var lines = Assert.Single(list, c => c.File == "lang/en-US/messages.txt").Details;
            Assert.Contains("hello: Hi → Hello!", lines);
            Assert.Contains("bye: − Bye", lines);
            Assert.Contains("new: + New line", lines);
        }
        finally
        {
            Directory.Delete(root, true);
        }
    }
}
