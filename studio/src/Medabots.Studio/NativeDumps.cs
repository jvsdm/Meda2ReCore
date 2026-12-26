using System.Diagnostics;
using Medabots.Data.Graphics;

namespace Medabots.Studio;

/// <summary>
/// What only Meda2 ReCore has (the game with the player's packs applied): a Medachange form's rig
/// (<c>--rig-dump</c>) and the battle poses with the Navi's molds (<c>--poses-dump</c>). Asked once per run of the
/// Studio; null when the exe is missing, too old to know the option, or the form's pack is off.
/// </summary>
public static class NativeDumps
{
    private static readonly Dictionary<string, string?> Cache = [];

    /// <summary>The form part id of Medachange form <paramref name="form"/> (MEDACHANGE_FORM_ID: NUM_MEDABOTS 2000 + 1 + form).</summary>
    public static int FormPartId(int form) => 2001 + form;

    public static BotRig? FormRig(string exe, int form)
    {
        var json = Run(exe, ["--rig-dump", string.Join(",", Enumerable.Repeat(FormPartId(form), 4))]);
        if (json is null)
        {
            return null;
        }

        var rig = BotRig.FromDump(json);
        return rig.Lists.Any(l => l.Count > 0 && l.Any(e => rig.Tiles.ContainsKey(e.Key))) ? rig : null;
    }

    public static string? Poses(string exe) => Run(exe, ["--poses-dump"]);

    private static string? Run(string exe, string[] args)
    {
        var key = exe + "|" + string.Join(" ", args);
        if (Cache.TryGetValue(key, out var hit))
        {
            return hit;
        }

        string? json = null;
        if (File.Exists(exe))
        {
            var file = Path.GetTempFileName();
            try
            {
                var psi = new ProcessStartInfo(exe, [.. args, file])
                {
                    WorkingDirectory = Path.GetDirectoryName(exe)!, UseShellExecute = false, CreateNoWindow = true, RedirectStandardError = true,
                };
                using var p = Process.Start(psi)!;
                p.StandardError.ReadToEnd();
                if (p.WaitForExit(60000) && p.ExitCode == 0 && new FileInfo(file).Length > 2)
                {
                    json = File.ReadAllText(file);
                }
            }
            catch (System.ComponentModel.Win32Exception)
            {
            }
            finally
            {
                File.Delete(file);
            }
        }

        Cache[key] = json;
        return json;
    }
}
