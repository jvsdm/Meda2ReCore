using Avalonia;
using Avalonia.Controls;
using Avalonia.Layout;
using Avalonia.Media;
using Medabots.Data.Database;
using Medabots.Data.Project;

namespace Medabots.Studio;

/// <summary>
/// The Medabot database, like RPG Maker's: the list of Medabots on the left; on the right the name and, per part
/// (head, arms, legs), its name, model code and stats, with skills and types by name. Changes apply at once and are
/// written to data/medabots on Save.
/// </summary>
public sealed class DatabaseWindow : Window
{
    private readonly StudioProject _project;
    private readonly Action _changed;
    private readonly ListBox _list = new();
    private readonly TextBox _search = new() { Watermark = "Search…" };
    private readonly ContentControl _detail = new();
    private readonly string[] _skills, _legTypes, _skillTypes;
    private bool _filling;

    private static readonly string[] KindTitles = ["Head", "Right arm", "Left arm", "Legs"];
    private static readonly Dictionary<string, string> Help = new()
    {
        ["b0"] = "unknown (byte 0)", ["armor"] = "maximum armor", ["success"] = "success", ["power"] = "power",
        ["piercing"] = "nonzero: leftover damage goes on to another part", ["uses"] = "head: uses; arms: charge delay",
        ["cooldown"] = "arms: cooldown delay", ["b10"] = "summed as team armor", ["price"] = "shop price (× 100)",
        ["divisor"] = "damage divisor (1 = whole)", ["propulsion"] = "speed, turn order", ["evasion"] = "dodge",
        ["defence"] = "defence", ["proximity"] = "proximity", ["remoteness"] = "remoteness",
    };

    public DatabaseWindow() : this(null!, () => { })
    {
    }

    public DatabaseWindow(StudioProject project, Action changed)
    {
        _project = project;
        _changed = changed;
        Title = "Database — Medabots and parts";
        Width = 1250;
        Height = 780;
        WindowStartupLocation = WindowStartupLocation.CenterOwner;
        var lists = project is null ? ([], [], []) : MedabotDatabase.GameLists(File.ReadAllBytes(Path.Combine(project.Root, "baserom.gba")));
        (_skills, _legTypes, _skillTypes) = lists;

        _search.TextChanged += (_, _) => FillList();
        _list.SelectionChanged += (_, _) =>
        {
            if (!_filling && _list.SelectedItem is ListBoxItem { Tag: int id })
            {
                ShowBot(id);
            }
        };
        var left = new DockPanel { Width = 250, Margin = new Thickness(8) };
        var add = new Button { Content = "+ New Medabot…", HorizontalAlignment = HorizontalAlignment.Stretch, Margin = new Thickness(0, 6, 0, 0) };
        ToolTip.SetTip(add, "A new Medabot (the next id) that looks like a Medabot of the game: its battle sprites, colours and walk. " +
                            "It starts with that Medabot's stats and names; change them here.");
        add.Click += async (_, _) => await NewMedabot();
        DockPanel.SetDock(_search, Dock.Top);
        DockPanel.SetDock(add, Dock.Bottom);
        left.Children.Add(_search);
        left.Children.Add(add);
        left.Children.Add(_list);
        var root = new DockPanel();
        DockPanel.SetDock(left, Dock.Left);
        root.Children.Add(left);
        root.Children.Add(new ScrollViewer { Content = _detail, Margin = new Thickness(8) });
        var tabs = new TabControl();
        tabs.Items.Add(new TabItem { Header = "Medabots", Content = root });
        var sprites = new TabItem { Header = "Field sprites" };
        var portraits = new TabItem { Header = "Portraits" };
        var tilesets = new TabItem { Header = "Tilesets" };
        tabs.Items.Add(sprites);
        tabs.Items.Add(portraits);
        tabs.Items.Add(tilesets);
        tabs.SelectionChanged += (_, _) =>
        {
            if (project is null)
            {
                return;
            }

            if (tabs.SelectedItem == sprites && sprites.Content is null)
            {
                sprites.Content = SpritesPage();
            }
            else if (tabs.SelectedItem == portraits && portraits.Content is null)
            {
                portraits.Content = PortraitsPage();
            }
            else if (tabs.SelectedItem == tilesets && tilesets.Content is null)
            {
                tilesets.Content = TilesetsPage();
            }
        };
        Content = tabs;
        if (project is not null)
        {
            FillList();
            _list.SelectedIndex = 0;
        }
    }

