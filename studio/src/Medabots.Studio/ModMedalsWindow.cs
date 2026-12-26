using System.Diagnostics;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Layout;
using Avalonia.Media;
using Avalonia.Platform.Storage;
using Medabots.Data.Database;
using Medabots.Data.Formats;
using Medabots.Data.Maps;
using Medabots.Data.Mods;
using Medabots.Data.Project;

namespace Medabots.Studio;

/// <summary>
/// A mod's Medals (medals/NNN.json): the game's 30 on the left (green: the mod changes it), on the right its name by
/// language, Attribute, Aim, compatibility, the levels where its sprite changes form, how each skill grows and its
/// 3 Medaforces, the game's value beside each. Each change writes the file at once (only what differs from the game).
/// Its pictures: the 5 forms (64x64) and the icon (16x16), the mod's or the game's, each exported to start from and
/// imported to medals/NNN_F.png / NNN_icon.png (checked as Meda2 ReCore does). "+ New medal" adds the mod's own
/// Medals from 030 on: names, a game Medal to start from (or none: its own data and pictures), its stages (stage 1 and
/// each next one at a level, with its picture) and the icon.
/// </summary>
public sealed class ModMedalsWindow : Window
{
    private readonly StudioSettings _settings;
    private readonly Action<string> _status;
    private readonly string _root = "";
    private readonly List<GameMedal> _game = [];
    private readonly string[] _attributes = [], _skillTypes = [], _medaforces = [];
    private readonly byte[] _rom = [];
    private readonly ListBox _list = new();
    private readonly ContentControl _detail = new();
    private readonly TextBlock _check = new() { TextWrapping = TextWrapping.Wrap };
    private bool _filling;

    public ModMedalsWindow() : this(null!, new StudioSettings(), _ => { })
    {
    }

    public ModMedalsWindow(StudioProject project, StudioSettings settings, Action<string> status)
    {
        _settings = settings;
        _status = status;
        Title = "Medals (mod) — " + (project?.Name ?? "");
        Width = 1000;
        Height = 760;
        WindowStartupLocation = WindowStartupLocation.CenterOwner;
        if (project?.Mod is { } mod && project.BaseRomFile is { } romFile && File.Exists(romFile))
        {
            _root = mod.Root;
            var rom = _rom = File.ReadAllBytes(romFile);
            _game = ModMedals.ReadGame(rom);
            _attributes = ModMedals.AttributeNames(rom);
            _medaforces = ModMedals.MedaforceNames(rom);
            _skillTypes = MedabotDatabase.GameLists(rom).SkillTypes;
        }

        _list.SelectionChanged += (_, _) =>
        {
            if (!_filling && _list.SelectedItem is ListBoxItem { Tag: int id })
            {
                if (id < ModMedals.Count)
                {
                    Show(id);
                }
                else
                {
                    ShowNew(id);
                }
            }
        };
        var check = new Button { Content = "Check with Meda2 ReCore", HorizontalAlignment = HorizontalAlignment.Stretch };
        check.Click += async (_, _) => await ModCheck();
        var add = new Button { Content = "+ New medal", HorizontalAlignment = HorizontalAlignment.Stretch, Margin = new Thickness(0, 0, 0, 6) };
        add.Click += (_, _) => NewMedal();
        var left = new DockPanel { Width = 300, Margin = new Thickness(8) };
        DockPanel.SetDock(add, Dock.Top);
        left.Children.Add(add);
        DockPanel.SetDock(check, Dock.Bottom);
        DockPanel.SetDock(_check, Dock.Bottom);
        left.Children.Add(check);
        left.Children.Add(_check);
        left.Children.Add(_list);
        var dock = new DockPanel();
        DockPanel.SetDock(left, Dock.Left);
        dock.Children.Add(left);
        dock.Children.Add(new ScrollViewer { Content = _detail, Padding = new Thickness(10) });
        Content = dock;
        if (_game.Count == 0)
        {
            _detail.Content = new TextBlock { Text = "The Medals come from the base ROM (Rokusho US): open a mod with it.", TextWrapping = TextWrapping.Wrap };
        }

        Fill();
    }

    /// <summary>Opens Medal id (from Problems).</summary>
    public void Select(int id)
    {
        Fill(id);
        if (id >= 0 && id < _game.Count)
        {
            Show(id);
        }
        else if (_game.Count > 0 && File.Exists(ModMedals.FileOf(_root, id)))
        {
            ShowNew(id);
        }
    }

