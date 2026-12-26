using System.Text.Json;
using System.Text.Json.Nodes;
using System.Text.RegularExpressions;
using Medabots.Data.Scripts;

namespace Medabots.Data.Mods;

/// <summary>
/// A Meda2 ReCore mod's map scripts: events/NNNN.evt replaces the game's script NNNN while a save of the mod's rulesets
/// is open. The Studio writes them in its own script language (<see cref="ScriptText"/>) with its own command table,
/// events/_opcodes.json, made from the Studio's catalog: the engine reads the names from that file, and knows the jump
/// table, the warps and the branches by opcode and argument type. "mod" as a message bank is the mod's numbered lines
/// (lang/&lt;code&gt;/messages.txt, the key N).
/// </summary>
public static partial class ModEvents
{
    public const string TableFile = "_opcodes.json";
    public const int MaxBytes = 16 * 1024;

    public static string Dir(string modRoot) => Path.Combine(modRoot, "events");

    public static string FileOf(string modRoot, int id) => Path.Combine(Dir(modRoot), $"{id:D4}.evt");

    /// <summary>The ids of the scripts the mod replaces.</summary>
    public static List<int> Ids(string modRoot) =>
        !Directory.Exists(Dir(modRoot)) ? [] : Directory.EnumerateFiles(Dir(modRoot), "*.evt")
            .Select(f => int.TryParse(Path.GetFileNameWithoutExtension(f), out var n) ? n : -1).Where(n => n >= 0).Order().ToList();

    /// <summary>The Studio's command table in the engine's format (a "_studio" mark: the Studio may write it again).</summary>
    public static JsonObject Table()
    {
        var ops = new JsonObject();
        foreach (var c in ScriptText.Commands)
        {
            var args = new JsonArray();
            if (c.Args is { } spec)
            {
                foreach (var a in spec)
                {
                    var type = a.Kind switch
                    {
                        "label" => a.Bytes == 2 ? "Label16" : "Label",
                        "text_bank" => "TextBank",
                        _ => a.Bytes == 2 ? "Short" : "Byte",
                    };
                    args.Add(new JsonObject { ["name"] = a.Name, ["type"] = type });
                }
            }
            else if (c.Kind != "switch")
            {
                for (var k = 0; k < c.Size; k++)
                {
                    args.Add(new JsonObject { ["name"] = $"b{k + 1}", ["type"] = "Byte" });
                }
            }

            ops[$"0x{c.Op:X2}"] = new JsonObject { ["name"] = c.Name, ["args"] = args };
        }

        return new JsonObject { ["_studio"] = "the command names of Meda2Studio (written again when it saves a script)", ["opcodes"] = ops };
    }

    /// <summary>Whether events/_opcodes.json is missing or the Studio's: then the Studio's scripts can go in.</summary>
    public static bool TableIsOurs(string modRoot)
    {
        var path = Path.Combine(Dir(modRoot), TableFile);
        if (!File.Exists(path))
        {
            return true;
        }

        try
        {
            return JsonNode.Parse(File.ReadAllText(path))?["_studio"] is not null;
        }
        catch (JsonException)
        {
            return false;
        }
    }

    /// <summary>The mod's script id in the Studio's language, or null (none, or written with another table).</summary>
    public static string? Read(string modRoot, int id) =>
        TableIsOurs(modRoot) && File.Exists(FileOf(modRoot, id)) ? File.ReadAllText(FileOf(modRoot, id)).Replace("\r", "") : null;

    /// <summary>Checks a script as the engine will: the bytes, or a <see cref="FormatException"/> naming the line.</summary>
    public static byte[] Assemble(string text, int id)
    {
        // a battle past 255 (a mod's own): Meda2 ReCore writes it as its Robattle 0x89, a byte longer (2-byte battle)
        var wide = 0;
        text = WideBattle().Replace(text, m =>
        {
            var n = int.Parse(m.Groups[2].Value);
            if (n is < 256 or > ModBattles.MaxId)
            {
                return m.Value;
            }

            wide++;
            return m.Groups[1].Value + "0";
        });
        var bytes = ScriptText.Assemble(ModBank().Replace(text, m => m.Groups[1].Value + "224"), $"events/{id:D4}.evt");
        if (wide > 0)
        {
            bytes = [.. bytes, .. new byte[wide]]; // the size the engine's bytes have (only the length is used)
        }

        return bytes.Length > MaxBytes ? throw new FormatException($"events/{id:D4}.evt: {bytes.Length} bytes, past the {MaxBytes} a script can have") : bytes;
    }

