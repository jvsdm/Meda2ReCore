using System.Diagnostics;
using System.Text.Json;
using System.Text.Json.Nodes;
using Medabots.Data.Build;
using Medabots.Data.Formats;
using Medabots.Data.Maps;
using Medabots.Data.Mods;
using Medabots.Data.Rom;

namespace Medabots.Data.Project;

/// <summary>
/// A Studio project: a copy of the engine template (the decomp + overlay) with the user's ROM as baserom.gba, the
/// resources extracted next to it (pret layout) and project.json. Create, open, save and build.
/// </summary>
public sealed class StudioProject
{
    public required string Root { get; init; }
    public required string Name { get; set; }
    /// <summary>The original the project starts from; null for a mod opened without the player's ROM.</summary>
    public BaseGame? Base { get; init; }
    public required AreaSet Areas { get; init; }

    /// <summary>A mod of Meda2 ReCore (the native port): the mod folder is the project, saving writes the mod's files.</summary>
    public NativeMod? Mod { get; init; }

    public bool IsMod => Mod is not null;

    private StampBook? _stamps;

    /// <summary>The project's stamps (pieces of map to paint again): studio/stamps.json of a mod, stamps.json of a ROM project.</summary>
    public StampBook Stamps => _stamps ??= StampBook.Load(Mod is not null ? Path.Combine(Root, "studio", "stamps.json") : Path.Combine(Root, "stamps.json"));

    /// <summary>The player's original ROM: baserom.gba of a GBA project, the ROM chosen in the settings for a mod.</summary>
    public string? BaseRomFile { get; init; }

    /// <summary>Layers (by name) changed since the last save.</summary>
    public HashSet<string> DirtyLayers { get; } = [];

    /// <summary>
    /// A mod's base game, untouched: its 192 maps to take pieces and tilesets from, even those the mod's maps replace
    /// (a total conversion has its own at the same numbers). Null without the original ROM, and for a ROM project.
    /// </summary>
    public AreaSet? Library { get; init; }

    /// <summary>Areas whose map.json / collision changed since the last save (records, ownership, properties).</summary>
    public HashSet<int> DirtyAreas { get; } = [];

    public bool HasChanges => DirtyLayers.Count > 0 || DirtyAreas.Count > 0 || LayoutChanged || (_story?.HasChanges ?? false) || (_database?.HasChanges ?? false);

    private ProjectDatabase? _database;

    /// <summary>The Medabots and their parts (data/medabots), loaded the first time they are needed.</summary>
    public ProjectDatabase Database => _database ??= ProjectDatabase.Load(Root);

    private ProjectStory? _story;

    /// <summary>
    /// Map scripts and messages (data/scripts, data/text), loaded the first time they are needed. In a mod, the base
    /// game's as its ROM has them (read only: a mod's scripts are its events/NNNN.evt, see <see cref="Mods.ModEvents"/>).
    /// </summary>
    public ProjectStory Story => _story ??= IsMod
        ? ProjectStory.FromRom(File.ReadAllBytes(BaseRomFile ?? throw new InvalidOperationException("The mod's base ROM is not set (Settings).")))
        : ProjectStory.Load(Root);

    /// <summary>Maps or graphics were added: rom_layout.json (the list of graphics) is written again on save.</summary>
    public bool LayoutChanged { get; set; }

    public string RomPath => Path.Combine(Root, "medabots_rokusho.gba");

    private FieldSprites? _sprites;

    /// <summary>
    /// Field sprite sheets and character names, from the base ROM (sprites become project files in F5); a mod's
    /// sheets/NNN.png over them (<see cref="SpriteWarnings"/>: the ones the game would refuse).
    /// </summary>
    public FieldSprites? Sprites
    {
        get
        {
            if (_sprites is null && Base is { } b && BaseRomFile is { } f && File.Exists(f))
            {
                _sprites = FieldSprites.For(b, File.ReadAllBytes(f));
                if (_sprites is not null && Mod is { } mod)
                {
                    SpriteWarnings = _sprites.AddModSheets(Path.Combine(mod.Root, "sheets"));
                }
            }

            return _sprites;
        }
    }

    public List<string> SpriteWarnings { get; private set; } = [];

    /// <summary>The mod's sheets/ changed: read again the next time.</summary>
    public void ReloadSprites() => _sprites = null;
    public string OutputFolder => Path.Combine(Root, "out");

    private Text.GameFont? _font;
    private bool _fontRead;

    /// <summary>The message font of the base ROM (for the text box preview); null for versions not mapped yet.</summary>
    public Text.GameFont? Font
    {
        get
        {
            if (!_fontRead)
            {
                _fontRead = true;
                _font = Base is { } b && BaseRomFile is { } f && File.Exists(f) ? Text.GameFont.For(b, File.ReadAllBytes(f)) : null;
            }

            return _font;
        }
    }

