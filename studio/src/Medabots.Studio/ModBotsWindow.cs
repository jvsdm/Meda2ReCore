using System.Diagnostics;
using System.Text.Json.Nodes;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Controls.Primitives;
using Avalonia.Layout;
using Avalonia.Media;
using Avalonia.Platform.Storage;
using Medabots.Data.Database;
using Medabots.Data.Formats;
using Medabots.Data.Gba;
using Medabots.Data.Graphics;
using Medabots.Data.Maps;
using Medabots.Data.Mods;
using Medabots.Data.Project;
using Medabots.Data.Text;

namespace Medabots.Studio;

/// <summary>
/// A Meda2 ReCore mod's Medabots, like RPG Maker's database: the mod's bots (green) and the game's 120 on the left; on
/// the right a mod bot's base, names (the game's languages and any other by its code), part stats (the base's unless changed), colours, shops and
/// encounters, or a game bot as it is, with "Make a mod bot from it". A change is written to bots/&lt;key&gt;.json at once.
/// </summary>
public sealed class ModBotsWindow : Window
{
    private readonly StudioProject _project;
    private readonly StudioSettings _settings;
    private readonly Action<string> _status;
    private readonly MedabotDatabase? _db;
    private readonly BotRenderer? _renderer;
    private readonly BotPoses? _poses;
    private readonly byte[]? _rom;
    private List<ModMove> _moves = []; // the mod's anim/seq moves (the preview's list, after the game's)
    private BotPoses? _formPoses; // with the Navi's molds (Meda2 ReCore's --poses-dump), for the Medachange forms
    private readonly string[] _skills = [], _legTypes = [], _specialities = [];
    private readonly ListBox _list = new();
    private readonly TextBox _search = new() { PlaceholderText = "Search…" };
    private readonly ContentControl _detail = new();
    private TextBlock _check = new();
    private bool _filling;
    private readonly List<string> _addedLangs = []; // added with "+", before a name is written in them
    private static readonly IBrush ModBrush = new SolidColorBrush(Color.FromArgb(0x40, 0x3E, 0x9E, 0x5A));
    private static readonly string[] PartTitles = ["Head", "Right arm", "Left arm", "Legs"];
    private static readonly string[] Phases =
    [
        "0 new game", "1 Nae's Medal", "2 the Town Map", "3 the Bat Medal letter", "4 the night back home", "5 Earthkrono", "6 the tag game",
        "7 back to the present",
    ];

    public ModBotsWindow() : this(null!, null!, _ => { })
    {
    }

    /// <summary>Shows the bots that have this (from Find everywhere).</summary>
    public void Find(string text) => _search.Text = text;

    public ModBotsWindow(StudioProject project, StudioSettings settings, Action<string> status)
    {
        _project = project;
        _settings = settings;
        _status = status;
        Title = "Medabots (mod) — " + (project?.Name ?? "");
        Width = 1380;
        Height = 820;
        WindowStartupLocation = WindowStartupLocation.CenterOwner;
        if (project?.BaseRomFile is { } romFile && File.Exists(romFile))
        {
            var rom = File.ReadAllBytes(romFile);
            _db = MedabotDatabase.Extract(rom);
            _renderer = new BotRenderer(rom);
            _poses = new BotPoses(rom);
            _rom = rom;
            (_skills, _legTypes, _specialities) = MedabotDatabase.GameLists(rom);
            _skills = [.. _skills, .. ModBots.M3TechniqueNames]; // techniques 60-70
        }

        if (project?.Mod is { } mod)
        {
            _moves = ModMoves.Load(mod.Root);
            _poses = _poses is null ? null : ModPoses.Of(_poses, mod.Root);
        }

        _search.TextChanged += (_, _) => FillList();
        _list.SelectionChanged += (_, _) =>
        {
            if (!_filling && _list.SelectedItem is ListBoxItem { Tag: { } tag })
            {
                Show(tag);
            }
        };
        var add = new Button { Content = "+ New", HorizontalAlignment = HorizontalAlignment.Stretch };
        ToolTip.SetTip(add, "A new bot of the mod from the game bot selected (or Metabee): its drawings, skeleton and attacks, its names to change");
        add.Click += (_, _) => NewBot(_list.SelectedItem is ListBoxItem { Tag: int id } ? id : 0, null);
        var dup = new Button { Content = "Duplicate", HorizontalAlignment = HorizontalAlignment.Stretch };
        dup.Click += (_, _) =>
        {
            if (_list.SelectedItem is ListBoxItem { Tag: string key })
            {
                NewBot(-1, ModBots.Load(ModBots.Files(_project.Mod!.Root)[key]));
            }
        };
        var del = new Button { Content = "Delete…", HorizontalAlignment = HorizontalAlignment.Stretch };
        del.Click += async (_, _) => await Delete();
        var buttons = new UniformGrid { Columns = 3, Margin = new Thickness(0, 6, 0, 0) };
        buttons.Children.Add(add);
        buttons.Children.Add(dup);
        buttons.Children.Add(del);
        var left = new DockPanel { Width = 300, Margin = new Thickness(8) };
        DockPanel.SetDock(_search, Dock.Top);
        DockPanel.SetDock(buttons, Dock.Bottom);
        left.Children.Add(_search);
        left.Children.Add(buttons);
        left.Children.Add(_list);
        var root = new DockPanel();
        DockPanel.SetDock(left, Dock.Left);
        root.Children.Add(left);
        root.Children.Add(new ScrollViewer { Content = _detail, Padding = new Thickness(8) });
        Content = root;
        if (project is null)
        {
            return;
        }

        if (_db is null)
        {
            _detail.Content = new TextBlock { Text = "The game's bots come from the original ROM: set it (File → the mod's base ROM) and open this again.", Margin = new Thickness(12) };
            return;
        }

        FillList();
    }

    private string BotsDir => Path.Combine(_project.Mod!.Root, "bots");

    private string BotName(int id) => $"{id:D3}  {_db!.BotNames.Text(id)}";

