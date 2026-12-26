using System.Text.Json;
using System.Text.Json.Nodes;

namespace Medabots.Studio;

/// <summary>
/// Per-user settings (%APPDATA%/Meda2Studio/settings.json; the folder of the old name, MedabotsStudio, is copied on the
/// first start): where the engine template and the toolchain are, the
/// emulator, recent projects. Defaults are this development machine's until the toolchain ships with the Studio (F8).
/// </summary>
public sealed class StudioSettings
{
    private static readonly string AppData = Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData);
    private static readonly string FilePath = Path.Combine(AppData, "Meda2Studio", "settings.json");
    private static readonly string OldDir = Path.Combine(AppData, "MedabotsStudio");

    public string TemplateDir { get; set; } = @"D:\claude-brain\Medabots\build\scratch\studio_engine";
    public string OverlayDir { get; set; } = Path.Combine(AppContext.BaseDirectory, "engine", "overlay");
    public string MakeCommand { get; set; } =
        "\"C:/Program Files/Git/bin/bash.exe\" D:/claude-brain/Medabots/build/scratch/studio_make.sh {tree} all";
    public string Emulator { get; set; } = @"C:\Program Files\mGBA\mGBA.exe";
    public List<string> Recent { get; set; } = [];

    /// <summary>Meda2 ReCore (the native port): Play runs it with --playtest on the open mod.</summary>
    public string NativeExe { get; set; } = FindNative() ?? DevNativeExe;

    private const string DevNativeExe = @"D:\claude-brain\Medabots\build\scratch\native_mods\build_native\medabots_ja_fontes.exe";

    /// <summary>The release's layout: the Studio in meda2recore-&lt;version&gt;/studio, the game one folder up (or beside it).</summary>
    private static string? FindNative()
    {
        var here = AppContext.BaseDirectory;
        return new[] { Path.Combine(here, "meda2recore.exe"), Path.Combine(here, "..", "meda2recore.exe") }
            .Select(Path.GetFullPath).FirstOrDefault(File.Exists);
    }

    /// <summary>The player's original ROM, for a mod: the base game's maps, NPC sprites and font. Empty: none.</summary>
    public string BaseRom { get; set; } = "";

    /// <summary>The translation project (its translation/&lt;lang&gt;/text/tables): the game's names in es, pt-BR, ja for the Glossary.</summary>
    public string TranslationDir { get; set; } = Directory.Exists(DevTranslationDir) ? DevTranslationDir : BundledGlossary;

    private const string DevTranslationDir = @"D:\claude-brain\Medabots-Translation";

    /// <summary>The release's copy of the Glossary's tables (tools/package_release.py), laid out as the translation project.</summary>
    private static readonly string BundledGlossary = Path.Combine(AppContext.BaseDirectory, "glossary");

    public static StudioSettings Load()
    {
        var s = new StudioSettings();
        Medabots.Data.Project.SettingsFolder.CopyOld(OldDir, Path.GetDirectoryName(FilePath)!);
        if (!File.Exists(FilePath))
        {
            return s;
        }

        var j = JsonNode.Parse(File.ReadAllText(FilePath))!;
        s.TemplateDir = (string?)j["template_dir"] ?? s.TemplateDir;
        s.OverlayDir = (string?)j["overlay_dir"] ?? s.OverlayDir;
        s.MakeCommand = (string?)j["make_command"] ?? s.MakeCommand;
        s.Emulator = (string?)j["emulator"] ?? s.Emulator;
        // a saved path that is gone (the folder moved, a new release unzipped elsewhere): the game next to the Studio
        s.NativeExe = (string?)j["native_exe"] is { } exe && (File.Exists(exe) || FindNative() is null) ? exe : s.NativeExe;
        s.BaseRom = (string?)j["base_rom"] ?? s.BaseRom;
        s.TranslationDir = (string?)j["translation_dir"] is { } tr && Directory.Exists(tr) ? tr : s.TranslationDir;
        s.Recent = j["recent"]?.AsArray().Select(n => (string)n!).ToList() ?? [];
        return s;
    }

    public void Save()
    {
        Directory.CreateDirectory(Path.GetDirectoryName(FilePath)!);
        File.WriteAllText(FilePath, new JsonObject
        {
            ["template_dir"] = TemplateDir, ["overlay_dir"] = OverlayDir, ["make_command"] = MakeCommand,
            ["emulator"] = Emulator, ["native_exe"] = NativeExe, ["base_rom"] = BaseRom, ["translation_dir"] = TranslationDir, ["recent"] = new JsonArray(Recent.Select(r => (JsonNode)r).ToArray()),
        }.ToJsonString(new JsonSerializerOptions { WriteIndented = true }));
    }

    public void Remember(string project)
    {
        Recent.Remove(project);
        Recent.Insert(0, project);
        if (Recent.Count > 10)
        {
            Recent.RemoveRange(10, Recent.Count - 10);
        }

        Save();
    }
}
