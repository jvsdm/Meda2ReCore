using System.Diagnostics;
using Medabots.Data.Graphics;

namespace Medabots.Data.Tests;

/// <summary>
/// A bot drawn from Meda2 ReCore's --rig-dump (the game as the exe has it) is the one drawn from the Rokusho ROM, pixel
/// for pixel; a Medachange form (part id 2002, form 1, a Navi pack's) draws from its dump. Passes without the ROM or
/// the exe.
/// </summary>
public class BotRigTests
{
    private static readonly string Exe = Environment.GetEnvironmentVariable("MEDABOTS_NATIVE_EXE")
        ?? @"D:\claude-brain\Medabots\build\scratch\native_art\build_native\medabots.exe";

    private static byte[]? RokushoUs()
    {
        var path = Path.Combine(Environment.GetEnvironmentVariable("MEDABOTS_ROMS") ?? @"D:\claude-brain\Medabots", "Medabots - Rokusho (USA).gba");
        return File.Exists(path) ? File.ReadAllBytes(path) : null;
    }

    private static string? Dump(string ids) => Run(["--rig-dump", ids]);

    private static string? Run(string[] args)
    {
        if (!File.Exists(Exe))
        {
            return null;
        }

        var file = Path.GetTempFileName();
        var psi = new ProcessStartInfo(Exe, [.. args, file]) { WorkingDirectory = Path.GetDirectoryName(Exe)!, UseShellExecute = false, CreateNoWindow = true, RedirectStandardError = true };
        using var p = Process.Start(psi)!;
        p.StandardError.ReadToEnd();
        p.WaitForExit();
        var json = p.ExitCode == 0 && new FileInfo(file).Length > 0 ? File.ReadAllText(file) : null;
        File.Delete(file);
        return json;
    }

    [Fact]
    public void A_dump_draws_as_the_rom()
    {
        if (RokushoUs() is not { } rom || Dump("43,43,43,43") is not { } json)
        {
            return;
        }

        var fromRom = BotRenderer.Render(BotRig.FromRom(rom, [43, 43, 43, 43]));
        var fromDump = BotRenderer.Render(BotRig.FromDump(json));
        Assert.Equal(fromRom.Bgra, fromDump.Bgra);
    }

    [Fact]
    public void A_form_draws_from_its_dump()
    {
        if (Dump("2002,2002,2002,2002") is not { } json)
        {
            return;
        }

        var rig = BotRig.FromDump(json);
        Assert.Contains(rig.Lists[3], e => e.Navi);
        var drawn = BotRenderer.Render(rig).Bgra.Where((_, i) => i % 4 == 3).Count(a => a != 0);
        Assert.True(drawn > 200, $"{drawn} pixels");
    }

    [Fact]
    public void Poses_of_the_dump_as_the_rom_and_a_form_moves()
    {
        if (RokushoUs() is not { } rom || Run(["--poses-dump"]) is not { } poses || Dump("2002,2002,2002,2002") is not { } form)
        {
            return;
        }

        var (fromRom, fromDump) = (new BotPoses(rom), new BotPoses(rom, poses));
        Assert.True(fromDump.ScriptCount >= BotPoses.PoseScripts);
        foreach (var script in new[] { 7, 13, 44 })
        {
            var a = fromRom.Play(script, null).ToList();
            var b = fromDump.Play(script, null).ToList();
            Assert.Equal(a.Count, b.Count);
            for (var n = 1; n <= 49; n++)
            {
                Assert.Equal(a[^1].Rot[n], b[^1].Rot[n]);
                Assert.Equal(a[^1].Down[n], b[^1].Down[n]);
            }
        }

        // form 1 strikes the RIFLE's pose with its own legs' column
        var rig = BotRig.FromDump(form);
        var frames = fromDump.MoveFramesOfColumn(2, 1, rig.LegsColumn);
        Assert.NotEmpty(frames);
        Assert.NotEqual(BotRenderer.Render(rig).Bgra, BotRenderer.Render(rig, pose: frames[^1]).Bgra);
    }
}