    /// <summary>A new Medal at the first free id from 030: named NEWnnn, no "like", stage 1 only.</summary>
    private void NewMedal()
    {
        if (_game.Count == 0)
        {
            return;
        }

        var id = ModMedals.NextNewId(_root);
        if (id < 0)
        {
            _status($"the mod has all {ModMedals.MaxId} Medals");
            return;
        }

        var names = new Dictionary<string, string> { ["en-US"] = $"NEW{id:D3}" };
        ModMedals.SaveNew(_root, id, null, ModMedals.Blank(id), names, _game);
        _status($"medals/{id:D3}.json: new Medal NEW{id:D3}");
        Fill(id);
        ShowNew(id);
    }

    private void Fill(int? select = null)
    {
        _filling = true;
        var mine = ModMedals.Ids(_root).Concat(ModMedalPictures.Ids(_root)).ToHashSet();
        var items = _game.Select(g =>
        {
            var name = mine.Contains(g.Id) ? ModMedals.Effective(g, ModMedals.Load(_root, g.Id)).Name : g.Name;
            var item = new ListBoxItem { Tag = g.Id, Content = $"{g.Id:D3}  {name}" + (mine.Contains(g.Id) && name != g.Name ? $"  ({g.Name})" : "") };
            if (mine.Contains(g.Id))
            {
                item.Foreground = Brushes.LightGreen;
            }

            return item;
        }).ToList();
        foreach (var n in ModMedals.NewIds(_root))
        {
            string name;
            try
            {
                name = ModMedals.LoadNew(_root, n, _game).Medal.Name;
            }
            catch (System.Text.Json.JsonException)
            {
                name = "(not JSON)";
            }

            items.Add(new ListBoxItem { Tag = n, Content = $"{n:D3}  {name}  [new]", Foreground = Brushes.LightGreen });
        }

        _list.ItemsSource = items;
        _filling = false;
        if (select is { } id && items.FirstOrDefault(i => Equals(i.Tag, id)) is { } item)
        {
            _filling = true;
            _list.SelectedItem = item;
            _filling = false;
        }
    }

    private readonly List<string> _addedLangs = []; // added with "+", before a name is written in them

    private Dictionary<string, string> Names(System.Text.Json.Nodes.JsonNode? names) =>
        ModLangs.OfMod(_root).Union(ModLangs.Of(names), StringComparer.OrdinalIgnoreCase).Union(_addedLangs, StringComparer.OrdinalIgnoreCase)
            .ToDictionary(l => l, l => (string?)names?[l] ?? "");

