using Medabots.Data.Graphics;

namespace Medabots.Data.Mods;

/// <summary>A move of the mod (anim/seq/&lt;key&gt;.json); <see cref="Error"/> set when the file is not a valid script.</summary>
public sealed record ModMove(string Key, MoveScript? Script, string? Error);

/// <summary>
/// A Meda2 ReCore mod's own battle moves (Medabots-Native docs/MODS.md "Moves"): anim/seq/&lt;key&gt;.json, in the
/// format of ../Medabots/data/anim/seq. A part plays one with "anim": "&lt;key&gt;".
/// </summary>
public static class ModMoves
{
    public static string Dir(string modRoot) => Path.Combine(modRoot, "anim", "seq");

    public static string FileOf(string modRoot, string key) => Path.Combine(Dir(modRoot), key + ".json");

    /// <summary>A key Meda2 ReCore takes: letters, digits, _ or -, at most 31 characters (lower case on read).</summary>
    public static bool ValidKey(string key) =>
        key.Length is > 0 and < 32 && key.All(c => char.IsAsciiLetterOrDigit(c) || c is '_' or '-');

    /// <summary>The mod's moves, by key (lower case), in name order.</summary>
    public static List<ModMove> Load(string modRoot)
    {
        var list = new List<ModMove>();
        if (!Directory.Exists(Dir(modRoot)))
        {
            return list;
        }

        var poses = ModPoses.Keys(modRoot);
        foreach (var f in Directory.EnumerateFiles(Dir(modRoot), "*.json").Order(StringComparer.OrdinalIgnoreCase))
        {
            var key = Path.GetFileNameWithoutExtension(f).ToLowerInvariant();
            try
            {
                list.Add(new ModMove(key, MoveScript.FromJson(File.ReadAllText(f), poses), null));
            }
            catch (Exception e) when (e is FormatException or System.Text.Json.JsonException)
            {
                list.Add(new ModMove(key, null, $"anim/seq/{Path.GetFileName(f)}: {e.Message}"));
            }
        }

        return list;
    }

    public static void Save(string modRoot, string key, MoveScript script)
    {
        script.Check();
        Directory.CreateDirectory(Dir(modRoot));
        File.WriteAllText(FileOf(modRoot, key), script.ToJson());
    }

    public static void Delete(string modRoot, string key) => File.Delete(FileOf(modRoot, key));
}
