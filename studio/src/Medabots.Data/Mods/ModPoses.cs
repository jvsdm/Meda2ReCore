using Medabots.Data.Graphics;

namespace Medabots.Data.Mods;

/// <summary>A pose of the mod (anim/poses/&lt;key&gt;.json); <see cref="Error"/> set when the file is not a valid pose.</summary>
public sealed record ModPose(string Key, PoseScript? Script, string? Error);

/// <summary>
/// A Meda2 ReCore mod's own battle poses (Medabots-Native docs/MODS.md "Poses"): anim/poses/&lt;key&gt;.json. A move of
/// the mod names one in the place of a pose line ("actor_pose 0, 3, uppercut, 5, 3, uppercut, 4"). Keys as ModMoves'.
/// </summary>
public static class ModPoses
{
    /// <summary>Poses the mods on may have in all (the pose lines past the game's).</summary>
    public const int Max = 81;

    public static string Dir(string modRoot) => Path.Combine(modRoot, "anim", "poses");

    public static string FileOf(string modRoot, string key) => Path.Combine(Dir(modRoot), key + ".json");

    private static IEnumerable<string> Files(string modRoot) =>
        Directory.Exists(Dir(modRoot)) ? Directory.EnumerateFiles(Dir(modRoot), "*.json").Order(StringComparer.OrdinalIgnoreCase) : [];

    public static HashSet<string> Keys(string modRoot) => Files(modRoot).Select(f => Path.GetFileNameWithoutExtension(f).ToLowerInvariant()).ToHashSet();

    /// <summary>The mod's poses, by key (lower case), in name order.</summary>
    public static List<ModPose> Load(string modRoot)
    {
        var list = new List<ModPose>();
        foreach (var f in Files(modRoot))
        {
            var key = Path.GetFileNameWithoutExtension(f).ToLowerInvariant();
            try
            {
                list.Add(new ModPose(key, PoseScript.FromJson(File.ReadAllText(f)), null));
            }
            catch (Exception e) when (e is FormatException or System.Text.Json.JsonException)
            {
                list.Add(new ModPose(key, null, $"anim/poses/{Path.GetFileName(f)}: {e.Message}"));
            }
        }

        return list;
    }

    /// <summary>The poses of <paramref name="game"/> and the mod's valid ones.</summary>
    public static BotPoses Of(BotPoses game, string modRoot) =>
        game.WithMod(Load(modRoot).Where(p => p.Script is not null).Select(p => (p.Key, p.Script!)).ToList());

    public static void Save(string modRoot, string key, PoseScript pose)
    {
        Directory.CreateDirectory(Dir(modRoot));
        File.WriteAllText(FileOf(modRoot, key), pose.ToJson());
    }

    public static void Delete(string modRoot, string key) => File.Delete(FileOf(modRoot, key));

    /// <summary>The mod's moves that name pose <paramref name="key"/>.</summary>
    public static List<string> UsedBy(string modRoot, string key) => ModMoves.Load(modRoot)
        .Where(m => m.Script?.Commands.Any(c => c.Poses?.Any(p => string.Equals(p, key, StringComparison.OrdinalIgnoreCase)) == true) == true)
        .Select(m => m.Key).ToList();
}
