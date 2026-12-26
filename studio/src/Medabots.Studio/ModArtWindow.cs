using Avalonia;
using Avalonia.Controls;
using Avalonia.Layout;
using Avalonia.Media;
using Avalonia.Platform.Storage;
using Medabots.Data.Formats;
using Medabots.Data.Graphics;
using Medabots.Data.Maps;
using Medabots.Data.Project;

namespace Medabots.Studio;

/// <summary>
/// A Meda2 ReCore mod's field sheets and portraits: the mod's sheets/NNN.png and portraits/NNN.png first, then the
/// game's, and a PNG added as the next free number (sheets 336 and up, characters 176-254) or a number picked (one of
/// the game's: the mod's picture replaces it). The files are the mod's; adding one writes it at once.
/// </summary>
public sealed class ModArtWindow : Window
{
    private readonly StudioProject _project;
    private readonly Action<string> _status;
    private readonly TabItem _sheets = new() { Header = "Field sheets" };
    private readonly TabItem _portraits = new() { Header = "Portraits" };

    private static readonly IBrush CardBrush = new SolidColorBrush(Color.FromArgb(0x22, 0xFF, 0xFF, 0xFF));
    private static readonly IBrush ModBrush = new SolidColorBrush(Color.FromArgb(0x40, 0x3E, 0x9E, 0x5A));

    public ModArtWindow() : this(null!, _ => { })
    {
    }

    public ModArtWindow(StudioProject project, Action<string> status)
    {
        _project = project;
        _status = status;
        Title = "Sprites and portraits — " + (project?.Name ?? "");
        Width = 1100;
        Height = 760;
        WindowStartupLocation = WindowStartupLocation.CenterOwner;
        var tabs = new TabControl();
        tabs.Items.Add(_sheets);
        tabs.Items.Add(_portraits);
        Content = tabs;
        if (project is not null)
        {
            _sheets.Content = SheetsPage();
            _portraits.Content = PortraitsPage();
        }
    }

    private string ModDir(string sub) => Path.Combine(_project.Mod!.Root, sub);

    private Control SheetsPage()
    {
        var items = new List<Control>();
        var sprites = _project.Sprites;
        var mine = ModArt.Files(ModDir("sheets"), 0, ModArt.MaxSheet);
        foreach (var n in mine.Keys)
        {
            items.Add(SheetTile(sprites, n, true));
        }

        for (var n = 0; sprites is not null && n < sprites.SheetCount; n++)
        {
            if (!mine.ContainsKey(n) && sprites.Frame(n, 1) is not null)
            {
                items.Add(SheetTile(sprites, n, false));
            }
        }

        var warn = _project.SpriteWarnings.Count > 0 ? "\nLeft out (the game refuses them): " + string.Join("; ", _project.SpriteWarnings) : "";
        return Page(items, $"Field sheets: the mod's ({mine.Count}, green) then the game's. A sheet is 192x24, 12 frames of 16x24 " +
                           "(back, front, side), 16 colours. An NPC uses one through its map's sheet list: pick it by number in the NPC's panel." + warn,
            "Add a sheet from a PNG…", ModArt.GameSheets, ModArt.MaxSheet, AddSheet);
    }

    private Control SheetTile(FieldSprites? sprites, int n, bool mine)
    {
        var row = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 2, HorizontalAlignment = HorizontalAlignment.Center };
        foreach (var dir in new[] { 1, 0, 2, 3 })
        {
            if (sprites?.Frame(n, dir) is { } px)
            {
                row.Children.Add(Picture(new MapRenderer.Frame(16, 24, px), 2));
            }
        }