    /// <summary>Writes events/NNNN.evt (and the Studio's table). Throws <see cref="FormatException"/> on an error.</summary>
    public static void Save(string modRoot, int id, string text)
    {
        if (!TableIsOurs(modRoot))
        {
            throw new InvalidOperationException("events/_opcodes.json is another table (not the Studio's): edit those scripts in a text editor.");
        }

        Assemble(text, id);
        Directory.CreateDirectory(Dir(modRoot));
        File.WriteAllText(Path.Combine(Dir(modRoot), TableFile), Table().ToJsonString(new JsonSerializerOptions { WriteIndented = true }) + "\n");
        File.WriteAllText(FileOf(modRoot, id), text.Replace("\r", "").TrimEnd('\n') + "\n");
    }

    /// <summary>The mod goes back to the game's script id.</summary>
    public static void Remove(string modRoot, int id)
    {
        File.Delete(FileOf(modRoot, id));
        if (Ids(modRoot).Count == 0 && TableIsOurs(modRoot))
        {
            File.Delete(Path.Combine(Dir(modRoot), TableFile));
        }
    }

    /// <summary>
    /// A script written with the mod's own table (not the Studio's), checked by Meda2 ReCore's assembler (--evt-asm):
    /// "ok" and the bytes' count, or its error (the file and the line).
    /// </summary>
    public static (bool Ok, string Said) EngineCheck(string exe, string modRoot, int id, string text)
    {
        if (!File.Exists(exe))
        {
            return (false, $"Meda2 ReCore not found ({exe})");
        }

        var dir = Path.Combine(Path.GetTempPath(), "mbs_evt_" + Guid.NewGuid().ToString("N"));
        try
        {
            Directory.CreateDirectory(Path.Combine(dir, "out"));
            File.Copy(Path.Combine(Dir(modRoot), TableFile), Path.Combine(dir, TableFile));
            File.WriteAllText(Path.Combine(dir, $"{id:D4}.evt"), text);
            var psi = new System.Diagnostics.ProcessStartInfo(exe)
            {
                WorkingDirectory = Path.GetDirectoryName(exe)!, UseShellExecute = false, CreateNoWindow = true, RedirectStandardOutput = true,
                ArgumentList = { "--evt-asm", dir, Path.Combine(dir, "out") },
            };
            using var p = System.Diagnostics.Process.Start(psi)!;
            var said = p.StandardOutput.ReadToEnd().Trim().Split('\n').LastOrDefault()?.Trim() ?? "";
            p.WaitForExit();
            var bin = Path.Combine(dir, "out", $"{id:D4}.bin");
            return said.StartsWith("ok", StringComparison.Ordinal) && File.Exists(bin)
                ? (true, $"OK: {new FileInfo(bin).Length} bytes (Meda2 ReCore's assembler, the mod's table).")
                : (false, said.Length > 0 ? said : "no answer");
        }
        finally
        {
            Directory.Delete(dir, true);
        }
    }

    /// <summary>"message mod, 7" → the message bank of a line is the mod's (key 7 of messages.txt).</summary>
    public static bool IsModBank(string arg) => arg.Trim() == "mod";

    // "message mod, 7" / "skip_message mod, 7": the bank argument (the first) is the word mod
    [GeneratedRegex(@"^(\s*(?:message|skip_message)\s+)mod(?=\s*,)", RegexOptions.Multiline)]
    private static partial Regex ModBank();

    [GeneratedRegex(@"(^[ \t]*robattle[ \t]+)(\d+)(?=[ \t]*,)", RegexOptions.Multiline)]
    private static partial Regex WideBattle();
}