    private void FillList(object? select = null)
    {
        _filling = true;
        select ??= (_list.SelectedItem as ListBoxItem)?.Tag;
        _list.Items.Clear();
        var q = _search.Text?.Trim() ?? "";
        bool Match(string s) => q.Length == 0 || s.Contains(q, StringComparison.OrdinalIgnoreCase);
        ListBoxItem? pick = null;
        foreach (var (key, path) in ModBots.Files(_project.Mod!.Root))
        {
            string text;
            try
            {
                var bot = ModBots.Load(path);
                var b = ModBots.BaseOf(bot, _db!);
                text = $"{ModBots.Name(bot, "en-US", 0)}  [{key}]  ← {(b >= 0 ? _db!.BotNames.Text(b) : "?")}";
            }
            catch (System.Text.Json.JsonException)
            {
                text = $"[{key}]  (invalid JSON)";
            }

            if (Match(text))
            {
                var item = new ListBoxItem { Content = text, Tag = key, Background = ModBrush };
                _list.Items.Add(item);
                if (key.Equals(select))
                {
                    pick = item;
                }
            }
        }

        for (var i = 0; i < ModBots.GameBots; i++)
        {
            var text = BotName(i);
            if (Match(text))
            {
                var item = new ListBoxItem { Content = text, Tag = i };
                _list.Items.Add(item);
                if (select is int s && s == i)
                {
                    pick = item;
                }
            }
        }

        _filling = false;
        if (pick is not null)
        {
            _list.SelectedItem = pick;
            Show(pick.Tag!);
        }
    }

    private void Show(object tag)
    {
        if (tag is int id)
        {
            _detail.Content = GameBot(id);
        }
        else if (tag is string key && ModBots.Files(_project.Mod!.Root).TryGetValue(key, out var path))
        {
            try
            {
                _detail.Content = ModBot(key, path, ModBots.Load(path));
            }
            catch (System.Text.Json.JsonException ex)
            {
                _detail.Content = new TextBlock { Text = $"bots/{key}.json: {ex.Message}", TextWrapping = TextWrapping.Wrap };
            }
        }
    }

    private Image Preview(int bot, GbaColor[]? palette, IReadOnlyDictionary<(int Kind, int Piece), byte[]>? art = null)
    {
        var frame = _renderer!.Render([bot, bot, bot, bot], null, 128, palette, art: art);
        var image = new Image { Source = MainWindow.ToBitmapAlpha(frame), Width = 256, Height = 256, Stretch = Stretch.Fill };
        RenderOptions.SetBitmapInterpolationMode(image, Avalonia.Media.Imaging.BitmapInterpolationMode.None);
        return image;
    }

    // the Medabot moving, beside its name: the attacking part and a move (BotAnimPreview)
    private BotAnimPreview Moving(int bot, GbaColor[]? palette, Func<int, int> moveOf, IReadOnlyDictionary<(int Kind, int Piece), byte[]>? art = null) =>
        new(_renderer!.Rig([bot, bot, bot, bot]), _rom!, _poses!, palette, moveOf, _skills, ModScripts(), art);

    // the mod's valid moves, named by key (a part's "anim": "<key>")
    private List<MoveScript> ModScripts() => _moves.Where(m => m.Script is not null).Select(m => MoveScript.FromText(m.Key, m.Script!.ToText())).ToList();

    private List<string> ModKeys() => _moves.Where(m => m.Script is not null).Select(m => m.Key).ToList();

    // the poses of the game Meda2 ReCore runs (the Navi's molds move too), else the ROM's
    private BotPoses FormPoses() => _formPoses ??= NativeDumps.Poses(_settings.NativeExe) is { } j ? ModPoses.Of(new BotPoses(_rom!, j), _project.Mod!.Root) : _poses!;

    // a Medachange form's colours for part kind k: its first piece's palette, else the legs' (what the game checks)
    private static GbaColor[] FormPalette(BotRig rig, int k) =>
        rig.Lists[k].Concat(rig.Lists[3]).Select(e => rig.Palettes.GetValueOrDefault(e.Key)).FirstOrDefault(p => p is not null) ?? new GbaColor[16];

    private string Value(int part, ModBots.Field f, int v) => f.Name switch
    {
        "technique" when v < _skills.Length => $"{v}  {_skills[v]}",
        "leg_type" when v - 100 >= 0 && v - 100 < _legTypes.Length => $"{v}  {_legTypes[v - 100]}",
        "speciality" when part < 3 && v < _specialities.Length => $"{v}  {_specialities[v]}",
        _ => v.ToString(),
    };

    // ---- a game bot ----

    private Control GameBot(int id)
    {
        var panel = new StackPanel { Spacing = 8 };
        var make = new Button { Content = "Make a mod bot from it" };
        ToolTip.SetTip(make, "A bot of the mod with this one as its base: the same drawings, attacks and stats until changed");
        make.Click += (_, _) => NewBot(id, null);
        var head = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 16 };
        head.Children.Add(Preview(id, null));
        var info = new StackPanel { Spacing = 6, VerticalAlignment = VerticalAlignment.Center };
        info.Children.Add(new TextBlock { Text = BotName(id), FontSize = 22 });
        info.Children.Add(new TextBlock { Text = "A bot of the game (read only). Its parts: " + string.Join(", ", Enumerable.Range(0, 4).Select(k => _db!.PartNames.Text(id * 4 + k))), TextWrapping = TextWrapping.Wrap, Opacity = 0.75 });
        if (Glossary.JapaneseNames(_settings.TranslationDir, id) is var ja && ja[0].Length > 0)
        {
            info.Children.Add(new TextBlock { Text = $"Japanese: {ja[0]}. Parts: {string.Join(", ", ja.Skip(1))}", TextWrapping = TextWrapping.Wrap, Opacity = 0.75 });
        }

        info.Children.Add(make);
        info.Width = 420;
        head.Children.Add(info);
        head.Children.Add(Moving(id, null, k => _db!.PartData[id * 64 + k * 16 + 1]));
        panel.Children.Add(head);
        var grid = new Grid { ColumnDefinitions = new ColumnDefinitions("*,*,*,*") };
        for (var k = 0; k < 4; k++)
        {
            var col = new StackPanel { Spacing = 2, Margin = new Thickness(4) };
            col.Children.Add(new TextBlock { Text = $"{PartTitles[k]}: {_db!.PartNames.Text(id * 4 + k)}", FontWeight = FontWeight.Bold });
            foreach (var f in ModBots.FieldsOf(k))
            {
                col.Children.Add(new TextBlock { Text = $"{f.Name}: {Value(k, f, _db.PartData[id * 64 + k * 16 + f.Byte])}", FontSize = 12 });
            }

            Grid.SetColumn(col, k);
            grid.Children.Add(col);
        }