    private void Show(int id)
    {
        var game = _game[id];
        var file = ModMedals.Load(_root, id);
        var medal = ModMedals.Effective(game, file);
        var names = Names(file["names"]);
        var panel = new StackPanel { Spacing = 6, MaxWidth = 640, HorizontalAlignment = HorizontalAlignment.Left };
        var error = new TextBlock { TextWrapping = TextWrapping.Wrap, Foreground = Brushes.OrangeRed };

        void Save(string what)
        {
            ModMedals.Save(_root, game, medal, names);
            error.Text = Problem(id);
            _status($"medals/{id:D3}.json: {what}");
            Fill(id);
        }

        panel.Children.Add(new TextBlock { Text = $"Medal {id:D3}: {game.Name}", FontSize = 18, FontWeight = FontWeight.SemiBold });
        panel.Children.Add(new TextBlock
        {
            Text = "Changes play in the mod's rulesets; the others keep the game's. Fields like the game's are left out of the file.",
            TextWrapping = TextWrapping.Wrap, Opacity = 0.75,
        });

        panel.Children.Add(Header("Pictures"));
        panel.Children.Add(Pictures(id, medal));

        panel.Children.Add(Header("Name"));
        panel.Children.Add(LangPicker.Button(names.Keys, code =>
        {
            _addedLangs.Add(code);
            Fill(id);
        }));
        foreach (var lang in names.Keys.ToList())
        {
            var l = lang;
            var count = new TextBlock { Opacity = 0.7, VerticalAlignment = VerticalAlignment.Center, Width = 70 };
            var box = new TextBox { Text = names[l], MaxLength = ModMedals.NameMax, Width = 200, PlaceholderText = l == "en-US" ? game.Name : "(en-US)" };
            void Count() => count.Text = $"{ModLangs.Room(box.Text ?? "")} of {ModMedals.NameMax}"; // Japanese takes 2 more
            Count();
            box.LostFocus += (_, _) =>
            {
                if ((box.Text ?? "") != names[l])
                {
                    names[l] = box.Text ?? "";
                    Save($"name ({l}) {names[l]}");
                }
            };
            box.TextChanged += (_, _) => Count();
            panel.Children.Add(Row(l, box, count));
        }

        panel.Children.Add(new TextBlock
        {
            Text = "A name is the one a new Medal of it gets (the player can rename it) and its kind on the screens. Without en-US the game's name stays.",
            TextWrapping = TextWrapping.Wrap, Opacity = 0.7,
        });

        panel.Children.Add(Header("Medal"));
        panel.Children.Add(Row("Attribute", Combo(_attributes, medal.Attribute, v => { medal = medal with { Attribute = v }; Save($"Attribute {_attributes[v]}"); }), Game(_attributes[game.Attribute])));
        panel.Children.Add(Row("Aim", Combo(_skillTypes, medal.Aim, v => { medal = medal with { Aim = v }; Save($"Aim {_skillTypes[v]}"); }), Game(_skillTypes[game.Aim])));
        panel.Children.Add(Row("Compatibility", Number(0, ModMedals.CompatMax, medal.Compatibility, v => { medal = medal with { Compatibility = v }; Save($"compatibility {v}"); }), Game(game.Compatibility.ToString())));

        panel.Children.Add(Header("Medaforce (opens at levels 10, 30, 60)"));
        for (var k = 0; k < 3; k++)
        {
            var i = k;
            var names52 = _medaforces.Select((n, x) => $"{x:D2}  {n}").ToArray();
            panel.Children.Add(Row($"Level {(i == 0 ? 10 : i == 1 ? 30 : 60)}", Combo(names52, medal.Medaforce[i], v =>
            {
                var mf = (int[])medal.Medaforce.Clone();
                mf[i] = v;
                medal = medal with { Medaforce = mf };
                Save($"Medaforce {i + 1}: {_medaforces[v]}");
            }), Game(_medaforces[game.Medaforce[i]])));
        }

        panel.Children.Add(Header("Skills: growth every 10 levels"));
        panel.Children.Add(new TextBlock
        {
            Text = "A new Medal starts each skill at this step × (level / 10 + 1), up to 100.", TextWrapping = TextWrapping.Wrap, Opacity = 0.7,
        });
        for (var k = 0; k < 8; k++)
        {
            var i = k;
            panel.Children.Add(Row(i < _skillTypes.Length ? _skillTypes[i] : $"Skill {i}", Number(0, 100, medal.Skills[i], v =>
            {
                var s = (int[])medal.Skills.Clone();
                s[i] = v;
                medal = medal with { Skills = s };
                Save($"skill {i} step {v}");
            }), Game(game.Skills[i].ToString())));
        }

        panel.Children.Add(Header("Forms: the level where the sprite takes each next form (0: none)"));
        for (var k = 0; k < 4; k++)
        {
            var i = k;
            panel.Children.Add(Row($"Form {i + 1}", Number(0, 100, medal.Forms[i], v =>
            {
                var f = (int[])medal.Forms.Clone();
                f[i] = v;
                medal = medal with { Forms = f };
                Save($"form {i + 1} at level {v}");
            }), Game(game.Forms[i] == 0 ? "none" : game.Forms[i].ToString())));
        }

        panel.Children.Add(Evolution(id, () => Show(id)));

        var revert = new Button { Content = "Back to the game's Medal", Margin = new Thickness(0, 10, 0, 0), IsEnabled = File.Exists(ModMedals.FileOf(_root, id)) };
        revert.Click += (_, _) =>
        {
            File.Delete(ModMedals.FileOf(_root, id));
            _status($"medals/{id:D3}.json removed: the game's {game.Name}");
            Fill(id);
            Show(id);
        };
        panel.Children.Add(revert);
        error.Text = Problem(id);
        panel.Children.Add(error);
        _detail.Content = panel;
    }

