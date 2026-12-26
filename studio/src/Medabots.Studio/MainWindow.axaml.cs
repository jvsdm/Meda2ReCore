using System.Diagnostics;
using System.Runtime.InteropServices;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Input;
using Avalonia.Interactivity;
using Avalonia.Media;
using Avalonia.Media.Imaging;
using Avalonia.Platform;
using Avalonia.Platform.Storage;
using Avalonia.Threading;
using Medabots.Data.Gba;
using Medabots.Data.Maps;
using Medabots.Data.Project;
using Medabots.Data.Rom;

namespace Medabots.Studio;

/// <summary>
/// The Studio shell and the map editor. This file: project (new, open, save, build, play), map list, drawing
/// with overlays, pan and zoom. Tools and undo: MainWindow.Tools.cs. Events: MainWindow.Events.cs.
/// </summary>
public partial class MainWindow : Window
{
    private readonly StudioSettings _settings = StudioSettings.Load();
    private StudioProject? _project;
    private Area? _area;
    private List<Area> _allAreas = [];

    /// <summary>The maps the picker lists: all, or for a mod its own and the base game's that exist.</summary>
    private List<Area> _pickable = [];

    /// <summary>The last tile (16 px) clicked on the map: where Play puts the player.</summary>
    private (int X, int Y)? _lastTile;
    private Point? _panFrom;
    private Vector _panOffset;

    public MainWindow() : this([])
    {
    }

    public MainWindow(string[] args)
    {
        InitializeComponent();
        MapPicker.Picked += OnMapPicked;
        PiecesFrom.Picked += OnPieceSourcePicked;
        MapScroll.AddHandler(PointerWheelChangedEvent, OnWheel, RoutingStrategies.Tunnel);
        MapScroll.AddHandler(PointerPressedEvent, OnPanStart, RoutingStrategies.Tunnel);
        MapScroll.AddHandler(PointerMovedEvent, OnPanMove, RoutingStrategies.Tunnel);
        MapScroll.AddHandler(PointerReleasedEvent, OnPanEnd, RoutingStrategies.Tunnel);
        AddHandler(KeyDownEvent, OnKey, RoutingStrategies.Tunnel);
        CollisionList.ItemsSource = Enumerable.Range(0, 36).Select(CollisionLabel).ToList();
        CollisionList.SelectedIndex = 1;
        ApplyZoom();
        if (args.Length > 0 && (File.Exists(Path.Combine(args[0], "project.json")) || File.Exists(Path.Combine(args[0], "manifest.json"))))
        {
            Dispatcher.UIThread.Post(() => _ = LoadProject(args[0]));
        }
    }

    // ---- project ----

    private async void OnNew(object? sender, RoutedEventArgs e)
    {
        var roms = await StorageProvider.OpenFilePickerAsync(new FilePickerOpenOptions
        {
            Title = "Your original ROM (Medabots / Medarot 2 Core)",
            FileTypeFilter = [new FilePickerFileType("GBA ROM") { Patterns = ["*.gba"] }],
        });
        if (roms.Count == 0 || roms[0].TryGetLocalPath() is not { } rom)
        {
            return;
        }

        var folders = await StorageProvider.OpenFolderPickerAsync(new FolderPickerOpenOptions { Title = "An empty folder for the project" });
        if (folders.Count == 0 || folders[0].TryGetLocalPath() is not { } dir)
        {
            return;
        }

        Status("Creating the project…");
        try
        {
            var progress = new Progress<string>(Status);
            var project = await Task.Run(() => StudioProject.Create(rom, dir, _settings.TemplateDir, _settings.OverlayDir, progress));
            Show(project);
        }
        catch (Exception ex) when (ex is IOException or InvalidDataException or NotSupportedException or UnauthorizedAccessException)
        {
            Status("Could not create the project: " + ex.Message);
        }
    }

    private async void OnOpen(object? sender, RoutedEventArgs e)
    {
        var folders = await StorageProvider.OpenFolderPickerAsync(new FolderPickerOpenOptions { Title = "Project folder (with project.json)" });
        if (folders.Count > 0 && folders[0].TryGetLocalPath() is { } dir)
        {
            await LoadProject(dir);
        }
    }

    // ---- mods of Meda2 ReCore ----

    private async void OnOpenMod(object? sender, RoutedEventArgs e)
    {
        var folders = await StorageProvider.OpenFolderPickerAsync(new FolderPickerOpenOptions { Title = "Mod folder (with manifest.json)" });
        if (folders.Count > 0 && folders[0].TryGetLocalPath() is { } dir)
        {
            await LoadProject(dir);
        }
    }

    private async void OnNewMod(object? sender, RoutedEventArgs e)
    {
        var dialog = new NewModDialog();
        if (await dialog.ShowDialog<bool>(this) != true)
        {
            return;
        }

        var folders = await StorageProvider.OpenFolderPickerAsync(new FolderPickerOpenOptions
        {
            Title = $"Where the mod goes (a folder \"{dialog.ModId}\" is made in it; the game's mods folder plays it at once)",
        });
        if (folders.Count == 0 || folders[0].TryGetLocalPath() is not { } parent)
        {
            return;
        }

        if (!File.Exists(_settings.BaseRom) && !await PickBaseRom())
        {
            Status("A new mod starts from the game's maps: pick your original ROM (File > Your original ROM).");
            return;
        }

        Status("Creating the mod…");
        try
        {
            var root = Path.Combine(parent, dialog.ModId);
            Show(await Task.Run(() => StudioProject.CreateMod(root, dialog.ModId, dialog.ModName, dialog.Author, _settings.BaseRom)));
        }
        catch (Exception ex) when (ex is IOException or InvalidDataException or UnauthorizedAccessException)
        {
            Status("Could not create the mod: " + ex.Message);
        }
    }

