using System.Diagnostics;
using Medabots.Data.Mods;
using Medabots.Data.Project;
using Medabots.Data.Scripts;

namespace Medabots.Data.Tests;

/// <summary>
/// A mod's scripts in the Studio's language (events/NNNN.evt with the Studio's events/_opcodes.json): every script of
/// the game, disassembled by the Studio, comes out of Meda2 ReCore's assembler (--evt-asm) as the same bytes the Studio
/// makes of it (when the ROM and Meda2 ReCore are there; passes without them).
/// </summary>
public class ModEventsTests
{
    private static readonly string Exe = Environment.GetEnvironmentVariable("MEDABOTS_NATIVE_EXE")
        ?? @"D:\claude-brain\Medabots\build\scratch\native_mods\build_native\medabots_ja_fontes.exe";

    private static byte[]? RokushoUs()
    {
        var path = Path.Combine(Environment.GetEnvironmentVariable("MEDABOTS_ROMS") ?? @"D:\claude-brain\Medabots", "Medabots - Rokusho (USA).gba");
        return File.Exists(path) ? File.ReadAllBytes(path) : null;
    }

    [Fact]
    public void Save_writes_the_table_and_the_script_and_remove_takes_both_away()
    {
        var root = Path.Combine(Path.GetTempPath(), "mbs_events_" + Guid.NewGuid().ToString("N"));
        try
        {
            ModEvents.Save(root, 205, "message mod, 7\nmessage 2, 23\nend\n");
            Assert.Equal([205], ModEvents.Ids(root));
            Assert.True(File.Exists(Path.Combine(ModEvents.Dir(root), ModEvents.TableFile)));
            Assert.Equal("message mod, 7\nmessage 2, 23\nend\n", ModEvents.Read(root, 205));
            Assert.Throws<FormatException>(() => ModEvents.Save(root, 206, "not_a_command\n"));
            ModEvents.Remove(root, 205);
            Assert.Empty(ModEvents.Ids(root));
            Assert.False(File.Exists(Path.Combine(ModEvents.Dir(root), ModEvents.TableFile)));

            // another table: the Studio does not write over it
            Directory.CreateDirectory(ModEvents.Dir(root));
            File.WriteAllText(Path.Combine(ModEvents.Dir(root), ModEvents.TableFile), "{\"opcodes\": {}}");
            Assert.False(ModEvents.TableIsOurs(root));
            Assert.Throws<InvalidOperationException>(() => ModEvents.Save(root, 205, "end\n"));
        }
        finally
        {
            if (Directory.Exists(root))
            {
                Directory.Delete(root, true);
            }
        }
    }

    [Fact]
    public void Every_game_script_assembles_in_the_engine_as_in_the_studio()
    {
        if (RokushoUs() is not { } rom || !File.Exists(Exe))
        {
            return;
        }

        var story = ProjectStory.FromRom(rom);
        var dir = Path.Combine(Path.GetTempPath(), "mbs_evt_" + Guid.NewGuid().ToString("N"));
        var outDir = dir + "_out";
        Directory.CreateDirectory(dir);
        Directory.CreateDirectory(outDir);
        try
        {
            File.WriteAllText(Path.Combine(dir, ModEvents.TableFile), ModEvents.Table().ToJsonString());
            var want = new Dictionary<int, byte[]>();
            foreach (var s in story.Scripts.Scripts.Where(s => s.SharedWith is null))
            {
                var text = story.ScriptSource(s.Id);
                want[s.Id] = ScriptText.Assemble(text);
                File.WriteAllText(Path.Combine(dir, $"{s.Id:D4}.evt"), text);
            }

            var psi = new ProcessStartInfo(Exe)
            {
                WorkingDirectory = Path.GetDirectoryName(Exe)!, UseShellExecute = false, CreateNoWindow = true, RedirectStandardOutput = true,
                ArgumentList = { "--evt-asm", dir, outDir },
            };
            using var p = Process.Start(psi)!;
            var said = p.StandardOutput.ReadToEnd().Trim();
            p.WaitForExit();
            Assert.StartsWith("ok", said);
            var differ = want.Where(w => !File.ReadAllBytes(Path.Combine(outDir, $"{w.Key:D4}.bin")).SequenceEqual(w.Value)).Select(w => w.Key).ToList();
            Assert.True(differ.Count == 0, $"{differ.Count} of {want.Count} differ: {string.Join(", ", differ.Take(10))}");
        }
        finally
        {
            Directory.Delete(dir, true);
            Directory.Delete(outDir, true);
        }
    }
}