        panel.Children.Add(grid);
        return panel;
    }

    // ---- a mod bot ----

    private Control ModBot(string key, string path, JsonObject bot)
    {
        var baseId = Math.Max(0, ModBots.BaseOf(bot, _db!));
        var panel = new StackPanel { Spacing = 10 };
        _check = new TextBlock { TextWrapping = TextWrapping.Wrap, Margin = new Thickness(0, 4) };
        int BaseNow() => Math.Max(0, ModBots.BaseOf(bot, _db!));
        GbaColor[] Pal() => ModBots.Palette(bot) ?? _renderer!.HeadPalette(BaseNow());
        Dictionary<(int Kind, int Piece), byte[]> Art() => ModBotArt.Load(_project.Mod!.Root, key, Pal());
        // Normal / Medachange: the pictures and the animation of the bot, or of its form (Meda2 ReCore's --rig-dump)
        var formView = false;
        int FormNow() => (int?)bot["medachange"]?["form"] ?? 0;
        BotRig? FormRig() => FormNow() > 0 ? NativeDumps.FormRig(_settings.NativeExe, FormNow()) : null;
        Dictionary<(int Kind, int Piece), byte[]> FormArt(BotRig rig)
        {
            var all = new Dictionary<(int Kind, int Piece), byte[]>();
            for (var k = 0; k < 4; k++)
            {
                foreach (var (at, px) in ModBotArt.Load(_project.Mod!.Root, key, FormPalette(rig, k), form: true).Where(a => a.Key.Kind == k))
                {
                    all[at] = px;
                }
            }

            return all;
        }

        int DriveTechnique(int k) => (int?)bot["medachange"]?["drives"]?[new[] { "a", "b", "c" }[k]]?["technique"] ?? ModBots.Record(bot, _db!, k)[1];
        Control NoForm() => new TextBlock
        {
            Text = "The form's picture comes from Meda2 ReCore (the Navi pack on, and an exe that knows --rig-dump: File → Settings).",
            TextWrapping = TextWrapping.Wrap, Width = 256, Opacity = 0.75, VerticalAlignment = VerticalAlignment.Center,
        };
        Control PreviewNow()
        {
            if (!formView)
            {
                return Preview(BaseNow(), ModBots.Palette(bot), Art());
            }

            if (FormRig() is not { } rig)
            {
                return NoForm();
            }

            var image = new Image { Source = MainWindow.ToBitmapAlpha(BotRenderer.Render(rig, size: 128, art: FormArt(rig))), Width = 256, Height = 256, Stretch = Stretch.Fill };
            RenderOptions.SetBitmapInterpolationMode(image, Avalonia.Media.Imaging.BitmapInterpolationMode.None);
            return image;
        }

        Control MovingMod()
        {
            if (!formView)
            {
                return Moving(BaseNow(), ModBots.Palette(bot), k => ModBots.MoveIndex(ModBots.Anim(bot, k), ModKeys(), ModBots.Record(bot, _db!, k)[1]), Art());
            }

            // a Drive's anim: 255 (or none) its technique's, else a game move or one of the mod's
            int DriveMove(int k)
            {
                var anim = bot["medachange"]?["drives"]?[new[] { "a", "b", "c" }[k]]?["anim"];
                return anim is JsonValue v && v.TryGetValue<int>(out var n) && n == 255 ? DriveTechnique(k) : ModBots.MoveIndex(anim, ModKeys(), DriveTechnique(k));
            }

            return FormRig() is { } rig ? new BotAnimPreview(rig, _rom!, FormPoses(), null, DriveMove, _skills, ModScripts(), FormArt(rig)) : new TextBlock();
        }

        var previewHost = new ContentControl { Content = PreviewNow() };
        var piecesHost = new ContentControl();
        var piecesTitle = Section("");
        var movingHost = new ContentControl { Content = MovingMod() };
        var drivesHost = new ContentControl();
        var ready = false; // the boxes being filled raise their change events: nothing is written for those
        void Changed(bool redraw = false)
        {
            if (!ready)
            {
                return;
            }

            ModBots.Save(path, bot);
            var err = ModBots.Check(bot, _db!);
            _check.Text = err is null ? $"bots/{key}.json saved." : $"bots/{key}.json saved, but the game will refuse it: {err}";
            _check.Foreground = err is null ? Brushes.LightGreen : Brushes.Orange;
            if (redraw)
            {
                previewHost.Content = PreviewNow();
                movingHost.Content = MovingMod();
                piecesHost.Content = Pieces();
                drivesHost.Content = Drives();
            }
        }

        // header: picture, key, base
        var head = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 16 };
        head.Children.Add(previewHost);
        var info = new StackPanel { Spacing = 6, VerticalAlignment = VerticalAlignment.Center, Width = 440 };
        info.Children.Add(new TextBlock { Text = $"{ModBots.Name(bot, "en-US", 0)}  [{key}]", FontSize = 22 });
        info.Children.Add(new TextBlock
        {
            Text = "A bot of the mod. The save keeps it by mod id and key (the file name): do not rename it once players have its parts. " +
                   "It has its base's skeleton, animations and attacks, and the base's pictures unless it has its own (Pictures, below).",
            TextWrapping = TextWrapping.Wrap, Opacity = 0.75,
        });
        var baseBox = new ComboBox { ItemsSource = Enumerable.Range(0, ModBots.GameBots).Select(BotName).ToList(), SelectedIndex = baseId, Width = 300, MaxDropDownHeight = 500 };
        baseBox.SelectionChanged += (_, _) =>
        {
            if (baseBox.SelectedIndex >= 0 && baseBox.SelectedIndex != ModBots.BaseOf(bot, _db!))
            {
                bot["base"] = baseBox.SelectedIndex;
                Changed(true);
                Show(key);
            }
        };
        info.Children.Add(Labeled("Base", baseBox));
        // Medachange: on / off, the form, and which of the two the pictures and the animation show
        var mcOn = new CheckBox { Content = "It has a Medachange", IsChecked = bot["medachange"] is JsonObject };
        var formBox = new NumericUpDown { Minimum = 1, Maximum = 53, Value = Math.Max(1, FormNow()), FormatString = "0", Width = 110, IsEnabled = mcOn.IsChecked == true };
        ToolTip.SetTip(formBox, "The game's form (1-53, the Navi's): its picture, and unless changed below its legs and Drives");
        var normal = new ToggleButton { Content = "Normal", IsChecked = true };
        var transformed = new ToggleButton { Content = "Medachange", IsEnabled = mcOn.IsChecked == true };
        void View(bool form)
        {
            formView = form && bot["medachange"] is JsonObject;
            normal.IsChecked = !formView;
            transformed.IsChecked = formView;
            previewHost.Content = PreviewNow();
            movingHost.Content = MovingMod();
            piecesHost.Content = Pieces();
        }

        normal.Click += (_, _) => View(false);
        transformed.Click += (_, _) => View(true);
        mcOn.IsCheckedChanged += (_, _) =>
        {
            if (mcOn.IsChecked == true)
            {
                bot["medachange"] ??= new JsonObject { ["form"] = (int)(formBox.Value ?? 1) };
            }
            else
            {
                bot.Remove("medachange");
            }

            formBox.IsEnabled = transformed.IsEnabled = mcOn.IsChecked == true;
            Changed();
            drivesHost.Content = Drives();
            View(formView && mcOn.IsChecked == true);
        };
        formBox.ValueChanged += (_, e) =>
        {
            if (e.NewValue is { } v && bot["medachange"] is JsonObject mc)
            {
                mc["form"] = (int)v;
                Changed();
                View(formView);
            }
        };
        info.Children.Add(new StackPanel
        {
            Orientation = Orientation.Horizontal, Spacing = 8,
            Children = { mcOn, new TextBlock { Text = "Form", VerticalAlignment = VerticalAlignment.Center }, formBox },
        });
        info.Children.Add(new StackPanel
        {
            Orientation = Orientation.Horizontal, Spacing = 6,
            Children = { new TextBlock { Text = "Show", VerticalAlignment = VerticalAlignment.Center, Width = 50 }, normal, transformed },
        });
        var check = new Button { Content = "Check with Meda2 ReCore" };
        ToolTip.SetTip(check, "--mod-check on the mod: the game's own verdict (the first error, or ok)");
        check.Click += async (_, _) => await ModCheck();
        info.Children.Add(check);
        info.Children.Add(_check);
        head.Children.Add(info);
        head.Children.Add(movingHost);
        panel.Children.Add(head);

        // names: a column per language, the game's four, then any other by its code
        var namesHost = new ContentControl();
        Control Names()
        {
            var langs = ModLangs.OfMod(_project.Mod!.Root).Union(ModLangs.Of(bot["names"]), StringComparer.OrdinalIgnoreCase)
                .Union(_addedLangs, StringComparer.OrdinalIgnoreCase).ToList();
            var names = new Grid
            {
                ColumnDefinitions = new ColumnDefinitions("110," + string.Join(",", langs.Select(_ => langs.Count > 5 ? "190" : "*"))),
                RowDefinitions = new RowDefinitions(string.Join(",", Enumerable.Repeat("Auto", 6))),
            };
            for (var l = 0; l < langs.Count; l++)
            {
                var lang = langs[l];
                var t = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 6, Margin = new Thickness(4), Children = { new TextBlock { Text = lang, FontWeight = FontWeight.Bold, VerticalAlignment = VerticalAlignment.Center } } };
                if (!ModLangs.Game.Contains(lang, StringComparer.OrdinalIgnoreCase))
                {
                    var drop = new Button { Content = "×", Padding = new Thickness(6, 0) };
                    ToolTip.SetTip(drop, $"Take this bot's {lang} names out (the column stays while something else of the mod uses {lang})");
                    drop.Click += (_, _) =>
                    {
                        (bot["names"] as JsonObject)?.Remove(lang);
                        _addedLangs.Remove(lang);
                        Changed();
                        namesHost.Content = Names();
                    };
                    t.Children.Add(drop);
                }

                Grid.SetColumn(t, l + 1);
                names.Children.Add(t);
            }

            var plus = LangPicker.Button(langs, code =>
            {
                _addedLangs.Add(code);
                namesHost.Content = Names();
                _status($"{code}: write the names; a field left empty shows the en-US one" + (ModLangs.Game.Contains(code) ? "." : ". Meda2 ReCore keeps them for when it has this language."));
            });
            var title = Section("Names (at most 14 characters, 12 in Japanese; only en-US needs all five: an empty field shows the en-US one)");
            title.VerticalAlignment = VerticalAlignment.Center;
            var top = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 10, Children = { title, plus } };

            for (var s = 0; s < 5; s++)
            {
                var label = new TextBlock { Text = s == 0 ? "Bot" : PartTitles[s - 1], VerticalAlignment = VerticalAlignment.Center };
                Grid.SetRow(label, s + 1);
                names.Children.Add(label);
                for (var l = 0; l < langs.Count; l++)
                {
                    var (lang, slot) = (langs[l], s);
                    var box = new TextBox { Text = ModBots.Name(bot, lang, slot), MaxLength = ModBots.MaxName, Margin = new Thickness(2) };
                    if (l > 0)
                    {
                        box.PlaceholderText = ModBots.Name(bot, "en-US", slot);
                    }

                    void Room()
                    {
                        if (ModLangs.Room(box.Text ?? "") > ModBots.MaxName)
                        {
                            box.BorderBrush = Brushes.Orange;
                            ToolTip.SetTip(box, "Too long: Japanese letters take more room, at most 12 of them");
                        }
                        else
                        {
                            box.ClearValue(BorderBrushProperty);
                            ToolTip.SetTip(box, null);
                        }
                    }

                    Room();
                    box.TextChanged += (_, _) =>
                    {
                        Room();
                        if ((box.Text ?? "") == ModBots.Name(bot, lang, slot))
                        {
                            return;
                        }

                        ModBots.SetName(bot, lang, slot, box.Text ?? "");
                        Changed();
                    };
                    Grid.SetRow(box, s + 1);
                    Grid.SetColumn(box, l + 1);
                    names.Children.Add(box);
                }
            }

            return new StackPanel
            {
                Children =
                {
                    top,
                    langs.Count > 5 ? new ScrollViewer { Content = names, HorizontalScrollBarVisibility = ScrollBarVisibility.Auto, VerticalScrollBarVisibility = ScrollBarVisibility.Disabled, Padding = new Thickness(0, 0, 0, 14) } : names,
                },
            };
        }

        namesHost.Content = Names();
        panel.Children.Add(namesHost);

        // stats
        panel.Children.Add(Section("Stats (the base's unless changed; a changed one is in bold, and going back to the base's value takes it out of the file)"));
        var stats = new Grid { ColumnDefinitions = new ColumnDefinitions("*,*,*,*") };
        for (var k = 0; k < 4; k++)
        {
            var part = k;
            var col = new StackPanel { Spacing = 1, Margin = new Thickness(4) };
            col.Children.Add(new TextBlock { Text = PartTitles[k], FontWeight = FontWeight.Bold });
            var rec = ModBots.Record(bot, _db!, k);
            foreach (var f in ModBots.FieldsOf(k))
            {
                var field = f;
                var baseValue = _db!.PartData[baseId * 64 + k * 16 + f.Byte];
                var label = new TextBlock { Text = f.Name, FontSize = 12, FontWeight = rec[f.Byte] != baseValue ? FontWeight.Bold : FontWeight.Normal };
                var hint = new TextBlock { FontSize = 11, Opacity = 0.65, Text = Value(k, f, rec[f.Byte]) == rec[f.Byte].ToString() ? "" : Value(k, f, rec[f.Byte])[(rec[f.Byte].ToString().Length + 2)..] };
                var box = new NumericUpDown { Minimum = f.Lo, Maximum = f.Hi, Value = Math.Clamp(rec[f.Byte], f.Lo, f.Hi), FormatString = "0", Increment = 1 };
                ToolTip.SetTip(box, $"{f.Help}. The base's: {Value(k, f, baseValue)}");
                box.ValueChanged += (_, e) =>
                {
                    if (e.NewValue is { } v)
                    {
                        ModBots.SetStat(bot, _db!, part, field, (int)v);
                        label.FontWeight = (int)v != baseValue ? FontWeight.Bold : FontWeight.Normal;
                        var shown = Value(part, field, (int)v);
                        hint.Text = shown == ((int)v).ToString() ? "" : shown[(((int)v).ToString().Length + 2)..];
                        Changed();
                    }
                };
                var row = new Grid { ColumnDefinitions = new ColumnDefinitions("110,*") };
                var names2 = new StackPanel { VerticalAlignment = VerticalAlignment.Center, Children = { label, hint } };
                row.Children.Add(names2);
                Grid.SetColumn(box, 1);
                row.Children.Add(box);
                col.Children.Add(row);
            }

            if (k < 3)
            {
                col.Children.Add(AnimRow(bot, k, () => Changed(true)));
            }

            Grid.SetColumn(col, k);
            stats.Children.Add(col);
        }

        panel.Children.Add(stats);

        // pictures, piece by piece (bots/<key>/art: Medabots-Native docs/MODS.md "Art")
        panel.Children.Add(piecesTitle);
        Control Pieces()
        {
            var formRig = formView ? FormRig() : null;
            piecesTitle.Text = formView
                ? "Pictures of the Medachange form (piece by piece, in the form's colours; a piece with no picture of its own is the form's)"
                : "Pictures (piece by piece, in the bot's 16 colours; a piece with no picture of its own is the base's. Export one to draw over it)";
            if (formView && formRig is null)
            {
                return NoForm();
            }

            var rig = formRig ?? _renderer!.Rig([BaseNow(), BaseNow(), BaseNow(), BaseNow()]);
            GbaColor[] PalOf(int k) => formRig is not null ? FormPalette(formRig, k) : Pal();
            var isForm = formRig is not null;
            var prefix = isForm ? "form_" : "";
            var grid = new Grid { ColumnDefinitions = new ColumnDefinitions("*,*,*,*") };
            var art = isForm ? FormArt(formRig!) : Art();
            for (var k = 0; k < 4; k++)
            {
                var kind = k;
                var col = new StackPanel { Spacing = 4, Margin = new Thickness(4) };
                col.Children.Add(new TextBlock { Text = PartTitles[k], FontWeight = FontWeight.Bold });
                var pieces = BotRenderer.Pieces(rig, k);
                for (var n = 0; n < pieces.Count; n++)
                {
                    var (piece, info) = (n, pieces[n]);
                    var own = art.GetValueOrDefault((kind, piece));
                    var frame = BotRenderer.RenderPiece(rig, kind, piece, PalOf(kind), own);
                    var img = new Image { Source = MainWindow.ToBitmapAlpha(frame), Width = info.W * 2, Height = info.H * 2, Stretch = Stretch.Fill };
                    RenderOptions.SetBitmapInterpolationMode(img, Avalonia.Media.Imaging.BitmapInterpolationMode.None);
                    var import = new Button { Content = "Import PNG…", FontSize = 11 };
                    ToolTip.SetTip(import, $"A {info.W}x{info.H} PNG: each pixel takes the nearest of the {(isForm ? "form's" : "bot's")} 16 colours (under half opaque: transparent)");
                    import.Click += async (_, _) =>
                    {
                        var from = await StorageProvider.OpenFilePickerAsync(new FilePickerOpenOptions
                        {
                            Title = $"{PartTitles[kind]}, piece {piece} ({info.W}x{info.H})", AllowMultiple = false,
                            FileTypeFilter = [new FilePickerFileType("PNG") { Patterns = ["*.png"] }],
                        });
                        if (from.Count == 0 || from[0].TryGetLocalPath() is not { } path)
                        {
                            return;
                        }

                        var why = ModBotArt.Import(_project.Mod!.Root, key, kind, piece, info.W, info.H, File.ReadAllBytes(path), PalOf(kind), isForm);
                        _check.Text = why is null ? $"bots/{key}/art/{prefix}{ModBotArt.Parts[kind]}_{piece}.png saved." : $"{Path.GetFileName(path)}: {why}";
                        _check.Foreground = why is null ? Brushes.LightGreen : Brushes.Orange;
                        Changed(true);
                    };
                    var export = new Button { Content = "Export…", FontSize = 11 };
                    ToolTip.SetTip(export, "This piece as a PNG (the base's, or its own), to draw over it");
                    export.Click += async (_, _) =>
                    {
                        var to = await StorageProvider.SaveFilePickerAsync(new FilePickerSaveOptions
                        {
                            Title = "Export the piece", SuggestedFileName = $"{prefix}{ModBotArt.Parts[kind]}_{piece}.png", DefaultExtension = "png",
                        });
                        if (to?.TryGetLocalPath() is { } path)
                        {
                            var f = BotRenderer.RenderPiece(rig, kind, piece, PalOf(kind), art.GetValueOrDefault((kind, piece)));
                            var px = new uint[f.Width * f.Height];
                            for (var i = 0; i < px.Length; i++)
                            {
                                px[i] = (uint)f.Bgra[i * 4 + 3] << 24 | (uint)f.Bgra[i * 4 + 2] << 16 | (uint)f.Bgra[i * 4 + 1] << 8 | f.Bgra[i * 4];
                            }

                            File.WriteAllBytes(path, RgbaPng.Write(new RgbaImage(f.Width, f.Height, px)));
                            _check.Text = $"{Path.GetFileName(path)} exported.";
                        }
                    };
                    var back = new Button { Content = "✕", FontSize = 11, IsVisible = own is not null };
                    ToolTip.SetTip(back, $"Back to the {(isForm ? "form's" : "base's")} picture (deletes the file)");
                    back.Click += (_, _) =>
                    {
                        ModBotArt.Remove(_project.Mod!.Root, key, kind, piece, isForm);
                        _check.Text = $"bots/{key}/art/{prefix}{ModBotArt.Parts[kind]}_{piece}.png deleted: the {(isForm ? "form's" : "base's")} picture.";
                        Changed(true);
                    };
                    col.Children.Add(new StackPanel
                    {
                        Orientation = Orientation.Horizontal, Spacing = 6,
                        Children =
                        {
                            new Border { Background = new SolidColorBrush(Color.FromRgb(0x30, 0x30, 0x40)), Child = img, VerticalAlignment = VerticalAlignment.Top },
                            new StackPanel
                            {
                                Spacing = 2,
                                Children =
                                {
                                    new TextBlock { Text = $"piece {piece}, {info.W}x{info.H}" + (own is not null ? "  (its own)" : ""), FontSize = 11, Opacity = 0.75 },
                                    import, export, back,
                                },
                            },
                        },
                    });
                }

                Grid.SetColumn(col, k);
                grid.Children.Add(col);
            }

            return grid;
        }

        piecesHost.Content = Pieces();
        panel.Children.Add(piecesHost);

        // colours
        panel.Children.Add(Section("Colours (16; colour 0 is transparent; the same on all four parts, in every screen; 5 bits a channel)"));
        var own = new CheckBox { Content = "Colours of its own (off: the base's)", IsChecked = ModBots.Palette(bot) is not null };
        var swatches = new WrapPanel();
        void FillSwatches()
        {
            swatches.Children.Clear();
            var pal = ModBots.Palette(bot);
            swatches.IsVisible = pal is not null;
            for (var i = 0; pal is not null && i < 16; i++)
            {
                var index = i;
                var c = pal[i];
                var box = new TextBox { Text = $"#{c.R:X2}{c.G:X2}{c.B:X2}", Width = 86, FontSize = 12 };
                var sw = new Border { Width = 86, Height = 18, Background = new SolidColorBrush(Color.FromRgb(c.R, c.G, c.B)), CornerRadius = new CornerRadius(3) };
                box.LostFocus += (_, _) =>
                {
                    var t = (box.Text ?? "").Trim();
                    if (t.Length == 7 && t[0] == '#' && int.TryParse(t[1..], System.Globalization.NumberStyles.HexNumber, null, out var rgb))
                    {
                        var p = ModBots.Palette(bot)!;
                        p[index] = GbaColor.FromRgb(rgb >> 16, (rgb >> 8) & 255, rgb & 255);
                        ModBots.SetPalette(bot, p);
                        Changed(true);
                        FillSwatches();
                    }
                };
                swatches.Children.Add(new StackPanel { Margin = new Thickness(2), Children = { sw, box, new TextBlock { Text = index.ToString(), FontSize = 10, Opacity = 0.6, HorizontalAlignment = HorizontalAlignment.Center } } });
            }
        }

        own.IsCheckedChanged += (_, _) =>
        {
            ModBots.SetPalette(bot, own.IsChecked == true ? _renderer!.HeadPalette(Math.Max(0, ModBots.BaseOf(bot, _db!))) : null);
            Changed(true);
            FillSwatches();
        };
        FillSwatches();
        panel.Children.Add(own);
        panel.Children.Add(swatches);

        // Medachange (Medabots-Native docs/MODS.md "medachange"): the Drives and the form's legs, as the parts' stats
        Control Drives() => bot["medachange"] is JsonObject
            ? new StackPanel
            {
                Spacing = 4,
                Children =
                {
                    Section("Medachange: the Drives (in the form, in place of head, right arm and left arm) and the form's legs. An empty field is the form's"),
                    DrivesGrid(bot, () => Changed()),
                },
            }
            : new TextBlock();
        drivesHost.Content = Drives();
        panel.Children.Add(drivesHost);

        // shops
        panel.Children.Add(Section("Shops (its four parts are sold in the rows the shop leaves free; stocks 2, 7, 10 and 14 are full)"));
        var shops = new WrapPanel();
        var have = ModBots.ShopList(bot);
        for (var s = 0; s < ModBots.Shops; s++)
        {
            var shop = s;
            var cb = new CheckBox { Content = $"Shop {s}", IsChecked = have.Contains(s), Margin = new Thickness(0, 0, 12, 0) };
            cb.IsCheckedChanged += (_, _) =>
            {
                var list = ModBots.ShopList(bot);
                list.Remove(shop);
                if (cb.IsChecked == true)
                {
                    list.Add(shop);
                }

                ModBots.SetShops(bot, list);
                Changed();
            };
            shops.Children.Add(cb);
        }

        panel.Children.Add(shops);

        // encounters
        panel.Children.Add(Section("Encounters (up to 16: in that map's random battles, from that story phase on, the first opponent of its first group becomes this bot)"));
        var encPanel = new StackPanel { Spacing = 4 };
        void FillEncounters()
        {
            encPanel.Children.Clear();
            var list = ModBots.Encounters(bot);
            var areaNames = _project.Areas.Areas.ToDictionary(a => a.Id, a => a.Title ?? a.Name);
            for (var i = 0; i < list.Count; i++)
            {
                var index = i;
                var e = list[i];
                var area = new NumericUpDown { Minimum = 0, Maximum = 65534, Value = e.Area, FormatString = "0", Width = 120 };
                var areaName = new TextBlock { Text = areaNames.GetValueOrDefault(e.Area, ""), Width = 170, VerticalAlignment = VerticalAlignment.Center, TextTrimming = TextTrimming.CharacterEllipsis };
                var phase = new ComboBox { ItemsSource = Phases, SelectedIndex = Math.Clamp(e.FromPhase, 0, Phases.Length - 1), Width = 210 };
                var chance = new NumericUpDown { Minimum = 1, Maximum = 100, Value = e.Chance, FormatString = "0", Width = 110 };
                var level = new NumericUpDown { Minimum = 0, Maximum = 99, Value = e.Level, FormatString = "0", Width = 110 };
                ToolTip.SetTip(chance, "% of the map's random battles");
                ToolTip.SetTip(level, "the bot's level (0: the group's)");
                void Put()
                {
                    var l = ModBots.Encounters(bot);
                    l[index] = new ModBots.Encounter((int)(area.Value ?? 0), Math.Max(0, phase.SelectedIndex), (int)(chance.Value ?? 5), (int)(level.Value ?? 0));
                    ModBots.SetEncounters(bot, l);
                    areaName.Text = areaNames.GetValueOrDefault((int)(area.Value ?? 0), "");
                    Changed();
                }

                area.ValueChanged += (_, _) => Put();
                phase.SelectionChanged += (_, _) => Put();
                chance.ValueChanged += (_, _) => Put();
                level.ValueChanged += (_, _) => Put();
                var remove = new Button { Content = "✕" };
                remove.Click += (_, _) =>
                {
                    var l = ModBots.Encounters(bot);
                    l.RemoveAt(index);
                    ModBots.SetEncounters(bot, l);
                    Changed();
                    FillEncounters();
                };
                encPanel.Children.Add(new StackPanel
                {
                    Orientation = Orientation.Horizontal, Spacing = 6,
                    Children = { new TextBlock { Text = "map", VerticalAlignment = VerticalAlignment.Center }, area, areaName, phase, new TextBlock { Text = "%", VerticalAlignment = VerticalAlignment.Center }, chance, new TextBlock { Text = "level", VerticalAlignment = VerticalAlignment.Center }, level, remove },
                });
            }

            var addEnc = new Button { Content = "+ Encounter", IsEnabled = list.Count < ModBots.MaxEncounters };
            addEnc.Click += (_, _) =>
            {
                var l = ModBots.Encounters(bot);
                l.Add(new ModBots.Encounter(0, 0, 5, 0));
                ModBots.SetEncounters(bot, l);
                Changed();
                FillEncounters();
            };
            encPanel.Children.Add(addEnc);
        }

        FillEncounters();
        panel.Children.Add(encPanel);
        var err = ModBots.Check(bot, _db!);
        _check.Text = err is null ? "" : "The game will refuse it: " + err;
        _check.Foreground = Brushes.Orange;
        Avalonia.Threading.Dispatcher.UIThread.Post(() => ready = true, Avalonia.Threading.DispatcherPriority.Background);
        return panel;
    }

    private static readonly string[] LegFields = ["leg_type", "propulsion", "evasion", "defense", "proximity", "remoteness"];
    private static readonly string[] DriveFields = ["technique", "type", "success", "power", "effect", "anim", "chain", "class", "amount", "mf"];

    // the four columns of a Medachange, as the parts' stats: Drives A, B, C and the form's legs; a field left empty
    // (no number) is the form's own, and is not written
    // parts.<p>.anim: the move the part plays (its skill's, a game move, or one of the mod's anim/seq)
    private Control AnimRow(JsonObject bot, int part, Action changed)
    {
        var keys = ModKeys();
        var items = new List<string> { "its skill's" };
        items.AddRange(Enumerable.Range(0, BotPoses.Moves).Select(m => BotAnimPreview.MoveName(m, _skills)));
        items.AddRange(keys.Select(k => $"mod: {k}"));
        var now = ModBots.Anim(bot, part);
        var at = ModBots.MoveIndex(now, keys, -1);
        var box = new ComboBox { ItemsSource = items, SelectedIndex = at + 1, MaxDropDownHeight = 420, HorizontalAlignment = HorizontalAlignment.Stretch };
        var label = new TextBlock { Text = "anim", FontSize = 12, FontWeight = at >= 0 ? FontWeight.Bold : FontWeight.Normal, VerticalAlignment = VerticalAlignment.Center };
        ToolTip.SetTip(box, "The move this part plays when it acts (its close-up). The mod's own moves: Moves (mod) in the Database menu.");
        if (now is not null && at < 0)
        {
            ToolTip.SetTip(box, $"anim \"{now}\": the mod has no such move (the game will refuse the bot)");
        }

        box.SelectionChanged += (_, _) =>
        {
            var i = box.SelectedIndex - 1;
            ModBots.SetAnim(bot, part, i < 0 ? null : i < BotPoses.Moves ? JsonValue.Create(i) : JsonValue.Create(keys[i - BotPoses.Moves]));
            label.FontWeight = i >= 0 ? FontWeight.Bold : FontWeight.Normal;
            changed();
        };
        var row = new Grid { ColumnDefinitions = new ColumnDefinitions("110,*"), Margin = new Thickness(0, 4, 0, 0) };
        row.Children.Add(label);
        Grid.SetColumn(box, 1);
        row.Children.Add(box);
        return row;
    }

    private Control DrivesGrid(JsonObject bot, Action changed)
    {
        var grid = new Grid { ColumnDefinitions = new ColumnDefinitions("*,*,*,*") };
        string Hint(string name, int v) => name switch
        {
            "technique" when v < _skills.Length => _skills[v],
            "leg_type" when v - 100 >= 0 && v - 100 < _legTypes.Length => _legTypes[v - 100],
            _ => "",
        };
        var cols = new (string Title, string? Drive, string[] Fields)[]
        {
            ("Drive A (head)", "a", DriveFields), ("Drive B (right arm)", "b", DriveFields), ("Drive C (left arm)", "c", DriveFields), ("Form legs", null, LegFields),
        };
        for (var c = 0; c < 4; c++)
        {
            var (title, drive, fields) = cols[c];
            var col = new StackPanel { Spacing = 1, Margin = new Thickness(4) };
            col.Children.Add(new TextBlock { Text = title, FontWeight = FontWeight.Bold });
            foreach (var f in fields)
            {
                var name = f;
                var group = drive is null ? "legs" : "drives";
                JsonNode? Read() => drive is null ? bot["medachange"]?["legs"]?[name] : bot["medachange"]?["drives"]?[drive]?[name];
                var (lo, hi) = name switch { "leg_type" => (100, 106), "technique" => (0, ModBots.MaxTechnique), "mf" => (0, 80), _ => (0, 255) };
                var v0 = (int?)Read();
                var label = new TextBlock { Text = name, FontSize = 12, FontWeight = v0 is null ? FontWeight.Normal : FontWeight.Bold };
                var hint = new TextBlock { FontSize = 11, Opacity = 0.65, Text = v0 is { } h0 ? Hint(name, h0) : "" };
                var box = new NumericUpDown { Minimum = lo, Maximum = hi, Value = v0, FormatString = "0", Increment = 1, Watermark = "form's" };
                ToolTip.SetTip(box, name == "mf"
                    ? "mf: the Medaforce this Drive costs, 0-80, in a ruleset whose Medachange is paid by the Drive (mod settings); empty: the form's own cost"
                    : $"{name}; empty: the form's own");
                box.ValueChanged += (_, e) =>
                {
                    var mc = bot["medachange"] as JsonObject ?? (JsonObject)(bot["medachange"] = new JsonObject { ["form"] = 1 });
                    var g = mc[group] as JsonObject ?? (JsonObject)(mc[group] = new JsonObject());
                    var o = drive is null ? g : g[drive] as JsonObject ?? (JsonObject)(g[drive] = new JsonObject());
                    if (e.NewValue is { } v)
                    {
                        o[name] = (int)v;
                    }
                    else
                    {
                        o.Remove(name);
                    }

                    if (drive is not null && o.Count == 0)
                    {
                        g.Remove(drive);
                    }

                    if (g.Count == 0)
                    {
                        mc.Remove(group);
                    }

                    label.FontWeight = e.NewValue is null ? FontWeight.Normal : FontWeight.Bold;
                    hint.Text = e.NewValue is { } nv ? Hint(name, (int)nv) : "";
                    changed();
                };
                var row = new Grid { ColumnDefinitions = new ColumnDefinitions("110,*") };
                row.Children.Add(new StackPanel { VerticalAlignment = VerticalAlignment.Center, Children = { label, hint } });
                Grid.SetColumn(box, 1);
                row.Children.Add(box);
                col.Children.Add(row);
            }

            Grid.SetColumn(col, c);
            grid.Children.Add(col);
        }

        return grid;
    }

    private static Control Labeled(string label, Control c) => new StackPanel
    {
        Orientation = Orientation.Horizontal, Spacing = 8, Children = { new TextBlock { Text = label, VerticalAlignment = VerticalAlignment.Center, Width = 50 }, c },
    };

    private static TextBlock Section(string text) => new() { Text = text, FontWeight = FontWeight.Bold, Margin = new Thickness(0, 10, 0, 2), TextWrapping = TextWrapping.Wrap };

    private void NewBot(int from, JsonObject? copy)
    {
        var bot = copy ?? ModBots.NewFrom(from, _db!, Glossary.JapaneseNames(_settings.TranslationDir, from));
        var stem = new string(ModBots.Name(bot, "en-US", 0).ToLowerInvariant().Select(c => char.IsAsciiLetterOrDigit(c) ? c : '_').ToArray()).Trim('_');
        stem = stem.Length == 0 ? "bot" : stem[..Math.Min(stem.Length, 24)];
        var have = ModBots.Files(_project.Mod!.Root);
        var key = stem;
        for (var i = 2; have.ContainsKey(key) || have.Keys.Any(k => k.Equals(key, StringComparison.OrdinalIgnoreCase)); i++)
        {
            key = $"{stem}_{i}";
        }

        ModBots.Save(Path.Combine(BotsDir, key + ".json"), bot);
        _status($"bots/{key}.json: a new bot of the mod{(from >= 0 ? " from " + _db!.BotNames.Text(from) : "")}.");
        _search.Text = "";
        FillList(key);
    }

    private async Task Delete()
    {
        if (_list.SelectedItem is not ListBoxItem { Tag: string key })
        {
            _status("Only a bot of the mod can be deleted.");
            return;
        }

        var dialog = new Window
        {
            Title = "Delete?", Width = 460, SizeToContent = SizeToContent.Height, WindowStartupLocation = WindowStartupLocation.CenterOwner, CanResize = false,
        };
        var yes = new Button { Content = "Delete" };
        yes.Click += (_, _) => dialog.Close(true);
        var no = new Button { Content = "Cancel" };
        no.Click += (_, _) => dialog.Close(false);
        dialog.Content = new StackPanel
        {
            Margin = new Thickness(16), Spacing = 12,
            Children =
            {
                new TextBlock { Text = $"Delete bots/{key}.json? Saves that have its parts lose them.", TextWrapping = TextWrapping.Wrap },
                new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8, HorizontalAlignment = HorizontalAlignment.Right, Children = { yes, no } },
            },
        };
        if (await dialog.ShowDialog<bool>(this))
        {
            File.Delete(Path.Combine(BotsDir, key + ".json"));
            _status($"bots/{key}.json deleted.");
            _detail.Content = null;
            FillList();
        }
    }

    private async Task ModCheck()
    {
        if (!File.Exists(_settings.NativeExe))
        {
            _check.Text = $"Meda2 ReCore not found ({_settings.NativeExe})";
            return;
        }

        var psi = new ProcessStartInfo(_settings.NativeExe)
        {
            WorkingDirectory = Path.GetDirectoryName(_settings.NativeExe)!, UseShellExecute = false, CreateNoWindow = true,
            RedirectStandardOutput = true, RedirectStandardError = true, ArgumentList = { "--mod-check", _project.Mod!.Root },
        };
        _check.Text = "Checking…";
        using var p = Process.Start(psi)!;
        var output = p.StandardOutput.ReadToEndAsync();
        _ = p.StandardError.ReadToEndAsync();
        await p.WaitForExitAsync();
        var lines = (await output).Split('\n').Select(l => l.Trim()).Where(l => l.StartsWith("ok", StringComparison.Ordinal) || l.StartsWith("error", StringComparison.Ordinal)).ToList();
        _check.Text = "Meda2 ReCore: " + (lines.FirstOrDefault() ?? "no answer");
        _check.Foreground = lines.FirstOrDefault()?.StartsWith("ok", StringComparison.Ordinal) == true ? Brushes.LightGreen : Brushes.Orange;
    }
}