    /// <summary>Copies the template, the ROM and extracts the resources. The ROM must be an untouched original.</summary>
    public static StudioProject Create(string romPath, string root, string templateDir, string overlayDir, IProgress<string>? progress = null)
    {
        var rom = File.ReadAllBytes(romPath);
        var id = RomIdentity.Read(rom);
        if (id.Base is not { } game)
        {
            throw new InvalidDataException(id.LooksLike is { } l
                ? $"This ROM is a modified {l.Name}. A project starts from an untouched original."
                : "This is not a Medabots / Medarot 2 Core ROM the Studio knows.");
        }

        if (AreaTables.For(game) is null)
        {
            throw new NotSupportedException($"{game.Name}: the engine does not build this version yet (planned in F6).");
        }

        if (Directory.Exists(root) && Directory.EnumerateFileSystemEntries(root).Any())
        {
            throw new IOException($"The folder is not empty: {root}");
        }

        progress?.Report("Copying the engine…");
        CopyTree(templateDir, root, skip: ["build", ".git"]);
        CopyTree(overlayDir, root, skip: []);
        foreach (var built in Directory.GetFiles(root, "medabots_rokusho.*"))
        {
            File.Delete(built);
        }

        File.Copy(romPath, Path.Combine(root, "baserom.gba"), overwrite: true);
        progress?.Report("Extracting the maps…");
        var set = AreaCodec.Extract(rom, game);
        NameAreas(set, game);
        ProjectMaps.Write(set, root);
        progress?.Report("Extracting the events and messages…");
        ProjectStory.Write(rom, root);
        progress?.Report("Extracting the Medabots…");
        ProjectDatabase.Write(rom, root);
        var project = new StudioProject { Root = root, Name = Path.GetFileName(Path.GetFullPath(root)), Base = game, Areas = set, BaseRomFile = Path.Combine(root, "baserom.gba") };
        project.SaveManifest();
        return project;
    }

    public static StudioProject Open(string root)
    {
        var json = JsonNode.Parse(File.ReadAllText(Path.Combine(root, "project.json")))!;
        var game = RomIdentity.BaseGames.First(g => g.Id == (string)json["base_game"]!);
        var project = new StudioProject { Root = root, Name = (string)json["name"]!, Base = game, Areas = ProjectMaps.Read(root), BaseRomFile = Path.Combine(root, "baserom.gba") };
        foreach (var a in project.Areas.Areas.Where(a => a.Title is null))
        {
            project.DirtyAreas.Add(a.Id);       // projects made before the names: saved with them on the next save
        }

        NameAreas(project.Areas, game);
        return project;
    }

    /// <summary>
    /// Opens a mod of Meda2 ReCore (a folder with manifest.json). With the player's original ROM the base game's areas
    /// come along (a mod over the game can paint them); without it only the mod's areas are there.
    /// </summary>
    public static StudioProject OpenMod(string root, string? romPath)
    {
        BaseGame? game = null;
        AreaSet? baseSet = null;
        AreaSet? library = null;
        if (romPath is not null && File.Exists(romPath))
        {
            var rom = File.ReadAllBytes(romPath);
            game = RomIdentity.Read(rom).Base;
            if (game is not null && AreaTables.For(game) is not null)
            {
                baseSet = AreaCodec.Extract(rom, game);
                NameAreas(baseSet, game);
                library = AreaCodec.Extract(rom, game);      // the game's maps as they are, apart from the mod's
                NameAreas(library, game);
            }
        }

        var mod = NativeMod.Open(root, baseSet);
        foreach (var id in mod.ModAreas)
        {
            mod.Areas.Areas[id].Title = mod.AreaTitle(id);
        }

        return new StudioProject
        {
            Root = root, Name = mod.Name, Base = game, Areas = mod.Areas, Mod = mod, BaseRomFile = game is null ? null : romPath, Library = library,
        };
    }

    /// <summary>A new mod in an empty folder (see <see cref="NativeMod.Create"/>), opened.</summary>
    public static StudioProject CreateMod(string root, string id, string name, string author, string? romPath)
    {
        NativeMod.Create(root, id, name, author, null);
        return OpenMod(root, romPath);
    }

    /// <summary>Maps without a name get the catalog's (Catalog/MapNames).</summary>
    private static void NameAreas(AreaSet set, BaseGame game)
    {
        var names = Catalog.MapNames.For(game.Id);
        foreach (var a in set.Areas.Where(a => a.Title is null))
        {
            a.Title = names is not null && a.Id < names.Count ? names[a.Id] : null;
        }
    }

    public void SaveManifest() =>
        File.WriteAllText(Path.Combine(Root, "project.json"), new JsonObject
        {
            ["format"] = 1, ["name"] = Name, ["base_game"] = Base!.Id, ["base_sha1"] = Base.Sha1,
        }.ToJsonString(new JsonSerializerOptions { WriteIndented = true }) + "\n");