    /// <summary>
    /// The mod as a .zip to share (Mods/ModPackage): saved, checked by Meda2 ReCore (a mod the game refuses is not
    /// packaged), then one folder named by its id, to unzip into the game's mods/ folder.
    /// </summary>
    /// <summary>The mod's files as they are now, a dated .zip kept in studio/snapshots/ (20 kept): a cheap history.</summary>
    private void OnSnapshotMod(object? sender, RoutedEventArgs e)
    {
        if (_project is not { IsMod: true } || _project.Mod is not { } mod)
        {
            Status("Open a mod first.");
            return;
        }

        try
        {
            var path = Medabots.Data.Mods.ModPackage.Snapshot(mod.Root, mod.Id);
            Status($"Snapshot: studio/snapshots/{Path.GetFileName(path)}" + (_project.HasChanges ? " (of the saved files: Ctrl+S first to include the unsaved changes)" : "")
                + $"; {Medabots.Data.Mods.ModPackage.Snapshots(mod.Root).Count} kept. Compare with another mod folder… reads an unzipped one.");
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
        {
            Status($"Snapshot: {ex.Message}");
        }
    }

    private async void OnPackageMod(object? sender, RoutedEventArgs e)
    {
        if (_project is not { IsMod: true } || _project.Mod is not { } mod)
        {
            Status("Open a mod first: a ROM project is shared as a patch (Build).");
            return;
        }

        if (_project.HasChanges)
        {
            Status("Save the mod first (Ctrl+S): the package is made from the files.");
            return;
        }

        if (File.Exists(_settings.NativeExe))
        {
            var (ok, said) = await RunNative("--mod-check", mod.Root);
            if (!ok || said.StartsWith("error", StringComparison.Ordinal))
            {
                Status($"Not packaged: Meda2 ReCore refuses the mod ({said}).");
                return;
            }
        }

        var version = ((string?)mod.Manifest["version"] ?? "").Trim();
        var file = await StorageProvider.SaveFilePickerAsync(new Avalonia.Platform.Storage.FilePickerSaveOptions
        {
            Title = "Package the mod", SuggestedFileName = version.Length > 0 ? $"{mod.Id}-{version}.zip" : $"{mod.Id}.zip",
            FileTypeChoices = [new Avalonia.Platform.Storage.FilePickerFileType("Zip") { Patterns = ["*.zip"] }],
        });
        if (file?.TryGetLocalPath() is not { } path)
        {
            return;
        }

        var (count, bytes) = Medabots.Data.Mods.ModPackage.Write(mod.Root, mod.Id, path);
        Status($"{Path.GetFileName(path)}: {count} files ({bytes / 1024} KB before compression), in a folder {mod.Id}/ to unzip into the game's mods/.");
    }

    /// <summary>A ROM project's lines (every bank) as a sheet to translate or proofread: Text/GameTextSheet.</summary>
    private async void OnExportGameLines(object? sender, RoutedEventArgs e)
    {
        if (_project is not { IsMod: false } project)
        {
            Status(_project is null ? "Open a ROM project first." : "A mod's own lines: Database → Lines, Export sheet.");
            return;
        }

        var file = await StorageProvider.SaveFilePickerAsync(new FilePickerSaveOptions
        {
            Title = "The game's lines as a sheet", SuggestedFileName = $"{project.Name}_game_lines.csv",
            FileTypeChoices = [new FilePickerFileType("CSV") { Patterns = ["*.csv"] }, new FilePickerFileType("PO (gettext: Poedit, Weblate)") { Patterns = ["*.po"] }],
        });
        if (file?.TryGetLocalPath() is { } path)
        {
            var n = await Task.Run(() => path.EndsWith(".po", StringComparison.OrdinalIgnoreCase)
                ? Medabots.Data.Text.GameTextSheet.ExportPo(project.Story, path)
                : Medabots.Data.Text.GameTextSheet.Export(project.Story, path));
            Status($"{n} lines in {Path.GetFileName(path)}. Edit the text column (| a new line, || a new box) and read it back.");
        }
    }

    private async void OnImportGameLines(object? sender, RoutedEventArgs e)
    {
        if (_project is not { IsMod: false } project)
        {
            Status(_project is null ? "Open a ROM project first." : "A mod's own lines: Database → Lines, Import sheet.");
            return;
        }

        var files = await StorageProvider.OpenFilePickerAsync(new FilePickerOpenOptions
        {
            Title = "A sheet of the game's lines (bank, id, text)",
            FileTypeFilter = [new FilePickerFileType("CSV or PO") { Patterns = ["*.csv", "*.po"] }],
        });
        if (files.Count == 0 || files[0].TryGetLocalPath() is not { } path)
        {
            return;
        }

        try
        {
            var r = path.EndsWith(".po", StringComparison.OrdinalIgnoreCase)
                ? Medabots.Data.Text.GameTextSheet.ImportPo(project.Story, path)
                : Medabots.Data.Text.GameTextSheet.Import(project.Story, path);
            var problems = r.Problems.Count == 0 ? "" : $"; {r.Problems.Count} refused, first: {r.Problems[0]}";
            Status($"{r.Changed} lines changed, {r.Same} already so{problems}. Save (Ctrl+S) writes them to data/text.");
        }
        catch (Exception ex) when (ex is FormatException or IOException)
        {
            Status($"{Path.GetFileName(path)}: {ex.Message}");
        }
    }

    /// <summary>Two Rokusho (USA) ROMs (a hack against the game, two builds): Rom/RomDiff. The first: this project's base ROM, or picked.</summary>
    private async void OnCompareRoms(object? sender, RoutedEventArgs e)
    {
        var gba = new FilePickerFileType("GBA ROM") { Patterns = ["*.gba"] };
        string? first = _project?.BaseRomFile is { } r && File.Exists(r) ? r : null;
        if (first is null)
        {
            var one = await StorageProvider.OpenFilePickerAsync(new FilePickerOpenOptions { Title = "The first ROM (before)", FileTypeFilter = [gba] });
            if (one.Count == 0 || one[0].TryGetLocalPath() is not { } p1)
            {
                return;
            }

            first = p1;
        }

        var two = await StorageProvider.OpenFilePickerAsync(new FilePickerOpenOptions { Title = $"The ROM to compare with {Path.GetFileName(first)}", FileTypeFilter = [gba] });
        if (two.Count == 0 || two[0].TryGetLocalPath() is not { } second)
        {
            return;
        }

        foreach (var f in new[] { first, second })
        {
            if (new FileInfo(f).Length < 0xC0 || Medabots.Data.Rom.RomIdentity.Read(File.ReadAllBytes(f)).LooksLike is not { Id: "rokusho-us" })
            {
                Status($"{Path.GetFileName(f)}: not Medabots Rokusho (USA) by its header; the names and tables are Rokusho's.");
            }
        }

        try
        {
            new ModDiffWindow(first, second, "Compare two ROMs",
                (x, y) => Medabots.Data.Rom.RomDiff.Compare(File.ReadAllBytes(x), File.ReadAllBytes(y))).Show(this);
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or InvalidDataException)
        {
            Status($"Compare two ROMs: {ex.Message}");
        }
    }

    /// <summary>The open mod against another folder of it (a contribution, an older version): Mods/ModDiff.</summary>
    private async void OnCompareMods(object? sender, RoutedEventArgs e)
    {
        if (_project is not { IsMod: true } || _project.Mod is not { } mod)
        {
            Status("Open a mod first: it is compared with another folder of a mod.");
            return;
        }

        var folders = await StorageProvider.OpenFolderPickerAsync(new FolderPickerOpenOptions { Title = "The other mod's folder (with manifest.json)" });
        if (folders.Count == 0 || folders[0].TryGetLocalPath() is not { } other)
        {
            return;
        }

        if (!File.Exists(Path.Combine(other, "manifest.json")))
        {
            Status("That folder has no manifest.json: it is not a mod.");
            return;
        }

        new ModDiffWindow(other, mod.Root).Show(this);
    }

    private async void OnPickBaseRom(object? sender, RoutedEventArgs e)
    {
        if (await PickBaseRom())
        {
            Status($"Original ROM: {_settings.BaseRom}. Mods opened from now on show the game's maps and sprites.");
        }
    }

    private async Task<bool> PickBaseRom()
    {
        var roms = await StorageProvider.OpenFilePickerAsync(new FilePickerOpenOptions
        {
            Title = "Your original ROM (Medabots / Medarot 2 Core): the base game of the mods",
            FileTypeFilter = [new FilePickerFileType("GBA ROM") { Patterns = ["*.gba"] }],
        });
        if (roms.Count == 0 || roms[0].TryGetLocalPath() is not { } rom)
        {
            return false;
        }

        var id = RomIdentity.Read(File.ReadAllBytes(rom));
        if (id.Base is not { } game || AreaTables.For(game) is null)
        {
            Status(id.Base is { } g ? $"{g.Name}: the Studio does not read this version's maps yet." : "This is not an original Medabots / Medarot 2 Core ROM.");
            return false;
        }

        _settings.BaseRom = rom;
        _settings.Save();
        return true;
    }

    private async Task LoadProject(string dir)
    {
        if (File.Exists(Path.Combine(dir, "manifest.json")))
        {
            Status("Opening the mod…");
            try
            {
                var mod = await Task.Run(() => StudioProject.OpenMod(dir, File.Exists(_settings.BaseRom) ? _settings.BaseRom : null));
                Show(mod);
                if (mod.Base is null)
                {
                    // the ROM's hash is checked when it is picked; a file swapped since then, or none, opens the mod alone
                    Status(File.Exists(_settings.BaseRom)
                        ? $"{Path.GetFileName(_settings.BaseRom)} is no longer an untouched Rokusho (USA) ROM: the mod opens without the game's maps, names and shops. Pick it again (File → Your original ROM)."
                        : "No original ROM: the mod opens without the game's maps, names and shops (File → Your original ROM).");
                }
            }
            catch (Exception ex) when (ex is IOException or InvalidDataException or System.Text.Json.JsonException or InvalidOperationException)
            {
                Status("Could not open the mod: " + ex.Message);
            }

            return;
        }

        if (!File.Exists(Path.Combine(dir, "project.json")))
        {
            Status("That folder has no project.json (a ROM project) or manifest.json (a mod of Meda2 ReCore).");
            return;
        }

        Status("Opening…");
        Show(await Task.Run(() =>
        {
            var p = StudioProject.Open(dir);
            _ = p.Story;                              // events and messages: read now, not on the first click
            _ = p.Database;
            return p;
        }));
    }

    private void Show(StudioProject project)
    {
        _project = project;
        _settings.Remember(project.Root);
        Title = project.Mod is { } mod
            ? $"Meda2Studio — mod {mod.Name} ({mod.Id}) for Meda2 ReCore{(project.Base is { } b ? $", over {b.Name}" : "")}"
            : $"Meda2Studio — {project.Name} ({project.Base?.Name})";
        _allAreas = project.Areas.Areas;
        _pickable = project.Mod is { } m ? _allAreas.Where(a => m.ModAreas.Contains(a.Id) || a.Tiles is not null).ToList() : _allAreas;
        _history.Clear();
        _future.Clear();
        _lastTile = null;
        SaveButton.IsEnabled = PlayButton.IsEnabled = true;
        BuildButton.IsEnabled = !project.IsMod;              // the game reads a mod's folder as it is
        FillMapPicker();
        if (_pickable.Count == 0)
        {
            _area = null;
            MapImage.Source = null;
            Status("The mod has no maps and no original ROM is set: File > Your original ROM, then open the mod again.");
            return;
        }

        var start = project.Mod?.FirstRuleset is { } rs && project.Mod.Start(rs) is { } st ? _pickable.FirstOrDefault(a => a.Id == st.Area) : null;
        SelectArea(start ?? _pickable[0]);
        Status(project.Mod is { } md
            ? $"Mod {md.Id}: {md.ModAreas.Count} maps of its own{(project.Base is null ? "" : $", {_pickable.Count - md.ModAreas.Count} of the game")}. Paint, Save (Ctrl+S), Play (F6)."
            : $"{project.Areas.Areas.Count} maps. Left button: tool, middle button: pan, Ctrl+wheel: zoom.");
        if (project.IsMod && NativeBuild.Warning(_settings.NativeExe) is { } old)
        {
            Status(old);
        }
    }

    private void OnSave(object? sender, RoutedEventArgs e)
    {
        if (_project is null)
        {
            return;
        }

        var (layers, areas) = (_project.DirtyLayers.Count, _project.DirtyAreas.Count);
        if (_project.IsMod)
        {
            try
            {
                _project.Save();
                _pickable = _allAreas.Where(a => _project.Mod!.ModAreas.Contains(a.Id) || HasArt(a)).ToList();
                Status(layers + areas == 0 ? "Nothing to save." : $"Saved {layers} layer(s) and {areas} map(s) into the mod.");
            }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
            {
                Status("Could not save: " + ex.Message);
            }

            return;
        }

        var (scripts, banks) = (_project.Story.DirtyScripts.Count, _project.Story.DirtyBanks.Count);
        var bots = _project.Database.Dirty.Count;
        _project.Save();
        Status(layers + areas + scripts + banks + bots == 0 ? "Nothing to save."
            : $"Saved {layers} layer(s), {areas} map(s), {scripts} event script(s), {banks} message bank(s) and {bots} Medabot(s).");
    }

    private async void OnBuild(object? sender, RoutedEventArgs e) => await Build();

    private async Task<BuildResult?> Build()
    {
        if (_project is null)
        {
            return null;
        }

        BuildButton.IsEnabled = PlayButton.IsEnabled = false;
        try
        {
            var result = await _project.BuildAsync(_settings.MakeCommand, new Progress<string>(Status));
            Status(result.Ok
                ? $"Built {result.Rom} and the patch {Path.GetFileName(result.Patch)} (also .ups; .ips when the ROM is 16 MiB or less)."
                : "Build failed: " + result.Log.Split('\n').LastOrDefault(l => l.Trim().Length > 0));
            return result;
        }
        catch (Exception ex) when (ex is IOException or InvalidDataException or System.ComponentModel.Win32Exception)
        {
            Status("Build failed: " + ex.Message);
            return null;
        }
        finally
        {
            BuildButton.IsEnabled = PlayButton.IsEnabled = true;
        }
    }

    private async void OnPlay(object? sender, RoutedEventArgs e)
    {
        if (_project?.Mod is { } mod)
        {
            await PlayMod(mod);
            return;
        }

        if (await Build() is { Ok: true, Rom: { } rom })
        {
            try
            {
                Process.Start(new ProcessStartInfo(_settings.Emulator) { ArgumentList = { rom }, UseShellExecute = false });
            }
            catch (System.ComponentModel.Win32Exception ex)
            {
                Status($"Could not start the emulator ({_settings.Emulator}): {ex.Message}");
            }
        }
    }

    /// <summary>
    /// Saves and opens Meda2 ReCore on the mod: a new game of its first ruleset (--playtest), on the map shown, at the
    /// last clicked tile (or the ruleset's start). Its saves go apart from the player's (playtest/ of the game's data).
    /// </summary>
    private async Task PlayMod(Medabots.Data.Mods.NativeMod mod)
    {
        if (_project is null || _area is null)
        {
            return;
        }

        if (mod.FirstRuleset is not { } ruleset)
        {
            Status("The mod has no ruleset in manifest.json: the game has nothing to start.");
            return;
        }

        if (!File.Exists(_settings.NativeExe))
        {
            Status($"Meda2 ReCore not found ({_settings.NativeExe}): set \"native_exe\" in the Studio's settings.json.");
            return;
        }

        if (NativeBuild.Mismatch(_settings.NativeExe) is { } other)
        {
            Status(other);
            return;
        }

        try
        {
            _project.Save();
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
        {
            Status("Could not save: " + ex.Message);
            return;
        }

        // the game's own check first: a mod with an error is off in the game, and the playtest would have no ruleset
        Status("Checking the mod…");
        var (ok, said) = await RunNative("--mod-check", mod.Root);
        if (!ok)
        {
            Status("The game does not take the mod: " + said);
            return;
        }

        var start = mod.Start(ruleset);
        var (x, y) = _lastTile ?? (start is { } s && s.Area == _area.Id ? (s.X, s.Y) : (_area.Width / 4, _area.Height / 4));
        var target = $"mod:{mod.Id}:{ruleset}@{_area.Id},{x},{y}";
        try
        {
            var psi = new ProcessStartInfo(_settings.NativeExe)
            {
                WorkingDirectory = Path.GetDirectoryName(_settings.NativeExe)!, UseShellExecute = false,
                ArgumentList = { "--mods", Path.GetDirectoryName(Path.GetFullPath(mod.Root))!, "--playtest", target },
            };
            Process.Start(psi);
            Status($"Playing {target} (its saves go to the game's playtest folder, not your slots).");
        }
        catch (System.ComponentModel.Win32Exception ex)
        {
            Status($"Could not start Meda2 ReCore: {ex.Message}");
        }
    }

    /// <summary>Runs Meda2 ReCore without a window (a check); true on exit 0, with its last line said.</summary>
    private async Task<(bool Ok, string Said)> RunNative(params string[] args)
    {
        var psi = new ProcessStartInfo(_settings.NativeExe)
        {
            WorkingDirectory = Path.GetDirectoryName(_settings.NativeExe)!, UseShellExecute = false, CreateNoWindow = true,
            RedirectStandardOutput = true, RedirectStandardError = true,
        };
        foreach (var a in args)
        {
            psi.ArgumentList.Add(a);
        }

        try
        {
            using var p = Process.Start(psi)!;
            var output = p.StandardOutput.ReadToEndAsync();
            var errors = p.StandardError.ReadToEndAsync();
            using var timeout = new CancellationTokenSource(TimeSpan.FromSeconds(90));
            await p.WaitForExitAsync(timeout.Token);
            var lines = ((await output) + "\n" + (await errors)).Split('\n').Select(l => l.Trim())
                .Where(l => l.Length > 0 && !l.StartsWith("port: pack", StringComparison.Ordinal)).ToList();
            return (p.ExitCode == 0, lines.LastOrDefault(l => l.StartsWith("error", StringComparison.Ordinal)) ?? lines.LastOrDefault() ?? "");
        }
        catch (Exception ex) when (ex is System.ComponentModel.Win32Exception or OperationCanceledException)
        {
            return (false, ex.Message);
        }
    }

    // ---- map picker (dropdown with search) ----

    private string Label(Area a) => $"{a.Id:D3}  {a.Title ?? a.Name}";

    private void FillMapPicker()
    {
        MapPicker.Items = _pickable.Select(Label).ToList();
        FillPieceSources();
    }

    private void OnMapPicked(object? sender, string label)
    {
        if (_pickable.FirstOrDefault(a => Label(a) == label) is { } area)
        {
            SelectArea(area);
        }
    }

    private void SelectArea(Area area)
    {
        if (_project is null)
        {
            return;
        }

        _area = area;
        _lastTile = null;
        _sheet = null;
        _sheetSel = null;
        MapPicker.Selected = Label(area);
        _source = null;
        PiecesFrom.Selected = ThisMap;
        _selection = null;
        _selectedEvent = null;
        BankBox.Maximum = _area.Palette is null ? 0 : AreaTables.PaletteColours / 16 - 1;
        _objects = MapEditing.Objects(_project.Areas, _area);
        RenderTileset();
        RenderObjects();
        FillStamps();
        FillEventList();
        ShowProperties();
        RenderMap();
        MapScroll.Focus();
        var shared = _area.Tilemaps.Where(n => n is not null && _allAreas.Count(a => a.Tilemaps.Contains(n)) > 1).ToList();
        Status($"{_area.Title ?? _area.Name} ({_area.Name}): {_area.Width / 2}×{_area.Height / 2} tiles of 16 px, {_objects.Count} objects for this tileset" +
               (shared.Count > 0 ? $"  |  layers shared with other maps ({string.Join(", ", shared)}): edits show there too" : ""));
    }

    private void OnExit(object? sender, RoutedEventArgs e) => Close();

    private void OnDatabase(object? sender, RoutedEventArgs e)
    {
        if (_project is null)
        {
            Status("Open a project first.");
            return;
        }

        if (_project.IsMod)
        {
            // a mod's bots are bots/*.json (docs/MODS.md), next to the game's 120
            new ModBotsWindow(_project, _settings, Status).Show(this);
            return;
        }

        new DatabaseWindow(_project, () => Status("Database changed: Save (Ctrl+S) to keep it, Build to try it.")).Show(this);
    }

    private void OnModArt(object? sender, RoutedEventArgs e)
    {
        if (_project is not { IsMod: true })
        {
            Status(_project is null ? "Open a project first." : "A ROM project's sprites and portraits: Database (F2), its Field sprites and Portraits tabs.");
            return;
        }

        new ModArtWindow(_project, Status).Show(this);
    }

    private void OnModMoves(object? sender, RoutedEventArgs e)
    {
        if (_project is not { IsMod: true })
        {
            Status(_project is null ? "Open a mod first." : "A mod's own moves (anim/seq) are a Meda2 ReCore mod's: open a mod.");
            return;
        }

        new ModMovesWindow(_project, Status).Show(this);
    }

    private void OnModPoses(object? sender, RoutedEventArgs e)
    {
        if (_project is not { IsMod: true })
        {
            Status(_project is null ? "Open a mod first." : "A mod's own poses (anim/poses) are a Meda2 ReCore mod's: open a mod.");
            return;
        }

        new ModPosesWindow(_project, Status).Show(this);
    }

    private void OnModLines(object? sender, RoutedEventArgs e)
    {
        if (_project is not { IsMod: true })
        {
            Status(_project is null ? "Open a mod first." : "A ROM project's lines: double-click an NPC (its script) or the script editor.");
            return;
        }

        new ModMessagesWindow(_project, Status).Show(this);
    }

    private void OnFind(object? sender, RoutedEventArgs e)
    {
        if (_project is null)
        {
            Status("Open a project or a mod first.");
            return;
        }

        if (_project.IsMod && (_project.BaseRomFile is not { } rom || !File.Exists(rom)))
        {
            Status("The mod's base ROM is not set: Settings, base ROM (the game's lines and scripts come from it).");
            return;
        }

        new FindWindow(_project, _settings, Status, GoToArea).Show(this);
    }

    /// <summary>A map by its id, for Find everywhere and Problems.</summary>
    private void GoToArea(int id)
    {
        if (_pickable.FirstOrDefault(a => a.Id == id) is { } area)
        {
            SelectArea(area);
        }
        else
        {
            Status($"Map {id:D3} is the game's and this mod does not have it in its maps.");
        }
    }

    private void OnModBattles(object? sender, RoutedEventArgs e)
    {
        if (_project is null)
        {
            Status("Open a project or a mod first.");
            return;
        }

        new ModBattlesWindow(_project, _settings, Status, GoToArea).Show(this);
    }

    private void OnGlossary(object? sender, RoutedEventArgs e)
    {
        if (_project is null)
        {
            Status("Open a project or a mod first.");
            return;
        }

        new GlossaryWindow(_project, _settings, Status).Show(this);
    }

    private void OnRomInspector(object? sender, RoutedEventArgs e)
    {
        if (_project is null)
        {
            Status("Open a project or a mod first.");
            return;
        }

        if (_project.BaseRomFile is not { } rom || !File.Exists(rom))
        {
            Status("The base ROM is not set: Settings, base ROM.");
            return;
        }

        new RomInspectorWindow(File.ReadAllBytes(rom)).Show(this);
    }

    private void OnSkills(object? sender, RoutedEventArgs e)
    {
        if (_project is null)
        {
            Status("Open a project or a mod first.");
            return;
        }

        new SkillsWindow(_project, _settings, Status).Show(this);
    }

    private void OnModShops(object? sender, RoutedEventArgs e)
    {
        if (_project is not { IsMod: true })
        {
            Status(_project is null ? "Open a mod first." : "Shops are edited in a Meda2 ReCore mod (shops/NN.json).");
            return;
        }

        new ModShopsWindow(_project, _settings, Status, GoToArea).Show(this);
    }

    private void OnModMedals(object? sender, RoutedEventArgs e)
    {
        if (_project is not { IsMod: true })
        {
            Status(_project is null ? "Open a mod first." : "Medals are edited in a Meda2 ReCore mod (medals/NNN.json).");
            return;
        }

        new ModMedalsWindow(_project, _settings, Status).Show(this);
    }

    private void OnProblems(object? sender, RoutedEventArgs e)
    {
        if (_project is not { IsMod: true })
        {
            Status(_project is null ? "Open a mod first." : "Problems are for a Meda2 ReCore mod (a ROM project: Build shows its errors).");
            return;
        }

        new ProblemsWindow(_project, _settings, Status, GoToArea).Show(this);
    }

    private void OnModScripts(object? sender, RoutedEventArgs e)
    {
        if (_project is not { IsMod: true })
        {
            Status(_project is null ? "Open a mod first." : "A ROM project's scripts: Events mode (Ctrl+3), double-click an NPC.");
            return;
        }

        if (_project.BaseRomFile is not { } rom || !File.Exists(rom))
        {
            Status("The mod's base ROM is not set: Settings, base ROM (the game's scripts come from it).");
            return;
        }

        new ModScriptsWindow(_project, _settings, Status).Show(this);
    }

    private void OnModSettings(object? sender, RoutedEventArgs e)
    {
        if (_project is not { IsMod: true })
        {
            Status(_project is null ? "Open a mod first." : "Mod settings are for a Meda2 ReCore mod.");
            return;
        }

        new ModSettingsWindow(_project, _settings, Status).Show(this);
    }

    private void OnMusic(object? sender, RoutedEventArgs e)
    {
        if (_project is null)
        {
            Status("Open a project first.");
            return;
        }

        new MusicWindow(_project, _settings, Status).Show(this);
    }

    private async void OnNewMap(object? sender, RoutedEventArgs e)
    {
        if (_project is null || _area is null)
        {
            return;
        }

        var fill = _stamp.Width * _stamp.Height == 1 ? _stamp.Layers.FirstOrDefault(l => l is not null)?[0] ?? 0 : 0u;
        FillPieceSources();
        var here = Label(_area);
        var maps = new List<string> { here };
        maps.AddRange(_sources.Keys.Where(k => k != here));
        var dialog = new NewMapDialog(here, maps, fill != 0, _project.IsMod);
        if (await dialog.ShowDialog<bool>(this) != true)
        {
            return;
        }

        // its own tileset: the picture first (nothing is made if it is cancelled)
        (TilesetImportResult Result, string Name)? own = null;
        if (dialog.OwnTileset)
        {
            own = await PictureForNewTileset();
            if (own is null)
            {
                return;
            }
        }

        try
        {
            int? slot = null;
            if (_project.Mod is { } mod)
            {
                slot = mod.FreeAreaId() ?? throw new InvalidOperationException($"Meda2 ReCore has room for {Medabots.Data.Mods.NativeMod.MaxAreas} maps, and all are taken.");
            }

            // the tileset of another map: one of the mod shares it; one of the 2 Core is copied into the mod
            var (fromSet, like) = own is null && _sources.TryGetValue(dialog.TilesetOf, out var s) ? s : (_project.Areas, _area);
            var library = fromSet != _project.Areas;
            var area = MapEditing.NewArea(_project.Areas, library ? _area : like, dialog.MapTitle, dialog.MapWidth, dialog.MapHeight,
                dialog.FillGround && own is null && like == _area ? fill : 0u, slot,
                slot is null ? 254 : Medabots.Data.Mods.NativeMod.MaxAreas - 1);
            if (library && _project.Mod is { } lm)
            {
                area.Song = like.Song;
                area.Type = like.Type;
                area.TownMapPlace = like.TownMapPlace;
                area.BattleSettings = (byte[])like.BattleSettings.Clone();
                _project.DirtyLayers.UnionWith(lm.GiveTilesetOf(area, fromSet, like));
            }

            if (own is { } o && _project.Mod is { } m)
            {
                _project.DirtyLayers.UnionWith(m.GiveOwnTileset(area, o.Result));
                _project.Stamps.Add(new SavedStamp(o.Name, StampBook.TilesetKey(area.Tiles!), o.Result.Width, o.Result.Height,
                    [null, o.Result.Cells, null], Imported: true));
            }

            if (!_pickable.Contains(area))
            {
                _pickable = _project.Mod is null ? _allAreas : [.. _pickable, area];
            }

            _project.DirtyAreas.Add(area.Id);
            foreach (var name in area.Tilemaps.Where(n => n is not null))
            {
                _project.DirtyLayers.Add(name!);
            }

            _project.LayoutChanged = true;
            FillMapPicker();
            SelectArea(area);
            Status(own is null
                ? $"New map {area.Id:D3} \"{area.Title}\" ({dialog.MapWidth}×{dialog.MapHeight}), tileset of {(library ? LibraryPrefix : "")}{like.Title ?? like.Name}. Connect it with a warp (Events mode)."
                : $"New map {area.Id:D3} \"{area.Title}\" with its own tileset ({own.Value.Result.Tiles.Length / 32} tiles): your picture is in the palette, " +
                  "layer 3 paints the ground, 1 + 2 the furniture. Connect it with a warp (Events mode).");
        }
        catch (InvalidOperationException ex)
        {
            Status(ex.Message);
        }
    }

    // ---- drawing ----

    internal static WriteableBitmap ToBitmap(MapRenderer.Frame frame)
    {
        var bmp = new WriteableBitmap(new PixelSize(frame.Width, frame.Height), new Vector(96, 96), PixelFormat.Bgra8888, AlphaFormat.Opaque);
        using var fb = bmp.Lock();
        for (var y = 0; y < frame.Height; y++)
        {
            Marshal.Copy(frame.Bgra, y * frame.Width * 4, fb.Address + y * fb.RowBytes, frame.Width * 4);
        }

        return bmp;
    }

    private int EditLayer => Math.Clamp(LayerBox.SelectedIndex, 0, 2);

    private void RenderMap()
    {
        if (_project is null || _area is null)
        {
            return;
        }

        var visible = new[] { Show1.IsChecked == true, Show2.IsChecked == true, Show3.IsChecked == true };
        var frame = MapRenderer.Render(_project.Areas, _area, visible, DimOthers.IsChecked == true && _mode == Mode.Layers ? EditLayer : -1);
        if (ShowGrid.IsChecked == true)
        {
            Grid(frame);
        }

        if (_mode == Mode.Collision)
        {
            DrawCollision(frame);
        }

        if (_mode == Mode.Events)
        {
            DrawEvents(frame);
        }
        else if (ShowNpcs.IsChecked == true)
        {
            DrawNpcSprites(frame);
        }

        DrawToolOverlay(frame);
        RenderBrushPreview();
        MapImage.Source = ToBitmap(frame);
        MapImage.Width = frame.Width;
        MapImage.Height = frame.Height;
    }

    private static void Grid(MapRenderer.Frame f)
    {
        for (var y = 0; y < f.Height; y++)
        {
            for (var x = 0; x < f.Width; x++)
            {
                if (x % 16 == 0 || y % 16 == 0)
                {
                    Blend(f, x, y, 0, 0, 0, 0.35);
                }
            }
        }
    }

    internal static void Blend(MapRenderer.Frame f, int x, int y, byte r, byte g, byte b, double a)
    {
        if (x < 0 || y < 0 || x >= f.Width || y >= f.Height)
        {
            return;
        }

        var o = (y * f.Width + x) * 4;
        f.Bgra[o] = (byte)(f.Bgra[o] * (1 - a) + b * a);
        f.Bgra[o + 1] = (byte)(f.Bgra[o + 1] * (1 - a) + g * a);
        f.Bgra[o + 2] = (byte)(f.Bgra[o + 2] * (1 - a) + r * a);
    }

    internal static void FillRect(MapRenderer.Frame f, int x, int y, int w, int h, byte r, byte g, byte b, double a)
    {
        for (var yy = y; yy < y + h; yy++)
        {
            for (var xx = x; xx < x + w; xx++)
            {
                Blend(f, xx, yy, r, g, b, a);
            }
        }
    }

    internal static void Box(MapRenderer.Frame f, int x, int y, int w, int h, byte r, byte g, byte b, bool dashed = false)
    {
        for (var i = 0; i < Math.Max(w, h); i++)
        {
            if (dashed && i / 2 % 2 == 1)
            {
                continue;
            }

            if (i < w)
            {
                Blend(f, x + i, y, r, g, b, 1);
                Blend(f, x + i, y + h - 1, r, g, b, 1);
            }

            if (i < h)
            {
                Blend(f, x, y + i, r, g, b, 1);
                Blend(f, x + w - 1, y + i, r, g, b, 1);
            }
        }
    }

    private void OnViewChanged(object? sender, RoutedEventArgs e) => RenderMap();

    private void OnViewChanged(object? sender, SelectionChangedEventArgs e) => RenderMap();

    private void OnZoomChanged(object? sender, Avalonia.Controls.Primitives.RangeBaseValueChangedEventArgs e) => ApplyZoom();

    private void ApplyZoom()
    {
        if (MapZoom is not null)
        {
            MapZoom.LayoutTransform = new ScaleTransform(ZoomSlider.Value, ZoomSlider.Value);
        }
    }

    // ---- pan and zoom ----

    private void OnPanStart(object? sender, PointerPressedEventArgs e)
    {
        if (e.GetCurrentPoint(MapScroll).Properties.IsMiddleButtonPressed)
        {
            _panFrom = e.GetPosition(MapScroll);
            _panOffset = MapScroll.Offset;
            e.Pointer.Capture(MapScroll);
            e.Handled = true;
        }
    }

    private void OnPanMove(object? sender, PointerEventArgs e)
    {
        if (_panFrom is { } from)
        {
            var now = e.GetPosition(MapScroll);
            MapScroll.Offset = new Vector(_panOffset.X - (now.X - from.X), _panOffset.Y - (now.Y - from.Y));
            e.Handled = true;
        }
    }

    private void OnPanEnd(object? sender, PointerReleasedEventArgs e)
    {
        if (_panFrom is not null)
        {
            _panFrom = null;
            e.Pointer.Capture(null);
            e.Handled = true;
        }
    }

    private void OnWheel(object? sender, PointerWheelEventArgs e)
    {
        if ((e.KeyModifiers & KeyModifiers.Control) != 0)
        {
            ZoomSlider.Value = Math.Clamp(ZoomSlider.Value + (e.Delta.Y > 0 ? 1 : -1), ZoomSlider.Minimum, ZoomSlider.Maximum);
            e.Handled = true;
        }
    }

    internal void Status(string text) => Dispatcher.UIThread.Post(() =>
    {
        StatusText.Text = text;
        _statusUntil = DateTime.UtcNow.AddSeconds(4); // the mouse over the map does not wipe it at once
    });

    private DateTime _statusUntil;

    /// <summary>The map's hover text, unless a message was just put there (Status keeps it a few seconds).</summary>
    private void HoverStatus(string text)
    {
        if (DateTime.UtcNow >= _statusUntil)
        {
            StatusText.Text = text;
        }
    }

    internal static GbaColor[] Palette(StudioProject p, Area a) =>
        a.Palette is null ? new GbaColor[256] : MapRenderer.Banks(p.Areas.GfxData[a.Palette]);
}