    /// <summary>A new Medal (030 on): its names, the game Medal it starts from, its stages and icon, and its data.</summary>
    private void ShowNew(int id)
    {
        int? like;
        GameMedal medal;
        Dictionary<string, string> names;
        try
        {
            (like, medal) = ModMedals.LoadNew(_root, id, _game);
            var file = ModMedals.Load(_root, id);
            names = Names(file["names"]);
        }
        catch (System.Text.Json.JsonException e)
        {
            _detail.Content = new TextBlock { Text = $"medals/{id:D3}.json is not JSON: {e.Message}", TextWrapping = TextWrapping.Wrap, Foreground = Brushes.OrangeRed };
            return;
        }

        var panel = new StackPanel { Spacing = 6, MaxWidth = 700, HorizontalAlignment = HorizontalAlignment.Left };
        var error = new TextBlock { TextWrapping = TextWrapping.Wrap, Foreground = Brushes.OrangeRed };
        GameMedal? Base() => like is { } k ? _game[k] : null;
        Control Was(Func<GameMedal, string> of) =>
            Base() is { } b ? new TextBlock { Text = $"{b.Name}: {of(b)}", Opacity = 0.6, VerticalAlignment = VerticalAlignment.Center } : new TextBlock();

        void Problems()
        {
            var problems = new List<string>();
            var file = ModMedals.Load(_root, id);
            if ((ModMedals.CheckNew(file, id) ?? ModMedals.CheckTargets(file, ModMedals.NewIds(_root).ToHashSet())) is { } e)
            {
                problems.Add(e);
            }

            if (ModMedalPictures.MissingNew(_root, _rom, id, like, medal.Forms) is { } m)
            {
                problems.Add(m);
            }

            var levels = medal.Forms.TakeWhile(f => f > 0).ToArray();
            if (levels.Zip(levels.Skip(1)).Any(p => p.Second <= p.First))
            {
                problems.Add("each next stage should be at a higher level than the one before");
            }

            error.Text = string.Join("\n", problems);
        }

        void Save(string what, bool redraw = false)
        {
            ModMedals.SaveNew(_root, id, like, medal, names, _game);
            _status($"medals/{id:D3}.json: {what}");
            Fill(id);
            if (redraw)
            {
                ShowNew(id);
            }
            else
            {
                Problems();
            }
        }

        panel.Children.Add(new TextBlock { Text = $"New Medal {id:D3}: {medal.Name}", FontSize = 18, FontWeight = FontWeight.SemiBold });
        panel.Children.Add(new TextBlock
        {
            Text = "A Medal of the mod's own. Start it from a game Medal to take its data and pictures (the file keeps only what differs), " +
                   "or from none: then it needs its stage 1 picture and its icon.",
            TextWrapping = TextWrapping.Wrap, Opacity = 0.75,
        });

        panel.Children.Add(Header("Name"));
        panel.Children.Add(LangPicker.Button(names.Keys, code =>
        {
            _addedLangs.Add(code);
            Fill(id);
        }));
        foreach (var lang in names.Keys.ToList())
        {
            var l = lang;
            var count = new TextBlock { Opacity = 0.7, VerticalAlignment = VerticalAlignment.Center, Width = 70 };
            var box = new TextBox { Text = names[l], MaxLength = ModMedals.NameMax, Width = 200, PlaceholderText = l == "en-US" ? "(needed)" : "(en-US)" };
            void Count() => count.Text = $"{ModLangs.Room(box.Text ?? "")} of {ModMedals.NameMax}"; // Japanese takes 2 more
            Count();
            box.LostFocus += (_, _) =>
            {
                if ((box.Text ?? "") != names[l])
                {
                    names[l] = box.Text ?? "";
                    Save($"name ({l}) {names[l]}");
                }
            };
            box.TextChanged += (_, _) => Count();
            panel.Children.Add(Row(l, box, count));
        }

        panel.Children.Add(Header("Start from"));
        var starts = new[] { "(none)" }.Concat(_game.Select(g => $"{g.Id:D3}  {g.Name}")).ToArray();
        panel.Children.Add(Row("Game Medal", Combo(starts, like is { } lk ? lk + 1 : 0, v =>
        {
            like = v == 0 ? null : v - 1;
            if (like is { } k)
            {
                medal = _game[k] with { Id = id, Name = medal.Name };
            }

            Save(like is { } k2 ? $"starts from {_game[k2].Name}" : "starts from none", true);
        }), new TextBlock()));
        panel.Children.Add(new TextBlock
        {
            Text = "Picking one copies its data; its pictures fill what this Medal leaves out.", Opacity = 0.6, TextWrapping = TextWrapping.Wrap,
        });

        // the stages: stage 1 is form 0; stage k (2-5) is form k-1, reached at its level
        var stages = 1 + medal.Forms.TakeWhile(f => f > 0).Count();
        panel.Children.Add(Header("Stages"));
        panel.Children.Add(Row("Stages", Number(1, ModMedalPictures.Forms, stages, v =>
        {
            var f = new int[4];
            for (var i = 0; i < v - 1; i++)
            {
                f[i] = i < stages - 1 ? medal.Forms[i] : Math.Min(100, (i == 0 ? 0 : f[i - 1]) + 10);
            }

            medal = medal with { Forms = f };
            Save($"{v} stage(s)", true);
        }), new TextBlock { Text = "1: it never changes form.", Opacity = 0.6, VerticalAlignment = VerticalAlignment.Center }));

        var row = new WrapPanel();
        row.Children.Add(Picture(id, -1, "Icon (16x16)", true, like, () => ShowNew(id), levelRow: true));
        for (var s = 1; s <= stages; s++)
        {
            var form = s - 1;
            Control? level = null;
            if (s > 1)
            {
                var i = form - 1;
                level = Number(1, 100, medal.Forms[i], v =>
                {
                    var f = (int[])medal.Forms.Clone();
                    f[i] = v;
                    medal = medal with { Forms = f };
                    Save($"stage {i + 2} at level {v}");
                });
            }

            row.Children.Add(Picture(id, form, s == 1 ? "Stage 1" : $"Stage {s}: from level", true, like, () => ShowNew(id), level, true));
        }

        panel.Children.Add(row);
        panel.Children.Add(new TextBlock
        {
            Text = "A stage: 64x64, up to 15 colours + transparent, its own colours. The icon: 16x16, the same (in the game icons' colours " +
                   "it is drawn as theirs; export a game Medal's to start from). Green: the mod's picture; the others are the starting Medal's.",
            TextWrapping = TextWrapping.Wrap, Opacity = 0.7,
        });

        panel.Children.Add(Header("Medal"));
        panel.Children.Add(Row("Attribute", Combo(_attributes, medal.Attribute, v => { medal = medal with { Attribute = v }; Save($"Attribute {_attributes[v]}"); }), Was(b => _attributes[b.Attribute])));
        panel.Children.Add(Row("Aim", Combo(_skillTypes, medal.Aim, v => { medal = medal with { Aim = v }; Save($"Aim {_skillTypes[v]}"); }), Was(b => _skillTypes[b.Aim])));
        panel.Children.Add(Row("Compatibility", Number(0, ModMedals.CompatMax, medal.Compatibility, v => { medal = medal with { Compatibility = v }; Save($"compatibility {v}"); }), Was(b => b.Compatibility.ToString())));

        panel.Children.Add(Header("Medaforce (opens at levels 10, 30, 60)"));
        var names52 = _medaforces.Select((n, x) => $"{x:D2}  {n}").ToArray();
        for (var k = 0; k < 3; k++)
        {
            var i = k;
            panel.Children.Add(Row($"Level {(i == 0 ? 10 : i == 1 ? 30 : 60)}", Combo(names52, medal.Medaforce[i], v =>
            {
                var mf = (int[])medal.Medaforce.Clone();
                mf[i] = v;
                medal = medal with { Medaforce = mf };
                Save($"Medaforce {i + 1}: {_medaforces[v]}");
            }), Was(b => _medaforces[b.Medaforce[i]])));
        }

        panel.Children.Add(Header("Skills: growth every 10 levels"));
        for (var k = 0; k < 8; k++)
        {
            var i = k;
            panel.Children.Add(Row(i < _skillTypes.Length ? _skillTypes[i] : $"Skill {i}", Number(0, 100, medal.Skills[i], v =>
            {
                var s = (int[])medal.Skills.Clone();
                s[i] = v;
                medal = medal with { Skills = s };
                Save($"skill {i} step {v}");
            }), Was(b => b.Skills[i].ToString())));
        }

        panel.Children.Add(Evolution(id, () => ShowNew(id)));

        var remove = new Button { Content = "Remove this Medal", Margin = new Thickness(0, 10, 0, 0) };
        remove.Click += (_, _) =>
        {
            if (remove.Tag is null)
            {
                remove.Tag = true;
                remove.Content = $"Click again: deletes medals/{id:D3}.json and its pictures";
                return;
            }

            ModMedals.DeleteNew(_root, id);
            _status($"medals/{id:D3}: removed with its pictures");
            Fill();
            _detail.Content = null;
        };
        panel.Children.Add(remove);
        panel.Children.Add(error);
        Problems();
        _detail.Content = panel;
    }

