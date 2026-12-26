using Medabots.Data.Mods;
using Medabots.Data.Project;
using Medabots.Data.Text;

namespace Medabots.Data.Tests;

/// <summary>The game's lines out to a sheet and back: the same sheet changes nothing, an edited cell changes that line.</summary>
public class GameTextSheetTests
{
    [Fact]
    public void Lines_out_and_back()
    {
        var path = Path.Combine(Environment.GetEnvironmentVariable("MEDABOTS_ROMS") ?? @"D:\claude-brain\Medabots", "Medabots - Rokusho (USA).gba");
        if (!File.Exists(path))
        {
            return;
        }

        var story = ProjectStory.FromRom(File.ReadAllBytes(path));
        var csv = Path.Combine(Path.GetTempPath(), "mbs_gametext_" + Guid.NewGuid().ToString("N") + ".csv");
        try
        {
            var n = GameTextSheet.Export(story, csv);
            Assert.True(n > 3000, $"{n} lines");
            var same = GameTextSheet.Import(story, csv);
            Assert.Equal(0, same.Changed);
            Assert.Empty(same.Problems);
            Assert.Equal(n, same.Same);

            var rows = ModTranslation.Read(File.ReadAllText(csv));
            var row = rows.Skip(1).First(r => r[3].Length == 0 && r[2].Length > 5);
            var (bank, id) = (int.Parse(row[0]), int.Parse(row[1]));
            File.WriteAllText(csv, $"bank,id,text\n{bank},{id},Hello from the sheet!\n{bank},999999,x\n");
            var r2 = GameTextSheet.Import(story, csv);
            Assert.Equal(1, r2.Changed);
            Assert.Single(r2.Problems);
            Assert.Equal("Hello from the sheet!", story.Message(bank, id));
            Assert.Contains(bank - 2, story.DirtyBanks);
            Assert.Throws<FormatException>(() => GameTextSheet.Import(story, WriteTemp("key,where,en-US\n")));
        }
        finally
        {
            File.Delete(csv);
        }
    }

    [Fact]
    public void Lines_out_and_back_as_po()
    {
        var path = Path.Combine(Environment.GetEnvironmentVariable("MEDABOTS_ROMS") ?? @"D:\claude-brain\Medabots", "Medabots - Rokusho (USA).gba");
        if (!File.Exists(path))
        {
            return;
        }

        var story = ProjectStory.FromRom(File.ReadAllBytes(path));
        var po = Path.Combine(Path.GetTempPath(), "mbs_gametext_" + Guid.NewGuid().ToString("N") + ".po");
        try
        {
            var n = GameTextSheet.ExportPo(story, po);
            Assert.True(n > 3000, $"{n} lines");
            Assert.Equal(0, GameTextSheet.ImportPo(story, po).Changed); // nothing translated: nothing changes

            // every msgstr the msgid (quotes, backslashes and line breaks through the PO quoting): all the same
            var lines = File.ReadAllLines(po).ToList();
            var output = new List<string>();
            var id = new List<string>();
            var inId = false;
            foreach (var l in lines)
            {
                if (l.StartsWith("msgid ")) { inId = true; id = [l[6..]]; output.Add(l); continue; }
                if (inId && l.StartsWith('"')) { id.Add(l); output.Add(l); continue; }
                if (l.StartsWith("msgstr ") && id.Count > 0) { output.Add("msgstr " + id[0]); output.AddRange(id.Skip(1)); inId = false; continue; }
                inId = false;
                output.Add(l);
            }

            File.WriteAllLines(po, output);
            var all = GameTextSheet.ImportPo(story, po);
            Assert.Empty(all.Problems);
            Assert.Equal(0, all.Changed);
            Assert.Equal(n, all.Same);

            var first = lines.First(l => l.StartsWith("msgctxt \"bank"));
            File.WriteAllText(po, $"{first}\nmsgid \"x\"\nmsgstr \"Hi \\\"there\\\"\"\n");
            Assert.Equal(1, GameTextSheet.ImportPo(story, po).Changed);
            var m = System.Text.RegularExpressions.Regex.Match(first, @"bank (\d+) @(\d+)");
            Assert.Equal("Hi \"there\"", story.Message(int.Parse(m.Groups[1].Value), int.Parse(m.Groups[2].Value)));
        }
        finally
        {
            File.Delete(po);
        }
    }

    private static string WriteTemp(string text)
    {
        var p = Path.Combine(Path.GetTempPath(), "mbs_bad_" + Guid.NewGuid().ToString("N") + ".csv");
        File.WriteAllText(p, text);
        return p;
    }
}