        var name = mine ? n < ModArt.GameSheets ? "the mod's (replaces the game's)" : "the mod's" : sprites?.Name(n) ?? "";
        return Tile(row, $"{n:D3}  {name}", 160, mine, mine ? null : Originals("sheets", n, () => sprites?.SheetImage(n)));
    }

    private Control PortraitsPage()
    {
        var items = new List<Control>();
        var mine = ModArt.Files(ModDir("portraits"), 1, ModArt.MaxPortrait);
        var refused = new List<string>();
        foreach (var (n, path) in mine)
        {
            var (f, err) = ModArt.Read(path);
            err ??= f is null ? "unreadable" : ModArt.CheckPortrait(f);
            if (err is not null)
            {
                refused.Add($"portraits/{Path.GetFileName(path)}: {err}");
                continue;
            }

            var row = new WrapPanel { HorizontalAlignment = HorizontalAlignment.Center };
            for (var face = 0; face < f!.Width / 64; face++)
            {
                row.Children.Add(new Border { Margin = new Thickness(1), Child = Picture(ModArt.Crop(f, face * 64, 0, 64, 64), 1) });
            }

            items.Add(Tile(row, $"character {n}  <FB 00 {n:X2} 00>  ({f.Width / 64} faces)", Math.Min(9, f.Width / 64) * 66 + 16, true));
        }

        if (_project.BaseRomFile is { } rom && File.Exists(rom))
        {
            var p = new Portraits(File.ReadAllBytes(rom));
            for (var set = 0; set < p.Count; set++)
            {
                var faces = p.FacesOf(set).ToList();
                if (faces.Count == 0 || mine.ContainsKey(set))
                {
                    continue;
                }

                var row = new WrapPanel { HorizontalAlignment = HorizontalAlignment.Center };
                foreach (var face in faces)
                {
                    row.Children.Add(new Border { Margin = new Thickness(1), Child = Picture(p.Render(set, face), 1) });
                }

                var name = set == 0 ? "player" : _project.Sprites?.Name(set) ?? "";
                var s = set;
                items.Add(Tile(row, $"character {set}  {name}  <FB 00 {set:X2} 00>", Math.Min(9, faces.Count) * 66 + 16, false,
                    set == 0 ? null : Originals("portraits", set, () => p.SetImage(s))));
            }
        }

        var warn = refused.Count > 0 ? "\nLeft out (the game refuses them): " + string.Join("; ", refused) : "";
        return Page(items, $"Portraits: the mod's ({mine.Count - refused.Count}, green) then the game's. A message shows one with " +
                           "<FB side character face> (hex; side 00 right, 01 left). 64x64 a face, up to 9 faces side by side, 16 colours." + warn,
            "Add a portrait from a PNG…", ModArt.GamePortraits, ModArt.MaxPortrait, AddPortrait);
    }

    private Control Page(List<Control> items, string note, string addText, int first, int max, Func<string, int, Task> add)
    {
        var wrap = new WrapPanel { Margin = new Thickness(8) };
        foreach (var c in items)
        {
            wrap.Children.Add(c);
        }

        var dir = add == AddSheet ? ModDir("sheets") : ModDir("portraits");
        var number = new NumericUpDown
        {
            Minimum = add == AddSheet ? 0 : 1, Maximum = max, Value = Math.Max(first, ModArt.NextFree(dir, first, max)),
            FormatString = "0", Increment = 1, Width = 130,
        };
        ToolTip.SetTip(number, $"The number it gets: {first} and up are new; a smaller one replaces the game's.");
        var button = new Button { Content = addText };
        button.Click += async (_, _) =>
        {
            var files = await StorageProvider.OpenFilePickerAsync(new FilePickerOpenOptions
            {
                Title = addText.TrimEnd('…'),
                FileTypeFilter = [new FilePickerFileType("PNG") { Patterns = ["*.png"] }],
            });
            if (files.Count > 0 && files[0].TryGetLocalPath() is { } file && number.Value is { } v)
            {
                await add(file, (int)v);
            }
        };
        var bar = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8, Margin = new Thickness(10, 6) };
        bar.Children.Add(button);
        bar.Children.Add(new TextBlock { Text = "as number", VerticalAlignment = VerticalAlignment.Center });
        bar.Children.Add(number);
        var top = new StackPanel();
        top.Children.Add(bar);
        top.Children.Add(new TextBlock { Text = note, Opacity = 0.7, Margin = new Thickness(10, 0, 10, 6), TextWrapping = TextWrapping.Wrap });
        var dock = new DockPanel();
        DockPanel.SetDock(top, Dock.Top);
        dock.Children.Add(top);
        dock.Children.Add(new ScrollViewer { Content = wrap });
        return dock;
    }

    private async Task AddSheet(string file, int n)
    {
        if (await Copy(file, n, "sheets", ModArt.CheckSheet))
        {
            _project.ReloadSprites();
            _sheets.Content = SheetsPage();
        }
    }

    private async Task AddPortrait(string file, int n)
    {
        if (await Copy(file, n, "portraits", ModArt.CheckPortrait))
        {
            _portraits.Content = PortraitsPage();
        }
    }

    /// <summary>The picture checked as the game checks it, then copied to the mod as sub/NNN.png.</summary>
    private async Task<bool> Copy(string file, int n, string sub, Func<MapRenderer.Frame, string?> check)
    {
        var (f, err) = ModArt.Read(file);
        err ??= f is null ? "unreadable" : check(f);
        if (n == 0xFF && sub == "sheets")
        {
            err = "sheet 255 cannot be named (it ends a map's list)";
        }

        if (err is not null)
        {
            _status($"{Path.GetFileName(file)}: {err}");
            await Ask("Not added", $"{Path.GetFileName(file)}: {err}", null);
            return false;
        }

        var dest = Path.Combine(ModDir(sub), ModArt.FileName(n));
        if (File.Exists(dest) && !await Ask("Replace?", $"{sub}/{ModArt.FileName(n)} is there already. Replace it?", "Replace"))
        {
            return false;
        }

        Directory.CreateDirectory(ModDir(sub));
        File.Copy(file, dest, true);
        _status($"{sub}/{ModArt.FileName(n)} added to the mod.");
        return true;
    }

    /// <summary>A message with OK (and <paramref name="yes"/> when given); true when <paramref name="yes"/> is picked.</summary>
    private async Task<bool> Ask(string title, string text, string? yes)
    {
        var dialog = new Window
        {
            Title = title, Width = 460, SizeToContent = SizeToContent.Height, WindowStartupLocation = WindowStartupLocation.CenterOwner,
            CanResize = false,
        };
        var buttons = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8, HorizontalAlignment = HorizontalAlignment.Right };
        if (yes is not null)
        {
            var y = new Button { Content = yes };
            y.Click += (_, _) => dialog.Close(true);
            buttons.Children.Add(y);
        }

        var ok = new Button { Content = yes is null ? "OK" : "Cancel" };
        ok.Click += (_, _) => dialog.Close(false);
        buttons.Children.Add(ok);
        dialog.Content = new StackPanel
        {
            Margin = new Thickness(16), Spacing = 12,
            Children = { new TextBlock { Text = text, TextWrapping = TextWrapping.Wrap }, buttons },
        };
        return await dialog.ShowDialog<bool>(this);
    }

    private static Control Tile(Control picture, string label, double width, bool mine, Control? buttons = null)
    {
        var stack = new StackPanel
        {
            Spacing = 4,
            Children = { picture, new TextBlock { Text = label, FontSize = 11, TextWrapping = TextWrapping.Wrap, TextAlignment = TextAlignment.Center } },
        };
        if (buttons is not null)
        {
            stack.Children.Add(buttons);
        }

        return new Border
        {
            Background = mine ? ModBrush : CardBrush, CornerRadius = new CornerRadius(6), Padding = new Thickness(6), Margin = new Thickness(4), Width = width,
            Child = stack,
        };
    }

    /// <summary>
    /// A game picture's buttons: "To the mod" writes it as the mod's sub/NNN.png (the original, to edit: the mod's file
    /// then replaces the game's), "PNG…" saves it anywhere (indexed, its 16 colours).
    /// </summary>
    private Control? Originals(string sub, int n, Func<IndexedImage?> image)
    {
        var copy = new Button { Content = "To the mod", FontSize = 11, Padding = new Thickness(6, 2) };
        ToolTip.SetTip(copy, $"Writes the original as {sub}/{ModArt.FileName(n)} of the mod, to edit in any painting program");
        copy.Click += async (_, _) =>
        {
            if (image() is not { } im)
            {
                return;
            }

            var dest = Path.Combine(ModDir(sub), ModArt.FileName(n));
            if (File.Exists(dest) && !await Ask("Replace?", $"{sub}/{ModArt.FileName(n)} is there already. Replace it?", "Replace"))
            {
                return;
            }

            Directory.CreateDirectory(ModDir(sub));
            File.WriteAllBytes(dest, IndexedPng.Write(im));
            _status($"{sub}/{ModArt.FileName(n)}: the original, now the mod's (edit the PNG; the Studio shows it on reopening this window).");
            if (sub == "sheets")
            {
                _project.ReloadSprites();
                _sheets.Content = SheetsPage();
            }
            else
            {
                _portraits.Content = PortraitsPage();
            }
        };
        var save = new Button { Content = "PNG…", FontSize = 11, Padding = new Thickness(6, 2) };
        save.Click += async (_, _) =>
        {
            if (image() is not { } im)
            {
                return;
            }

            var file = await StorageProvider.SaveFilePickerAsync(new FilePickerSaveOptions
            {
                Title = $"{sub} {n:D3} as PNG", SuggestedFileName = $"{sub.TrimEnd('s')}_{n:D3}.png",
                FileTypeChoices = [new FilePickerFileType("PNG") { Patterns = ["*.png"] }],
            });
            if (file?.TryGetLocalPath() is { } path)
            {
                File.WriteAllBytes(path, IndexedPng.Write(im));
                _status($"{Path.GetFileName(path)} saved.");
            }
        };
        return new StackPanel { Orientation = Orientation.Horizontal, Spacing = 4, HorizontalAlignment = HorizontalAlignment.Center, Children = { copy, save } };
    }

    private static Image Picture(MapRenderer.Frame frame, double scale)
    {
        var image = new Image
        {
            Source = MainWindow.ToBitmapAlpha(frame), Width = frame.Width * scale, Height = frame.Height * scale,
            Stretch = Stretch.Fill, HorizontalAlignment = HorizontalAlignment.Center,
        };
        RenderOptions.SetBitmapInterpolationMode(image, Avalonia.Media.Imaging.BitmapInterpolationMode.None);
        return image;
    }
}