    /// <summary>The 5 forms and the icon: the mod's file or the game's picture, with Export / Import / Remove.</summary>
    private Control Pictures(int id, GameMedal medal)
    {
        var box = new StackPanel { Spacing = 6 };
        var row = new WrapPanel();
        var problem = new TextBlock { TextWrapping = TextWrapping.Wrap, Foreground = Brushes.OrangeRed };
        for (var f = -1; f < ModMedalPictures.Forms; f++)
        {
            var label = f < 0 ? "Icon" : f == 0 ? "Form 0 (found)" : medal.Forms[f - 1] > 0 ? $"Form {f} (level {medal.Forms[f - 1]})" : $"Form {f} (not reached)";
            row.Children.Add(Picture(id, f, label, f <= 0 || medal.Forms[f - 1] > 0, id, () => Show(id)));
        }

        box.Children.Add(row);
        box.Children.Add(new TextBlock
        {
            Text = "A form: 64x64, up to 15 colours + transparent, its own colours. The icon: 16x16, the same (in the game icons' colours " +
                   "it is drawn as theirs; export one to start from). Green: the mod's picture.",
            TextWrapping = TextWrapping.Wrap, Opacity = 0.7,
        });
        if (ModMedalPictures.MissingForm(_root, _rom, id, medal.Forms) is { } missing)
        {
            problem.Text = missing;
        }

        box.Children.Add(problem);
        return box;
    }