    /// <summary>Writes the changed layers back to data/layers.</summary>
    public void Save()
    {
        if (Mod is not null)
        {
            Mod.Save(DirtyAreas, DirtyLayers);
            DirtyLayers.Clear();
            DirtyAreas.Clear();
            LayoutChanged = false;
            return;
        }

        foreach (var name in DirtyLayers)
        {
            ProjectMaps.WriteLayer(Root, name, Areas.GfxData[name]);
        }

        foreach (var id in DirtyAreas)
        {
            ProjectMaps.WriteArea(Areas, Areas.Areas[id], Root);
        }

        if (LayoutChanged)
        {
            ProjectMaps.WriteLayout(Areas, Root);
            LayoutChanged = false;
        }

        _story?.Save(Root);
        _database?.Save(Root);
        DirtyLayers.Clear();
        DirtyAreas.Clear();
    }

    /// <summary>
    /// Saves, puts the areas into the engine tree and runs <paramref name="make"/> (a command line that builds the tree
    /// given as {tree}). Returns the ROM and writes out/&lt;name&gt;.gba and out/&lt;name&gt;.bps (.ups and .ips too).
    /// </summary>
    public async Task<BuildResult> BuildAsync(string make, IProgress<string>? progress = null, CancellationToken cancel = default)
    {
        Save();
        progress?.Report("Generating the map data…");
        MapsInstaller.Install(Root, Areas);
        progress?.Report("Generating the events and messages…");
        StoryInstaller.Install(Root, Story.Scripts, Story.Text);
        progress?.Report("Generating the Medabot database…");
        DatabaseInstaller.Install(Root, Database.Bots, BotsInstaller.Prepared(Root));
        BotsInstaller.Install(Root, Database.Bots);
        progress?.Report("Generating the Robattles…");
        BattlesInstaller.Install(Root, Database.Bots);
        progress?.Report("Building the ROM…");
        var log = new System.Text.StringBuilder();
        var parts = SplitCommand(make.Replace("{tree}", Root));
        var psi = new ProcessStartInfo(parts[0]) { RedirectStandardOutput = true, RedirectStandardError = true, UseShellExecute = false, CreateNoWindow = true };
        foreach (var p in parts.Skip(1))
        {
            psi.ArgumentList.Add(p);
        }

        using var proc = Process.Start(psi)!;
        proc.OutputDataReceived += (_, e) => { if (e.Data is not null) { lock (log) { log.AppendLine(e.Data); } } };
        proc.ErrorDataReceived += (_, e) => { if (e.Data is not null) { lock (log) { log.AppendLine(e.Data); } } };
        proc.BeginOutputReadLine();
        proc.BeginErrorReadLine();
        await proc.WaitForExitAsync(cancel);
        if (proc.ExitCode != 0 || !File.Exists(RomPath))
        {
            return new BuildResult(false, null, null, log.ToString());
        }

        Directory.CreateDirectory(OutputFolder);
        var rom = Path.Combine(OutputFolder, Name + ".gba");
        File.Copy(RomPath, rom, overwrite: true);
        var patch = Path.Combine(OutputFolder, Name + ".bps");
        var (baseBytes, romBytes) = (File.ReadAllBytes(Path.Combine(Root, "baserom.gba")), File.ReadAllBytes(rom));
        File.WriteAllBytes(patch, Bps.Create(baseBytes, romBytes));
        // the same patch as UPS and IPS, for the patchers players already have (IPS: a ROM up to 16 MiB)
        File.WriteAllBytes(Path.ChangeExtension(patch, ".ups"), Ups.Create(baseBytes, romBytes));
        if (romBytes.Length <= Ips.MaxSize)
        {
            File.WriteAllBytes(Path.ChangeExtension(patch, ".ips"), Ips.Create(baseBytes, romBytes));
        }
        progress?.Report("Done.");
        return new BuildResult(true, rom, patch, log.ToString());
    }

    private static List<string> SplitCommand(string command)
    {
        var parts = new List<string>();
        var cur = new System.Text.StringBuilder();
        var quoted = false;
        foreach (var c in command)
        {
            if (c == '"')
            {
                quoted = !quoted;
            }
            else if (c == ' ' && !quoted)
            {
                if (cur.Length > 0)
                {
                    parts.Add(cur.ToString());
                    cur.Clear();
                }
            }
            else
            {
                cur.Append(c);
            }
        }

        if (cur.Length > 0)
        {
            parts.Add(cur.ToString());
        }

        return parts;
    }

    private static void CopyTree(string from, string to, string[] skip)
    {
        Directory.CreateDirectory(to);
        foreach (var dir in Directory.GetDirectories(from))
        {
            if (!skip.Contains(Path.GetFileName(dir)))
            {
                CopyTree(dir, Path.Combine(to, Path.GetFileName(dir)), []);
            }
        }

        foreach (var file in Directory.GetFiles(from))
        {
            File.Copy(file, Path.Combine(to, Path.GetFileName(file)), overwrite: true);
        }
    }
}

public sealed record BuildResult(bool Ok, string? Rom, string? Patch, string Log);