    private MedabotDatabase Db => _project.Database.Bots;

    /// <summary>The wizard: name and which game Medabot it looks like; the new one opens selected.</summary>
    private async Task NewMedabot()
    {
        var name = new TextBox { Text = "NEWBOT", MaxLength = 16 };
        var looks = new ComboBox
        {
            ItemsSource = Enumerable.Range(0, MedabotDatabase.Models).Select(i => $"{i:D3}  {Db.BotNames.Text(i)}").ToList(),
            SelectedIndex = 43, HorizontalAlignment = HorizontalAlignment.Stretch,
        };
        var error = new TextBlock { Foreground = Brushes.OrangeRed, TextWrapping = TextWrapping.Wrap };
        var ok = new Button { Content = "Create", IsDefault = true };
        var cancel = new Button { Content = "Cancel", IsCancel = true };
        var dialog = new Window
        {
            Title = "New Medabot", Width = 420, SizeToContent = SizeToContent.Height, CanResize = false,
            WindowStartupLocation = WindowStartupLocation.CenterOwner,
        };
        var buttons = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8, HorizontalAlignment = HorizontalAlignment.Right };
        buttons.Children.Add(cancel);
        buttons.Children.Add(ok);
        var body = new StackPanel { Margin = new Thickness(16), Spacing = 6 };
        body.Children.Add(new TextBlock { Text = $"Medabot {Db.Count:D3}", FontSize = 16, FontWeight = FontWeight.SemiBold });
        body.Children.Add(new TextBlock { Text = "Name" });
        body.Children.Add(name);
        body.Children.Add(new TextBlock { Text = "Looks like (battle sprites, colours and walk of)" });
        body.Children.Add(looks);
        body.Children.Add(new TextBlock
        {
            Text = "Its own art comes in a later step; for now it borrows the look. Stats and names start as that Medabot's.",
            Opacity = 0.7, TextWrapping = TextWrapping.Wrap,
        });
        body.Children.Add(error);
        body.Children.Add(buttons);
        dialog.Content = body;
        cancel.Click += (_, _) => dialog.Close(false);
        ok.Click += (_, _) =>
        {
            try
            {
                var id = Db.Add(looks.SelectedIndex, (name.Text ?? "").Trim().ToUpperInvariant());
                Mark(id);
                dialog.Close(true);
            }
            catch (Exception e) when (e is FormatException or InvalidOperationException)
            {
                error.Text = e.Message;
            }
        };
        if (await dialog.ShowDialog<bool>(this))
        {
            _search.Text = "";
            FillList();
            _list.SelectedIndex = Db.Count - 1;
            _list.ScrollIntoView(_list.SelectedIndex);
        }
    }

    private void FillList()
    {
        _filling = true;
        var selected = (_list.SelectedItem as ListBoxItem)?.Tag;
        var q = _search.Text?.Trim() ?? "";
        var items = Enumerable.Range(0, Db.Count)
            .Where(i => q.Length == 0 || Db.BotNames.Text(i).Contains(q, StringComparison.OrdinalIgnoreCase)
                || Enumerable.Range(0, 4).Any(k => Db.PartNames.Text(i * 4 + k).Contains(q, StringComparison.OrdinalIgnoreCase))
                || i.ToString().Contains(q))
            .Select(i => new ListBoxItem { Content = $"{i:D3}  {Db.BotNames.Text(i)}", Tag = i }).ToList();
        _list.ItemsSource = items;
        _list.SelectedItem = items.FirstOrDefault(x => Equals(x.Tag, selected));
        _filling = false;
    }

    private void Mark(int id)
    {
        _project.Database.Dirty.Add(id);
        _changed();
    }

    private Medabots.Data.Graphics.BotRenderer? _renderer;

    private Medabots.Data.Graphics.BotRenderer Renderer =>
        _renderer ??= new Medabots.Data.Graphics.BotRenderer(File.ReadAllBytes(Path.Combine(_project.Root, "baserom.gba")));

    /// <summary>Graphics id: a new Medabot is drawn with the game Medabot it looks like.</summary>
    private int Look(int id) => Db.LooksLike.TryGetValue(id, out var f) ? f : id;

    // ---- other pages: what the game has, to look at (editing them comes next) ----

    private static Control Gallery(IEnumerable<Control> items, string note)
    {
        var wrap = new WrapPanel { Margin = new Thickness(8) };
        foreach (var c in items)
        {
            wrap.Children.Add(c);
        }

        var dock = new DockPanel();
        var top = new TextBlock { Text = note, Opacity = 0.7, Margin = new Thickness(10, 6), TextWrapping = TextWrapping.Wrap };
        DockPanel.SetDock(top, Dock.Top);
        dock.Children.Add(top);
        dock.Children.Add(new ScrollViewer { Content = wrap });
        return dock;
    }

    private static Control Tile(Control picture, string label, double width) => new Border
    {
        Background = CardBrush, CornerRadius = new CornerRadius(6), Padding = new Thickness(6), Margin = new Thickness(4), Width = width,
        Child = new StackPanel
        {
            Spacing = 4,
            Children = { picture, new TextBlock { Text = label, FontSize = 11, TextWrapping = TextWrapping.Wrap, TextAlignment = TextAlignment.Center } },
        },
    };

    private Control SpritesPage()
    {
        if (_project.Sprites is not { } sprites)
        {
            return new TextBlock { Text = "This version has no field sprite map yet.", Margin = new Thickness(12) };
        }

        var items = new List<Control>();
        for (var sheet = 0; sheet < sprites.SheetCount; sheet++)
        {
            var row = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 2, HorizontalAlignment = HorizontalAlignment.Center };
            foreach (var dir in new[] { 1, 0, 2, 3 })
            {
                if (sprites.Frame(sheet, dir) is { } px)
                {
                    row.Children.Add(Picture(new Medabots.Data.Maps.MapRenderer.Frame(16, 24, px), 2));
                }
            }

            items.Add(Tile(row, $"{sheet:D3}  {sprites.Name(sheet) ?? ""}", 160));
        }

        return Gallery(items, $"{sprites.SheetCount} sprite sheets of the field (12 frames each: back, front, side). Sheet = character; NPCs pick them through the map's sheet list.");
    }

    private Control PortraitsPage()
    {
        var p = new Medabots.Data.Graphics.Portraits(File.ReadAllBytes(Path.Combine(_project.Root, "baserom.gba")));
        var items = new List<Control>();
        for (var set = 0; set < p.Count; set++)
        {
            var faces = p.FacesOf(set).ToList();
            if (faces.Count == 0)
            {
                continue;
            }

            var row = new WrapPanel { HorizontalAlignment = HorizontalAlignment.Center };
            foreach (var f in faces)
            {
                row.Children.Add(new Border { Margin = new Thickness(1), Child = Picture(p.Render(set, f), 1) });
            }

            var name = set == 0 ? "player" : _project.Sprites?.Name(set) ?? "";
            items.Add(Tile(row, $"set {set}  {name}  ({faces.Count} faces)", Math.Min(9, faces.Count) * 66 + 16));
        }

        return Gallery(items, "Message window portraits: <portrait side set face> in a message. The set is the character.");
    }

    private Control TilesetsPage()
    {
        var items = new List<Control>();
        foreach (var g in _project.Areas.Areas.Where(a => a.Tiles is not null).GroupBy(a => a.Tiles!))
        {
            var first = g.First();
            var frame = Medabots.Data.Maps.MapRenderer.RenderTileset(_project.Areas.GfxData[g.Key], MainWindow.Palette(_project, first), 0);
            var maps = string.Join(", ", g.Take(4).Select(a => a.Title ?? a.Name)) + (g.Count() > 4 ? $" +{g.Count() - 4}" : "");
            items.Add(Tile(Picture(frame, 1.5), $"{g.Key}: {maps}", frame.Width * 1.5 + 16));
        }

        return Gallery(items, "Map tilesets (8x8 tiles, colours of the first map that uses each one, palette bank 0).");
    }

    private static Image Picture(Medabots.Data.Maps.MapRenderer.Frame frame, double scale)
    {
        var image = new Image
        {
            Source = MainWindow.ToBitmapAlpha(frame), Width = frame.Width * scale, Height = frame.Height * scale,
            Stretch = Stretch.Fill, HorizontalAlignment = HorizontalAlignment.Center,
        };
        RenderOptions.SetBitmapInterpolationMode(image, Avalonia.Media.Imaging.BitmapInterpolationMode.None);
        return image;
    }

    private static readonly IBrush[] KindColors =
    [
        new SolidColorBrush(Color.FromRgb(0xC0, 0x8A, 0x2A)), new SolidColorBrush(Color.FromRgb(0x2F, 0x7E, 0xC2)),
        new SolidColorBrush(Color.FromRgb(0x3E, 0x9E, 0x5A)), new SolidColorBrush(Color.FromRgb(0x9A, 0x4F, 0xB8)),
    ];

    private static readonly IBrush CardBrush = new SolidColorBrush(Color.FromArgb(0x22, 0xFF, 0xFF, 0xFF));

    private void ShowBot(int id)
    {
        var panel = new StackPanel { Spacing = 12 };

        // the Medabot: picture, number, name
        var top = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 16 };
        var look = Look(id);
        top.Children.Add(new Border
        {
            Background = CardBrush, CornerRadius = new CornerRadius(8), Padding = new Thickness(6),
            Child = Picture(Renderer.Render(look, 128), 2),
        });
        var info = new StackPanel { Spacing = 6, VerticalAlignment = VerticalAlignment.Center };
        info.Children.Add(new TextBlock { Text = $"Medabot {id:D3}", FontSize = 22, FontWeight = FontWeight.SemiBold });
        var name = new TextBox { Text = Db.BotNames.Text(id), MinWidth = 280, FontSize = 16 };
        var nameError = new TextBlock { Foreground = Brushes.OrangeRed, TextWrapping = TextWrapping.Wrap };
        name.TextChanged += (_, _) =>
        {
            if (TrySet(() => Db.BotNames.SetText(id, name.Text ?? ""), nameError))
            {
                Mark(id);
                if (_list.SelectedItem is ListBoxItem item)
                {
                    item.Content = $"{id:D3}  {name.Text}";
                }
            }
        };
        info.Children.Add(name);
        info.Children.Add(nameError);
        if (Db.LooksLike.TryGetValue(id, out var from))
        {
            info.Children.Add(new TextBlock { Text = $"Looks like {from:D3} {Db.BotNames.Text(from)} (its own art comes in a later step)", Opacity = 0.7 });
        }

        info.Children.Add(new TextBlock
        {
            Text = "Names use the game's font (capital letters as the game writes them). A longer name moves to free space when the ROM is built.",
            Opacity = 0.6, TextWrapping = TextWrapping.Wrap, MaxWidth = 520, FontSize = 12,
        });
        top.Children.Add(info);
        panel.Children.Add(top);

        // one card per part
        var grid = new Grid { ColumnDefinitions = new ColumnDefinitions("*,*,*,*"), ColumnSpacing = 12 };
        for (var k = 0; k < 4; k++)
        {
            var col = PartCard(id, k);
            Grid.SetColumn(col, k);
            grid.Children.Add(col);
        }

        panel.Children.Add(grid);
        _detail.Content = panel;
    }

    private static bool TrySet(Action set, TextBlock error)
    {
        try
        {
            set();
            error.Text = "";
            return true;
        }
        catch (FormatException e)
        {
            error.Text = e.Message;
            return false;
        }
    }

    private Control PartCard(int id, int k)
    {
        var col = new StackPanel { Spacing = 6 };
        var head = new Border
        {
            Background = KindColors[k], CornerRadius = new CornerRadius(6, 6, 0, 0), Padding = new Thickness(10, 6),
            Child = new TextBlock { Text = KindTitles[k], FontSize = 16, FontWeight = FontWeight.SemiBold, Foreground = Brushes.White },
        };
        var kinds = new bool[4];
        kinds[k] = true;
        var look = Look(id);
        col.Children.Add(Picture(Renderer.Render([look, look, look, look], kinds, 96), 1.5));

        var error = new TextBlock { Foreground = Brushes.OrangeRed, TextWrapping = TextWrapping.Wrap };
        var pname = new TextBox { Text = Db.PartNames.Text(id * 4 + k) };
        pname.TextChanged += (_, _) => { if (TrySet(() => Db.PartNames.SetText(id * 4 + k, pname.Text ?? ""), error)) { Mark(id); } };
        var code = new TextBox { Text = Db.PartCodes.Text(id * 4 + k) };
        code.TextChanged += (_, _) => { if (TrySet(() => Db.PartCodes.SetText(id * 4 + k, code.Text ?? ""), error)) { Mark(id); } };
        col.Children.Add(Labeled("Name", pname));
        col.Children.Add(Labeled("Model code", code));
        col.Children.Add(error);

        var fields = k == 3 ? MedabotDatabase.LegFields : MedabotDatabase.Fields;
        Section(col, "Action");
        foreach (var b in new[] { 1, 2, 3 })
        {
            AddField(b);
        }

        Section(col, k == 3 ? "Movement" : "Battle");
        foreach (var b in k == 3 ? new[] { 4, 5, 6, 7, 8, 9 } : new[] { 4, 5, 6, 7, 8, 9, 12 })
        {
            AddField(b);
        }

        Section(col, "Shop and other");
        foreach (var b in k == 3 ? new[] { 11, 12, 10, 0, 13, 14, 15 } : new[] { 11, 10, 0, 13, 14, 15 })
        {
            AddField(b);
        }

        return new Border
        {
            CornerRadius = new CornerRadius(6), Background = CardBrush, BorderBrush = KindColors[k], BorderThickness = new Thickness(1),
            Child = new StackPanel { Children = { head, new Border { Padding = new Thickness(10), Child = col } } },
        };

        void AddField(int b)
        {
            var at = id * 64 + k * 16 + b;
            var field = fields[b];
            Control editor = field switch
            {
                "skill" => Choice(at, SkillChoices(k)),
                "skill_type" => Choice(at, _skillTypes.Select((n, i) => (i, n)).ToList()),
                "gender" => Choice(at, [(0, "male"), (1, "female")]),
                _ => Number(at),
            };
            col.Children.Add(Labeled(Help.TryGetValue(field, out var h) ? $"{field} — {h}" : field, editor));
        }

        Control Number(int at)
        {
            var box = new NumericUpDown { Minimum = 0, Maximum = 255, Value = Db.PartData[at], Increment = 1, FormatString = "0" };
            box.ValueChanged += (_, e) =>
            {
                if (e.NewValue is { } v)
                {
                    Db.PartData[at] = (byte)v;
                    Mark(id);
                }
            };
            return box;
        }

        Control Choice(int at, List<(int Value, string Name)> options)
        {
            var v = Db.PartData[at];
            if (options.All(o => o.Value != v))
            {
                options.Add((v, $"{v} (no name)"));
            }

            var combo = new ComboBox
            {
                ItemsSource = options.Select(o => $"{o.Value}  {o.Name}").ToList(),
                SelectedIndex = options.FindIndex(o => o.Value == v), HorizontalAlignment = HorizontalAlignment.Stretch,
            };
            combo.SelectionChanged += (_, _) =>
            {
                if (combo.SelectedIndex >= 0)
                {
                    Db.PartData[at] = (byte)options[combo.SelectedIndex].Value;
                    Mark(id);
                }
            };
            return combo;
        }
    }

    private static void Section(Panel panel, string title) =>
        panel.Children.Add(new TextBlock { Text = title.ToUpperInvariant(), FontSize = 11, FontWeight = FontWeight.Bold, Opacity = 0.55, Margin = new Thickness(0, 8, 0, 0) });

    /// <summary>Skills by id; the legs' "skill" is the leg type (ids from 100).</summary>
    private List<(int, string)> SkillChoices(int kind) => kind == 3
        ? _legTypes.Select((n, i) => (100 + i, n)).ToList()
        : _skills.Select((n, i) => (i, n)).ToList();

    private static Control Labeled(string label, Control editor)
    {
        var p = new StackPanel { Spacing = 1 };
        p.Children.Add(new TextBlock { Text = label, Opacity = 0.75, FontSize = 11, TextWrapping = TextWrapping.Wrap });
        p.Children.Add(editor);
        return p;
    }
}