    /// <summary>One picture of Medal id: the mod's file, else game Medal baseId's (null: none), with Export / Import / Remove.</summary>
    private StackPanel Picture(int id, int form, string label, bool reached, int? baseId, Action refresh, Control? level = null, bool levelRow = false)
    {
        var icon = form < 0;
        var file = icon ? ModMedalPictures.IconFile(_root, id) : ModMedalPictures.FormFile(_root, id, form);
        var mine = File.Exists(file);
        IndexedImage? game = baseId is not { } b ? null : icon ? ModMedalPictures.GameIcon(_rom, b) : ModMedalPictures.GameForm(_rom, b, form);
        var cell = new StackPanel { Spacing = 4, Margin = new Thickness(0, 0, 14, 10), Width = CellWidth };
        var title = new TextBlock { Text = label, FontSize = 12, Height = 16 };
        if (mine)
        {
            title.Foreground = Brushes.LightGreen;
        }

        cell.Children.Add(title);
        if (levelRow)
        {
            var slot = new Border { Height = 32, Width = CellWidth };
            if (level is not null)
            {
                level.Width = CellWidth;
                level.HorizontalAlignment = HorizontalAlignment.Stretch;
                slot.Child = level;
            }
            else
            {
                slot.Child = new TextBlock { Text = form == 0 ? "when found" : "", FontSize = 12, Opacity = 0.6, VerticalAlignment = VerticalAlignment.Center };
            }

            cell.Children.Add(slot);
        }

        var image = new Image { Width = 128, Height = 128, Stretch = Stretch.Uniform, HorizontalAlignment = HorizontalAlignment.Center, VerticalAlignment = VerticalAlignment.Center };
        RenderOptions.SetBitmapInterpolationMode(image, Avalonia.Media.Imaging.BitmapInterpolationMode.None);
        var frame = mine ? Frame(file) : game is { } g ? Frame(g) : null;
        var back = new Border { Width = CellWidth, Height = CellWidth, Background = new SolidColorBrush(Color.FromRgb(48, 48, 56)), HorizontalAlignment = HorizontalAlignment.Left, Opacity = reached ? 1 : 0.5 };
        back.Child = frame is { } fr ? image : new TextBlock { Text = "none", HorizontalAlignment = HorizontalAlignment.Center, VerticalAlignment = VerticalAlignment.Center, Opacity = 0.6 };
        if (frame is { } fm)
        {
            image.Source = MainWindow.ToBitmapAlpha(fm);
        }

        cell.Children.Add(back);
        var buttons = new Avalonia.Controls.Primitives.UniformGrid { Columns = 3, Width = CellWidth, HorizontalAlignment = HorizontalAlignment.Left };
        Button Small(string text, bool enabled) => new()
        {
            Content = text, FontSize = 11, Padding = new Thickness(0, 2), Margin = new Thickness(1, 0), IsEnabled = enabled,
            HorizontalAlignment = HorizontalAlignment.Stretch, HorizontalContentAlignment = HorizontalAlignment.Center,
        };
        var export = Small("Export", mine || game is not null);
        export.Click += async (_, _) =>
        {
            var name = Path.GetFileName(file);
            var to = await StorageProvider.SaveFilePickerAsync(new FilePickerSaveOptions { Title = "Export " + name, SuggestedFileName = name, DefaultExtension = "png" });
            if (to?.TryGetLocalPath() is { } path)
            {
                if (mine)
                {
                    File.Copy(file, path, true);
                }
                else
                {
                    File.WriteAllBytes(path, IndexedPng.Write(game!));
                }

                _status($"exported {name} to {path}");
            }
        };
        var import = Small("Import…", true);
        import.Click += async (_, _) =>
        {
            var from = await StorageProvider.OpenFilePickerAsync(new FilePickerOpenOptions
            {
                Title = $"{label} of Medal {id:D3}", AllowMultiple = false, FileTypeFilter = [new FilePickerFileType("PNG") { Patterns = ["*.png"] }],
            });
            if (from.Count == 0 || from[0].TryGetLocalPath() is not { } path)
            {
                return;
            }

            var bytes = File.ReadAllBytes(path);
            string? error;
            try
            {
                error = ModMedalPictures.Check(bytes, icon, _rom);
            }
            catch (InvalidDataException e)
            {
                error = e.Message;
            }

            if (error is not null)
            {
                _status($"{Path.GetFileName(path)}: {error}");
                return;
            }

            Directory.CreateDirectory(ModMedals.Dir(_root));
            File.WriteAllBytes(file, bytes);
            _status($"medals/{Path.GetFileName(file)}: imported" + (icon && ModMedalPictures.OwnColours(bytes, _rom) ? " (its own colours)" : ""));
            Fill(id);
            refresh();
        };
        var remove = Small("Remove", mine);
        remove.Click += (_, _) =>
        {
            File.Delete(file);
            _status($"medals/{Path.GetFileName(file)} removed: the game's picture");
            Fill(id);
            refresh();
        };
        buttons.Children.Add(export);
        buttons.Children.Add(import);
        buttons.Children.Add(remove);
        cell.Children.Add(buttons);
        return cell;
    }

    private const int CellWidth = 150;

    /// <summary>An indexed picture, index 0 transparent.</summary>
    private static MapRenderer.Frame Frame(IndexedImage im)
    {
        var bgra = new byte[im.Width * im.Height * 4];
        for (var i = 0; i < im.Pixels.Length; i++)
        {
            var p = im.Pixels[i];
            if (p == 0 || p >= im.Palette.Length)
            {
                continue;
            }

            var c = im.Palette[p];
            (bgra[i * 4], bgra[i * 4 + 1], bgra[i * 4 + 2], bgra[i * 4 + 3]) = (c.B, c.G, c.R, 255);
        }

        return new MapRenderer.Frame(im.Width, im.Height, bgra);
    }

    /// <summary>A mod's PNG as Meda2 ReCore reads it (indexed: index 0 transparent), or null when it cannot be read.</summary>
    private static MapRenderer.Frame? Frame(string file)
    {
        try
        {
            var bytes = File.ReadAllBytes(file);
            try
            {
                return Frame(IndexedPng.Read(bytes));
            }
            catch (InvalidDataException)
            {
                var im = RgbaPng.Read(bytes);
                var bgra = new byte[im.Width * im.Height * 4];
                for (var i = 0; i < im.Pixels.Length; i++)
                {
                    var p = im.Pixels[i];
                    if (p >> 24 >= 128)
                    {
                        (bgra[i * 4], bgra[i * 4 + 1], bgra[i * 4 + 2], bgra[i * 4 + 3]) = ((byte)p, (byte)(p >> 8), (byte)(p >> 16), 255);
                    }
                }

                return new MapRenderer.Frame(im.Width, im.Height, bgra);
            }
        }
        catch (Exception)
        {
            return null;
        }
    }

    // a game Medal's file: what Meda2 ReCore refuses in it ("" when fine or when there is none)
    private string Problem(int id)
    {
        if (!File.Exists(ModMedals.FileOf(_root, id)))
        {
            return "";
        }

        var file = ModMedals.Load(_root, id);
        return ModMedals.Check(file, id: id) ?? ModMedals.CheckTargets(file, ModMedals.NewIds(_root).ToHashSet()) ?? "";
    }

    /// <summary>
    /// "Evolves into": the Medal's "evolve" rules, one row each (the Medal it becomes, the level, a skill type and its
    /// level or any), up to 4; each change writes the file's "evolve" and nothing else.
    /// </summary>
    private Control Evolution(int id, Action redraw)
    {
        var box = new StackPanel { Spacing = 6 };
        box.Children.Add(Header("Evolves into"));
        box.Children.Add(new TextBlock
        {
            Text = "On a level-up after a won Robattle the Medal becomes another: the first rule that holds wins, and a rule to a Medal the " +
                   "player already owns is skipped (one of each kind). Level, skills and the given name stay; the rest is the new Medal's.",
            TextWrapping = TextWrapping.Wrap, Opacity = 0.7,
        });
        var rules = ModMedals.Evolve(ModMedals.Load(_root, id));
        var targets = _game.Select(g => (g.Id, g.Name)).Concat(ModMedals.NewIds(_root).Select(n =>
        {
            try
            {
                return (n, ModMedals.LoadNew(_root, n, _game).Medal.Name);
            }
            catch (System.Text.Json.JsonException)
            {
                return (n, "(not JSON)");
            }
        })).Where(t => t.Item1 != id).ToList();
        var targetNames = targets.Select(t => $"{t.Item1:D3}  {t.Item2}").ToArray();
        var skillNames = new[] { "any skill" }.Concat(_skillTypes.Select(s => s + " ≥")).ToArray();

        void Write(string what)
        {
            ModMedals.SaveEvolve(_root, id, rules);
            _status($"medals/{id:D3}.json: {what}");
            Fill(id);
            redraw();
        }

        for (var k = 0; k < rules.Count; k++)
        {
            var i = k;
            var r = rules[i];
            var line = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 6 };
            line.Children.Add(new TextBlock { Text = $"{i + 1}.", Width = 20, VerticalAlignment = VerticalAlignment.Center });
            var to = Combo(targetNames, Math.Max(0, targets.FindIndex(t => t.Item1 == r.To)), v =>
            {
                rules[i] = rules[i] with { To = targets[v].Item1 };
                Write($"evolve {i + 1} into {targets[v].Item2}");
            });
            to.Width = 210;
            line.Children.Add(to);
            line.Children.Add(new TextBlock { Text = "Lv.", VerticalAlignment = VerticalAlignment.Center });
            var level = Number(1, 100, Math.Clamp(r.Level, 1, 100), v =>
            {
                rules[i] = rules[i] with { Level = v };
                Write($"evolve {i + 1} at level {v}");
            });
            level.Width = 64;
            level.ShowButtonSpinner = false;
            line.Children.Add(level);
            var skill = Combo(skillNames, r.Skill + 1, v =>
            {
                rules[i] = rules[i] with { Skill = v - 1, Min = v == 0 ? -1 : Math.Max(0, rules[i].Min) };
                Write(v == 0 ? $"evolve {i + 1}: any skill" : $"evolve {i + 1}: {_skillTypes[v - 1]}");
            });
            skill.Width = 150;
            line.Children.Add(skill);
            var min = Number(0, 100, Math.Clamp(r.Min, 0, 100), v =>
            {
                rules[i] = rules[i] with { Min = v };
                Write($"evolve {i + 1}: skill level {v}");
            });
            min.Width = 64;
            min.ShowButtonSpinner = false;
            min.IsEnabled = r.Skill >= 0;
            line.Children.Add(min);
            var drop = new Button { Content = "✕" };
            ToolTip.SetTip(drop, "Remove this rule");
            drop.Click += (_, _) =>
            {
                rules.RemoveAt(i);
                Write($"evolve {i + 1} removed");
            };
            line.Children.Add(drop);
            box.Children.Add(line);
        }

        var add = new Button { Content = "Add a rule", IsEnabled = rules.Count < 4 && targets.Count > 0 };
        add.Click += (_, _) =>
        {
            rules.Add(new EvolveRule(targets[0].Item1, 30));
            Write($"evolve {rules.Count} added");
        };
        box.Children.Add(add);
        return box;
    }

    private static TextBlock Header(string text) =>
        new() { Text = text, FontWeight = FontWeight.SemiBold, Margin = new Thickness(0, 10, 0, 0) };

    private static TextBlock Game(string text) => new() { Text = "game: " + text, Opacity = 0.6, VerticalAlignment = VerticalAlignment.Center };

    private static Grid Row(string label, Control field, Control after)
    {
        var g = new Grid { ColumnDefinitions = new ColumnDefinitions("130,240,*"), ColumnSpacing = 8 };
        var l = new TextBlock { Text = label, VerticalAlignment = VerticalAlignment.Center };
        Grid.SetColumn(field, 1);
        Grid.SetColumn(after, 2);
        g.Children.Add(l);
        g.Children.Add(field);
        g.Children.Add(after);
        return g;
    }

    private static ComboBox Combo(string[] items, int value, Action<int> set)
    {
        var box = new ComboBox { ItemsSource = items, SelectedIndex = value, HorizontalAlignment = HorizontalAlignment.Stretch, MaxDropDownHeight = 420 };
        box.SelectionChanged += (_, _) =>
        {
            if (box.SelectedIndex is var v and >= 0 && v != value)
            {
                value = v;
                set(v);
            }
        };
        return box;
    }

    private static NumericUpDown Number(int min, int max, int value, Action<int> set)
    {
        var box = new NumericUpDown { Minimum = min, Maximum = max, Value = value, FormatString = "0", Increment = 1, HorizontalAlignment = HorizontalAlignment.Stretch };
        box.ValueChanged += (_, e) =>
        {
            if (e.NewValue is { } v && (int)v != value)
            {
                value = (int)v;
                set(value);
            }
        };
        return box;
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
            RedirectStandardOutput = true, RedirectStandardError = true, ArgumentList = { "--mod-check", _root },
        };
        _check.Text = "Checking…";
        using var p = Process.Start(psi)!;
        var output = p.StandardOutput.ReadToEndAsync();
        _ = p.StandardError.ReadToEndAsync();
        await p.WaitForExitAsync();
        var lines = (await output).Split('\n').Select(l => l.Trim()).Where(l => l.StartsWith("ok", StringComparison.Ordinal) || l.StartsWith("error", StringComparison.Ordinal) || l.StartsWith("medals", StringComparison.Ordinal)).ToList();
        _check.Text = "Meda2 ReCore: " + (lines.Count > 0 ? string.Join("; ", lines) : "no answer");
        _check.Foreground = lines.FirstOrDefault()?.StartsWith("ok", StringComparison.Ordinal) == true ? Brushes.LightGreen : Brushes.Orange;
    }
}
