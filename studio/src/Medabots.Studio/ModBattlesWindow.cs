using System.Diagnostics;
using System.Text.Json.Nodes;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Layout;
using Avalonia.Media;
using Medabots.Data.Database;
using Medabots.Data.Graphics;
using Medabots.Data.Mods;
using Medabots.Data.Project;
using Medabots.Data.Text;

namespace Medabots.Studio;

/// <summary>
/// A mod's Robattles (battles/NNN.json), like RPG Maker's troops: the game's battles on the left (green: the mod
/// changes it), on the right who fights (the script that starts it and the map that runs that script), the game's
/// opponents and, for the mod, its own: bot (the game's or the mod's), Medal, level, parts of other bots, the
/// message. Each change writes the file at once; "Check with Meda2 ReCore" runs --mod-check.
/// </summary>
public sealed class ModBattlesWindow : Window
{
    private readonly StudioProject _project;
    private readonly StudioSettings _settings;
    private readonly Action<string> _status;
    private readonly Action<int> _goToArea;
    private readonly string _root = "";
    private readonly bool _romProject; // a ROM project: data/battles/NNN.json, written into the ROM by Build
    private readonly List<GameBattle> _game = [];
    private readonly MedabotDatabase? _db;
    private readonly BotRenderer? _renderer;
    private readonly string[] _medals = [];
    private readonly List<GameMedal> _gameMedals = [];
    private readonly List<BattleLine> _lines = [];
    private readonly Medabots.Data.Graphics.Portraits? _portraits;
    private readonly List<string> _modBots = [];
    private readonly ListBox _list = new();
    private readonly TextBox _search = new() { PlaceholderText = "Search a bot or a number…" };
    private readonly ContentControl _detail = new();
    private readonly TextBlock _check = new() { TextWrapping = TextWrapping.Wrap };
    private Dictionary<int, List<int>>? _scripts;
    private ProjectSearch? _places;
    private bool _filling;
    private bool _reading;

    public ModBattlesWindow() : this(null!, new StudioSettings(), _ => { }, _ => { })
    {
    }

    public ModBattlesWindow(StudioProject project, StudioSettings settings, Action<string> status, Action<int> goToArea)
    {
        _project = project;
        _settings = settings;
        _status = status;
        _goToArea = goToArea;
        _romProject = project is { IsMod: false };
        Title = (_romProject ? "Robattles (ROM project) — " : "Robattles (mod) — ") + (project?.Name ?? "");
        Width = 1240;
        Height = 820;
        WindowStartupLocation = WindowStartupLocation.CenterOwner;
        if ((project?.Mod is not null || _romProject) && project!.BaseRomFile is { } romFile && File.Exists(romFile))
        {
            _root = _romProject ? ModBattles.RomDataRoot(project.Root) : project.Mod!.Root;
            var rom = File.ReadAllBytes(romFile);
            _game = ModBattles.ReadGame(rom);
            if (_game.Count == ModBattles.GameBattles && !_romProject)
            {
                _game.AddRange(Enumerable.Range(ModBattles.GameBattles, 10).Select(ModBattles.Blank)); // 246-255 shown free; past 255 the mod's files (+ New battle)
            }

            _db = _romProject ? project.Database.Bots : MedabotDatabase.Extract(rom); // the project's names and new bots
            _renderer = new BotRenderer(rom);
            _lines = ModBattles.ReadLines(rom);
            _portraits = new Medabots.Data.Graphics.Portraits(rom);
            var medals = ModBattles.MedalNames(rom);
            _medals = Enumerable.Range(0, medals.Count).Select(medals.Text).ToArray();
            _gameMedals = ModMedals.ReadGame(rom);
            _modBots = [.. ModBots.Files(_root).Keys];
        }

        _search.TextChanged += (_, _) => Fill();
        _list.SelectionChanged += (_, _) =>
        {
            if (!_filling && _list.SelectedItem is ListBoxItem { Tag: int id })
            {
                Show(id);
            }
        };
        var check = new Button { Content = "Check with Meda2 ReCore", HorizontalAlignment = HorizontalAlignment.Stretch };
        check.Click += async (_, _) => await ModCheck();
        var add = new Button { Content = "+ New battle", HorizontalAlignment = HorizontalAlignment.Stretch };
        ToolTip.SetTip(add, "A battle of the mod's own, the first free number from 246 (up to 65535): start it with s:battle(N) or Start_Battle N");
        add.Click += (_, _) => NewBattle();
        var left = new DockPanel { Width = 380, Margin = new Thickness(8) };
        DockPanel.SetDock(_search, Dock.Top);
        DockPanel.SetDock(check, Dock.Bottom);
        DockPanel.SetDock(add, Dock.Bottom);
        DockPanel.SetDock(_check, Dock.Bottom);
        left.Children.Add(_search);
        if (!_romProject)
        {
            left.Children.Add(check);
            left.Children.Add(add);
        }
        left.Children.Add(_check);
        left.Children.Add(_list);
        var dock = new DockPanel();
        DockPanel.SetDock(left, Dock.Left);
        dock.Children.Add(left);
        dock.Children.Add(new ScrollViewer { Content = _detail, Padding = new Thickness(10) });
        Content = dock;
        Fill();
    }

    /// <summary>Opens battle id (from Problems or Find everywhere).</summary>
    public void Select(int id)
    {
        _search.Text = "";
        if (_list.ItemsSource is List<ListBoxItem> items && items.FirstOrDefault(i => Equals(i.Tag, id)) is { } item)
        {
            _list.SelectedItem = item;
            _list.ScrollIntoView(item);
        }
    }

    private string BotName(int id) => _db is not null && id >= 0 && id < _db.Count ? _db.BotNames.Text(id) : $"bot {id}";

    private string Who(GameBattle g, JsonObject? battle) => string.Join(" / ", ModBattles.Effective(g, battle).Select(o =>
        o.ModKey is { } k ? $"[{k}]" : o.Parts.All(p => p == o.Parts[0]) ? BotName(o.Parts[0]) : BotName(o.Parts[0]) + "+"));

    /// <summary>The game's battle id, or the empty record a new one starts from.</summary>
    private GameBattle Game(int id) => id < _game.Count ? _game[id] : ModBattles.Blank(id);

    private void NewBattle()
    {
        if (_game.Count == 0 || ModBattles.NextFree(_root) is not (>= 0 and var id))
        {
            return;
        }

        var b = new JsonObject { ["message"] = 4 };
        ModBattles.Opponents(b, ModBattles.Blank(id));
        ModBattles.Save(_root, id, b);
        _status($"battles/{id:D3}.json: a new battle, one opponent (pick its bot); start it with s:battle({id}) or Start_Battle {id}.");
        _search.Text = "";
        Fill();
        _list.SelectedItem = (_list.ItemsSource as IEnumerable<ListBoxItem>)?.FirstOrDefault(i => Equals(i.Tag, id));
    }

    private void Fill()
    {
        _filling = true;
        var keep = (_list.SelectedItem as ListBoxItem)?.Tag;
        var q = _search.Text?.Trim() ?? "";
        var mine = ModBattles.Ids(_root).ToHashSet();
        var items = new List<ListBoxItem>();
        foreach (var g in _game.Concat(mine.Where(i => i > ModBattles.GameBattles + 9).Order().Select(ModBattles.Blank)))
        {
            JsonObject? battle = null;
            if (mine.Contains(g.Id))
            {
                try
                {
                    battle = ModBattles.Load(_root, g.Id);
                }
                catch (System.Text.Json.JsonException)
                {
                }
            }

            var text = ModBattles.IsNew(g.Id) && battle is null ? $"{g.Id:D3}  (free: a new battle of the mod)" : $"{g.Id:D3}  {Who(g, battle)}";
            if (q.Length > 0 && !text.Contains(q, StringComparison.OrdinalIgnoreCase))
            {
                continue;
            }

            var item = new ListBoxItem { Content = text, Tag = g.Id };
            if (mine.Contains(g.Id))
            {
                item.Foreground = Brushes.LightGreen; // left unset otherwise: a null Foreground draws no text
            }

            items.Add(item);
        }

        _list.ItemsSource = items;
        _list.SelectedItem = items.FirstOrDefault(i => Equals(i.Tag, keep));
        _filling = false;
        if (_game.Count == 0)
        {
            _detail.Content = new TextBlock { Text = "The battles come from your Rokusho (USA) ROM: set it in File → Your original ROM.", TextWrapping = TextWrapping.Wrap };
        }
    }

    // ---- one battle ----

    private void Show(int id)
    {
        var g = Game(id);
        var panel = new StackPanel { Spacing = 8 };
        panel.Children.Add(new TextBlock { Text = $"Robattle {id:D3}", FontSize = 20, FontWeight = FontWeight.SemiBold });
        var isNew = ModBattles.IsNew(id);
        if (!isNew)
        {
            panel.Children.Add(WhoFights(id));
        }

        panel.Children.Add(new TextBlock
        {
            Text = isNew
                ? $"The game has battles 000-{ModBattles.GameBattles - 1}; from {ModBattles.GameBattles} up to {ModBattles.MaxId} they are the mod's. Its file gives it whole: each opponent needs a bot; "
                  + $"what it leaves out is line 4, Medal 0, level 0, the game's AI. Start it with s:battle({id}) in a scene, or the battle command of a script."
                  : $"The game's: message {g.Message}, {g.Count} opponent(s), parts {(g.FixedParts ? "fixed" : "re-rolled each battle")}"
                   + (g.Rubberobo != 0 ? ", hands over a Rubberobo Medal" : ""),
            Opacity = 0.8, TextWrapping = TextWrapping.Wrap,
        });
        var file = ModBattles.FileOf(_root, id);
        var changes = new CheckBox
        {
            Content = _romProject ? $"The project changes this battle (data/battles/{id:D3}.json; Build writes it into the ROM)"
                : isNew ? $"The mod adds this battle (battles/{id:D3}.json)" : $"The mod changes this battle (battles/{id:D3}.json)",
            IsChecked = File.Exists(file),
        };
        var body = new StackPanel { Spacing = 8 };
        changes.IsCheckedChanged += (_, _) =>
        {
            if (changes.IsChecked == true)
            {
                var b = new JsonObject();
                if (isNew)
                {
                    b["message"] = 4; // the line most of the game's battles use (Meda2 ReCore's default too)
                }

                ModBattles.Opponents(b, g);
                ModBattles.Save(_root, id, b);
                _status(isNew ? $"battles/{id:D3}.json made: a new battle, one opponent (pick its bot)." : $"battles/{id:D3}.json made from the game's battle {id}.");
            }
            else
            {
                ModBattles.Remove(_root, id);
                _status(isNew ? $"battles/{id:D3}.json deleted: the mod has no battle {id}." : $"battles/{id:D3}.json deleted: the game's battle {id} plays.");
            }

            Fill();
            Show(id);
        };
        panel.Children.Add(changes);
        var fight = new Button { Content = "Fight it now (Meda2 ReCore)" };
        fight.Click += async (_, _) => await FightNow(id);
        fight.IsEnabled = !isNew || File.Exists(file); // a new battle without its file would play battle 0
        if (!_romProject)
        {
            panel.Children.Add(new StackPanel
            {
                Orientation = Orientation.Horizontal, Spacing = 8,
                Children = { fight, new TextBlock { Text = "a new game of the mod's first ruleset, with its start team, goes straight into this battle", Opacity = 0.7, VerticalAlignment = VerticalAlignment.Center } },
            });
        }
        if (File.Exists(file))
        {
            try
            {
                body.Children.Add(Editor(g, ModBattles.Load(_root, id)));
            }
            catch (System.Text.Json.JsonException e)
            {
                body.Children.Add(new TextBlock { Text = $"battles/{id:D3}.json: {e.Message}", Foreground = Brushes.OrangeRed });
            }
        }
        else if (!isNew)
        {
            body.Children.Add(Opponents(g, null, null));
        }

        panel.Children.Add(body);
        _detail.Content = panel;
    }

    /// <summary>The scripts that start the battle, and the maps whose NPCs or triggers run them.</summary>
    private Control WhoFights(int id)
    {
        var box = new StackPanel { Spacing = 2 };
        if (_project is null)
        {
            return box;
        }

        if (_scripts is null || _places is null)
        {
            // every script's text once (seconds on a big game): off the window's thread, then this battle again
            box.Children.Add(new TextBlock { Text = "Looking for the scripts that start it…", Opacity = 0.7 });
            if (!_reading)
            {
                _reading = true;
                var story = _project.Story;
                var places = new ProjectSearch(_project);
                _ = Task.Run(() =>
                {
                    var all = ModBattles.AllScripts(story.ScriptSource, story.Scripts.Scripts.Count);
                    _ = places.Places;
                    Avalonia.Threading.Dispatcher.UIThread.Post(() =>
                    {
                        (_scripts, _places) = (all, places);
                        if (_list.SelectedItem is ListBoxItem { Tag: int shown })
                        {
                            Show(shown);
                        }
                    });
                });
            }

            return box;
        }

        var scripts = _scripts.GetValueOrDefault(id) ?? [];
        if (scripts.Count == 0)
        {
            box.Children.Add(new TextBlock { Text = "No script of the game starts it (an area's random group, or unused).", Opacity = 0.7 });
            return box;
        }

        foreach (var s in scripts.Take(8))
        {
            var row = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 6 };
            var open = new Button { Content = $"Script {s}", Padding = new Thickness(6, 1) };
            open.Click += (_, _) => new ScriptEditorWindow(_project, s, "", () => _status($"Script {s} changed.")).Show(this);
            row.Children.Add(open);
            foreach (var (area, x, y) in (_places.Places.GetValueOrDefault(s) ?? []).Take(4))
            {
                var go = new Button { Content = $"map {area:D3} ({x}, {y})", Padding = new Thickness(6, 1) };
                go.Click += (_, _) =>
                {
                    _goToArea(area);
                    _status($"Map {area:D3}: the NPC or trigger at ({x}, {y}) runs script {s}, which starts Robattle {id}.");
                };
                row.Children.Add(go);
            }

            box.Children.Add(row);
        }

        return box;
    }

    private Control Editor(GameBattle g, JsonObject battle)
    {
        var panel = new StackPanel { Spacing = 8 };
        var row = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8 };
        row.Children.Add(new TextBlock { Text = "Message", VerticalAlignment = VerticalAlignment.Center });
        var current = battle["message"] is JsonValue mv && mv.TryGetValue<int>(out var m) ? m : g.Message;
        var msg = new ComboBox { Width = 560, MaxDropDownHeight = 520, ItemsSource = _lines, ItemTemplate = new Avalonia.Controls.Templates.FuncDataTemplate<BattleLine>((l, _) => l is null ? null : LineItem(l)) };
        msg.SelectedIndex = current < _lines.Count ? current : -1;
        msg.SelectionChanged += (_, _) =>
        {
            if (msg.SelectedIndex < 0)
            {
                return;
            }

            if (msg.SelectedIndex == g.Message && !ModBattles.IsNew(g.Id))
            {
                battle.Remove("message");
            }
            else
            {
                battle["message"] = msg.SelectedIndex;
            }

            Write(g.Id, battle);
        };
        row.Children.Add(msg);
        row.Children.Add(new TextBlock { Text = ModBattles.IsNew(g.Id) ? "(the opponent's line before the battle)" : $"(the game's: {g.Message})", Opacity = 0.7, VerticalAlignment = VerticalAlignment.Center });
        panel.Children.Add(row);
        var rubber = new CheckBox { Content = "Hands over a Rubberobo Medal", IsChecked = battle["rubberobo"] is JsonValue rv ? rv.TryGetValue<bool>(out var rb) ? rb : rv.TryGetValue<int>(out var ri) && ri != 0 : g.Rubberobo != 0 };
        rubber.IsCheckedChanged += (_, _) =>
        {
            if ((rubber.IsChecked == true) == (g.Rubberobo != 0))
            {
                battle.Remove("rubberobo");
            }
            else
            {
                battle["rubberobo"] = rubber.IsChecked == true;
            }

            Write(g.Id, battle);
        };
        panel.Children.Add(rubber);
        if (!_romProject) // the opponent's own lines are a Meda2 ReCore mod's
        panel.Children.Add(new Expander { Header = "Speaker: the opponent's own portrait, name and lines", Content = Speaker(g, battle), IsExpanded = battle["speaker"] is JsonObject, HorizontalAlignment = HorizontalAlignment.Stretch });
        panel.Children.Add(Opponents(g, battle, ModBattles.Opponents(battle, g)));
        return panel;
    }

    /// <summary>The opponents: the game's (read only) when opps is null, else the mod's, editable.</summary>
    private Control Opponents(GameBattle g, JsonObject? battle, JsonArray? opps)
    {
        var panel = new StackPanel { Spacing = 10 };
        var eff = ModBattles.Effective(g, battle);
        for (var i = 0; i < eff.Count; i++)
        {
            panel.Children.Add(Opponent(g, battle, opps, i, eff[i]));
        }

        if (opps is not null && opps.Count < 3)
        {
            var add = new Button { Content = "+ Opponent" };
            add.Click += (_, _) =>
            {
                opps.Add(opps[^1]!.DeepClone());
                Write(g.Id, battle!);
                Show(g.Id);
            };
            panel.Children.Add(add);
        }

        return panel;
    }

    private Control Opponent(GameBattle g, JsonObject? battle, JsonArray? opps, int i, (int[] Parts, string? ModKey, int Medal, int Level) o)
    {
        var row = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 12 };
        var art = BotImage(o.Parts, o.ModKey);
        if (art is not null)
        {
            row.Children.Add(art);
        }

        var fields = new StackPanel { Spacing = 4 };
        fields.Children.Add(new TextBlock { Text = $"Opponent {i + 1}", FontWeight = FontWeight.SemiBold });
        if (opps is null || opps[i] is not JsonObject op)
        {
            fields.Children.Add(new TextBlock { Text = o.Parts.All(p => p == o.Parts[0]) ? BotName(o.Parts[0]) : string.Join(", ", o.Parts.Select(BotName)) });
            fields.Children.Add(new TextBlock { Text = $"Medal {Medal(o.Medal)}, level {o.Level}", Opacity = 0.85 });
            fields.Children.Add(Rotation(g, battle, null, i));
            row.Children.Add(fields);
            return row;
        }

        var bots = Enumerable.Range(0, _db?.Count ?? 0).Select(b => $"{b:D3}  {BotName(b)}").Concat(_modBots.Select(k => $"mod  {k}")).ToList();
        var bot = new ComboBox { ItemsSource = bots, MinWidth = 260, MaxDropDownHeight = 420 };
        bot.SelectedIndex = o.ModKey is { } key ? (_db?.Count ?? 0) + _modBots.IndexOf(key) : o.Parts.All(p => p == o.Parts[0]) ? o.Parts[0] : -1;
        bot.SelectionChanged += (_, _) =>
        {
            var n = bot.SelectedIndex;
            if (n < 0)
            {
                return;
            }

            foreach (var k in ModBattles.PartKeys)
            {
                op.Remove(k);
            }

            op["bot"] = n < (_db?.Count ?? 0) ? n : _modBots[n - (_db?.Count ?? 0)];
            Write(g.Id, battle!);
            Show(g.Id);
        };
        fields.Children.Add(Labelled("Bot", bot));
        // the game's 30, then the mod's new Medals (030 on)
        var medalIds = Enumerable.Range(0, _medals.Length).Concat(_romProject ? [] : ModMedals.NewIds(_root)).ToList();
        var medal = new ComboBox { ItemsSource = medalIds.Select(k => $"{k:D3}  {Medal(k, false)}" + (k >= _medals.Length ? "  [new]" : "")).ToList(),
            SelectedIndex = medalIds.IndexOf(o.Medal), MinWidth = 200, MaxDropDownHeight = 420 };
        medal.SelectionChanged += (_, _) =>
        {
            if (medal.SelectedIndex >= 0)
            {
                op["medal"] = medalIds[medal.SelectedIndex];
                Write(g.Id, battle!);
            }
        };
        fields.Children.Add(Labelled("Medal", medal));
        var level = new NumericUpDown { Minimum = 1, Maximum = 99, FormatString = "0", Width = 130, Value = Math.Clamp(o.Level, 1, 99) };
        level.ValueChanged += (_, _) =>
        {
            op["level"] = (int)(level.Value ?? 1);
            Write(g.Id, battle!);
        };
        fields.Children.Add(Labelled("Level", level));
        if (o.ModKey is null)
        {
            var parts = new Expander { Header = "Parts of other bots" };
            var grid = new StackPanel { Spacing = 4 };
            for (var k = 0; k < 4; k++)
            {
                var kind = k;
                var part = new ComboBox { ItemsSource = bots.Take(Math.Min(256, _db?.Count ?? 0)).ToList(), SelectedIndex = o.Parts[k], MinWidth = 260, MaxDropDownHeight = 420 };
                part.SelectionChanged += (_, _) =>
                {
                    if (part.SelectedIndex < 0)
                    {
                        return;
                    }

                    var whole = op["bot"] is JsonValue bv && bv.TryGetValue<int>(out var w) ? w : -1;
                    if (part.SelectedIndex == whole)
                    {
                        op.Remove(ModBattles.PartKeys[kind]);
                    }
                    else
                    {
                        op[ModBattles.PartKeys[kind]] = part.SelectedIndex;
                    }

                    Write(g.Id, battle!);
                    Show(g.Id);
                };
                grid.Children.Add(Labelled(MedabotDatabase.KindNames[k], part));
            }

            parts.Content = grid;
            fields.Children.Add(parts);
        }

        fields.Children.Add(Rotation(g, battle, op, i));
        var remove = new Button { Content = "Remove this opponent", IsEnabled = opps.Count > 1 };
        remove.Click += (_, _) =>
        {
            opps.RemoveAt(i);
            Write(g.Id, battle!);
            Show(g.Id);
        };
        fields.Children.Add(remove);
        row.Children.Add(fields);
        return row;
    }

    /// <summary>
    /// The opponent's AI rotation: the 8 actions it takes in turn and where it goes on after the 8th. Read only for the
    /// game's opponent (op null); for the mod's, "Its own rotation" writes rotation/rotation_loop, off puts the game's back.
    /// </summary>
    private Control Rotation(GameBattle g, JsonObject? battle, JsonObject? op, int i)
    {
        var (actions, loop, mine) = ModBattles.RotationOf(g, battle, i);
        var box = new StackPanel { Spacing = 3 };
        var summary = string.Join(" ", actions.Select(a => Short[a]));
        var expander = new Expander { Header = $"AI rotation{(mine ? " (the mod's)" : "")}: {summary}, again from action {loop + 1}", Content = box };
        if (op is null)
        {
            for (var k = 0; k < 8; k++)
            {
                box.Children.Add(new TextBlock { Text = $"{k + 1}. {ModBattles.ActionNames[actions[k]]}", Opacity = k < loop ? 0.6 : 1 });
            }

            box.Children.Add(new TextBlock { Text = $"After the 8th it goes on from action {loop + 1}. An action it can't take falls to the game's AI.", Opacity = 0.7, TextWrapping = TextWrapping.Wrap });
            return expander;
        }

        var own = new CheckBox { Content = "Its own rotation (off: the game's)", IsChecked = mine };
        own.IsCheckedChanged += (_, _) =>
        {
            ModBattles.SetRotation(op, own.IsChecked == true ? actions : null, loop);
            Write(g.Id, battle!);
            Show(g.Id);
        };
        box.Children.Add(own);
        var combos = new ComboBox[8];
        var from = new NumericUpDown { Minimum = 1, Maximum = 8, FormatString = "0", Width = 130, Value = loop + 1, IsEnabled = mine };
        void Store()
        {
            var now = combos.Select(c => Math.Max(0, c.SelectedIndex)).ToArray();
            var again = (int)(from.Value ?? 1) - 1;
            ModBattles.SetRotation(op, now, again);
            expander.Header = $"AI rotation (the mod's): {string.Join(" ", now.Select(a => Short[a]))}, again from action {again + 1}";
            Write(g.Id, battle!);
        }

        for (var k = 0; k < 8; k++)
        {
            combos[k] = new ComboBox { ItemsSource = ModBattles.ActionNames, SelectedIndex = actions[k], MinWidth = 260, IsEnabled = mine };
            combos[k].SelectionChanged += (_, _) => Store();
            box.Children.Add(Labelled($"Action {k + 1}", combos[k]));
        }

        from.ValueChanged += (_, _) => Store();
        box.Children.Add(Labelled("Again from", from));
        box.Children.Add(new TextBlock { Text = "After the 8th action it goes on from this one. An action it can't take (a broken part, Medaforce not charged) falls to the game's AI; a confused bot always uses the AI.", Opacity = 0.7, TextWrapping = TextWrapping.Wrap, MaxWidth = 420 });
        expander.IsExpanded = mine;
        return expander;
    }

    private static readonly string[] Short = ["Any", "Head", "R.Arm", "L.Arm", "Charge", "MF1", "MF2", "MF3"];

    /// <summary>A Medal's name: the game's 30, else the mod's new one (its en-US name).</summary>
    private string Medal(int m, bool number = true)
    {
        string name;
        if (m >= 0 && m < _medals.Length)
        {
            name = _medals[m];
        }
        else
        {
            try
            {
                name = File.Exists(ModMedals.FileOf(_root, m)) && _gameMedals.Count > 0 ? ModMedals.LoadNew(_root, m, _gameMedals).Medal.Name : "?";
            }
            catch (System.Text.Json.JsonException)
            {
                name = "?";
            }
        }

        return number ? $"{m} {name}" : name;
    }

    private static Control Labelled(string label, Control c)
    {
        var row = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8 };
        row.Children.Add(new TextBlock { Text = label, Width = 90, VerticalAlignment = VerticalAlignment.Center });
        row.Children.Add(c);
        return row;
    }

    private Image? BotImage(int[] parts, string? modKey)
    {
        if (_renderer is null || _db is null)
        {
            return null;
        }

        Medabots.Data.Gba.GbaColor[]? palette = null;
        if (modKey is not null && ModBots.Files(_root).TryGetValue(modKey, out var path))
        {
            var bot = ModBots.Load(path);
            var b = Math.Max(0, ModBots.BaseOf(bot, _db));
            parts = [b, b, b, b];
            palette = ModBots.Palette(bot);
        }

        if (parts.Any(p => p < 0 || p >= _db.Count))
        {
            return null;
        }

        var frame = _renderer.Render(parts, null, 96, palette);
        var image = new Image { Source = MainWindow.ToBitmapAlpha(frame), Width = 192, Height = 192, Stretch = Stretch.Fill };
        RenderOptions.SetBitmapInterpolationMode(image, Avalonia.Media.Imaging.BitmapInterpolationMode.None);
        return image;
    }

    // ---- the opponent's own portrait, name and lines ("speaker") ----

    private readonly Dictionary<(int, int), Avalonia.Media.Imaging.Bitmap?> _faces = [];
    private string _lang = "en-US";

    /// <summary>A portrait's face as a picture: the mod's portraits/NNN.png when it has one, else the game's.</summary>
    private Avalonia.Media.Imaging.Bitmap? Face(int portrait, int face)
    {
        if (_faces.TryGetValue((portrait, face), out var cached))
        {
            return cached;
        }

        Avalonia.Media.Imaging.Bitmap? bmp = null;
        var file = Path.Combine(_root, "portraits", Medabots.Data.Graphics.ModArt.FileName(portrait));
        if (File.Exists(file) && Medabots.Data.Graphics.ModArt.Read(file).Frame is { } f)
        {
            var faces = Math.Max(1, f.Width / 64);
            bmp = MainWindow.ToBitmapAlpha(Medabots.Data.Graphics.ModArt.Crop(f, (face < faces ? face : 0) * 64, 0, 64, 64));
        }
        else if (_portraits is { } p && portrait < p.Count && p.FacesOf(portrait).ToList() is { Count: > 0 } have)
        {
            bmp = MainWindow.ToBitmapAlpha(p.Render(portrait, have.Contains(face) ? face : have[0]));
        }

        return _faces[(portrait, face)] = bmp;
    }

    /// <summary>The portraits a battle can use: the game's that have a face, and the mod's portraits/NNN.png.</summary>
    private List<int> PortraitChoices()
    {
        var mod = Medabots.Data.Graphics.ModArt.Files(Path.Combine(_root, "portraits"), 0, Medabots.Data.Graphics.ModArt.MaxPortrait).Keys;
        var game = _portraits is { } p ? Enumerable.Range(0, Math.Min(p.Count, Medabots.Data.Graphics.ModArt.GamePortraits)).Where(i => p.FacesOf(i).Any()) : [];
        return game.Concat(mod).Distinct().Order().ToList();
    }

    private Control Speaker(GameBattle g, JsonObject battle)
    {
        var box = new StackPanel { Spacing = 6 };
        var own = new CheckBox { Content = "Its own portrait, name and lines (else the message's; the lines go in the mod's lang/*/messages.txt)", IsChecked = battle["speaker"] is JsonObject };
        box.Children.Add(own);
        own.IsCheckedChanged += (_, _) =>
        {
            if (own.IsChecked == true)
            {
                var line = g.Message < _lines.Count ? _lines[g.Message] : null;
                battle["speaker"] = new JsonObject { ["portrait"] = line is { Portrait: >= 0 } ? line.Portrait : 1, ["face"] = line?.Face ?? 0 };
            }
            else
            {
                battle.Remove("speaker");
            }

            Write(g.Id, battle);
        };
        if (battle["speaker"] is not JsonObject sp)
        {
            return box;
        }

        int Int(string key, int fallback) => sp[key] is JsonValue v && v.TryGetValue<int>(out var n) ? n : fallback;
        var portrait = Int("portrait", 1);
        var big = new Image { Width = 128, Height = 128 };
        RenderOptions.SetBitmapInterpolationMode(big, Avalonia.Media.Imaging.BitmapInterpolationMode.None);
        var bigAfter = new Image { Width = 64, Height = 64 };
        RenderOptions.SetBitmapInterpolationMode(bigAfter, Avalonia.Media.Imaging.BitmapInterpolationMode.None);
        void Faces()
        {
            big.Source = Face(Int("portrait", 1), Int("face", 0));
            bigAfter.Source = Face(Int("portrait", 1), Int("after_face", Int("face", 0)));
        }

        var choices = PortraitChoices();
        var pick = new ComboBox
        {
            Width = 220, MaxDropDownHeight = 520, ItemsSource = choices,
            ItemTemplate = new Avalonia.Controls.Templates.FuncDataTemplate<int>((n, _) =>
            {
                var image = new Image { Source = Face(n, 0), Width = 32, Height = 32 };
                RenderOptions.SetBitmapInterpolationMode(image, Avalonia.Media.Imaging.BitmapInterpolationMode.None);
                var mine = File.Exists(Path.Combine(_root, "portraits", Medabots.Data.Graphics.ModArt.FileName(n)));
                return new StackPanel
                {
                    Orientation = Orientation.Horizontal, Spacing = 8,
                    Children = { image, new TextBlock { Text = $"{n:D3}" + (mine ? "  (the mod's)" : ""), VerticalAlignment = VerticalAlignment.Center } },
                };
            }),
            SelectedItem = choices.Contains(portrait) ? portrait : null,
        };
        pick.SelectionChanged += (_, _) =>
        {
            if (pick.SelectedItem is int n)
            {
                sp["portrait"] = n;
                Save(g.Id, battle);
                Faces();
            }
        };
        NumericUpDown FaceBox(string key)
        {
            var nb = new NumericUpDown { Minimum = 0, Maximum = 8, FormatString = "0", Width = 110, Value = Int(key, key == "after_face" ? Int("face", 0) : 0) };
            nb.ValueChanged += (_, _) =>
            {
                sp[key] = (int)(nb.Value ?? 0);
                Save(g.Id, battle);
                Faces();
            };
            return nb;
        }

        var grid = new Grid { ColumnDefinitions = new ColumnDefinitions("Auto,Auto"), ColumnSpacing = 12 };
        var left = new StackPanel { Spacing = 6 };
        left.Children.Add(Row("Portrait", pick));
        left.Children.Add(Row("Face before", FaceBox("face")));
        left.Children.Add(Row("Face after", FaceBox("after_face")));
        left.Children.Add(new TextBlock { Text = "001-175 the game's characters (a mod's portraits/NNN.png replaces one); 176-254 the mod's new ones (Sprites and portraits).", Opacity = 0.7, TextWrapping = TextWrapping.Wrap, MaxWidth = 380 });
        grid.Children.Add(left);
        var faces = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8, VerticalAlignment = VerticalAlignment.Top, Children = { big, bigAfter } };
        Grid.SetColumn(faces, 1);
        grid.Children.Add(faces);
        box.Children.Add(grid);
        Faces();

        // the lines, in one language at a time
        var langs = new[] { "en-US", "pt-BR", "es" }.Union(ModMessageFile.Langs(_root)).ToList();
        var lang = new ComboBox { ItemsSource = langs, SelectedItem = langs.Contains(_lang) ? _lang : "en-US", Width = 140 };
        lang.SelectionChanged += (_, _) =>
        {
            _lang = lang.SelectedItem as string ?? "en-US";
            Show(g.Id);
        };
        box.Children.Add(Row("Language", lang));
        var file = ModMessageFile.Load(ModMessageFile.FileOf(_root, _lang));
        foreach (var part in ModBattles.SpeakerParts)
        {
            var key = sp[part] is JsonValue kv && kv.TryGetValue<string>(out var k) ? k : ModBattles.SpeakerKey(g.Id, part);
            var text = new TextBox { Text = file.Get(key) ?? "", Width = 560, MaxLength = part == "name" ? ModBattles.NameMax : 0, Watermark = part == "name" ? "the name on the plate" : "a line: \"|\" a new line, \"||\" a new box" };
            var note = new TextBlock { Opacity = 0.7, VerticalAlignment = VerticalAlignment.Center };
            var pages = new StackPanel { Spacing = 4 };
            void Preview()
            {
                pages.Children.Clear();
                var t = text.Text ?? "";
                if (part == "name")
                {
                    note.Text = $"{t.Length} of {ModBattles.NameMax}" + (t.Contains('|') ? ": one line only" : "");
                    return;
                }

                note.Text = "";
                if (t.Length == 0 || _project.Font is not { } font)
                {
                    return;
                }

                byte[] bytes;
                List<char> missing;
                try
                {
                    bytes = ModMessageFile.ToGame(t, out missing);
                }
                catch (FormatException e)
                {
                    note.Text = e.Message;
                    return;
                }

                var laid = MessageLayout.Layout(bytes, font, (string?)_project.Mod?.Manifest["rulesets"]?[0]?["start"]?["player_name"] ?? "Ikki");
                foreach (var page in laid)
                {
                    var image = new Image
                    {
                        Source = MainWindow.ToBitmapAlpha(MessageLayout.Render(page, font)), Width = MessageLayout.BoxWidth * 2,
                        Height = MessageLayout.LineHeight * MessageLayout.Lines * 2, Stretch = Stretch.Fill, HorizontalAlignment = HorizontalAlignment.Left,
                    };
                    RenderOptions.SetBitmapInterpolationMode(image, Avalonia.Media.Imaging.BitmapInterpolationMode.None);
                    pages.Children.Add(new Border { BorderBrush = page.Overflow ? Brushes.OrangeRed : Brushes.Gray, BorderThickness = new Thickness(page.Overflow ? 2 : 1), Child = image, HorizontalAlignment = HorizontalAlignment.Left });
                }

                var notes = new List<string> { $"{laid.Count} box(es)" };
                if (laid.Any(p => p.Overflow))
                {
                    notes.Add("too long for two lines: the game breaks the box by itself (put a || where you want it)");
                }

                if (missing.Count > 0)
                {
                    notes.Add("not in the ROM's font: " + string.Join(" ", missing.Distinct()));
                }

                note.Text = string.Join("; ", notes);
            }

            text.TextChanged += (_, _) =>
            {
                var t = text.Text ?? "";
                file.Set(key, t);
                file.Save();
                // the key stays in the battle while some language has the line
                var any = langs.Any(l => ModMessageFile.Load(ModMessageFile.FileOf(_root, l)).Get(key) is { Length: > 0 });
                if (any && sp[part] is null)
                {
                    sp[part] = key;
                    Save(g.Id, battle);
                }
                else if (!any && sp[part] is not null)
                {
                    sp.Remove(part);
                    Save(g.Id, battle);
                }

                Preview();
            };
            box.Children.Add(Row(part switch { "name" => "Name", "before" => "Before", _ => "After" }, new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8, Children = { text, note } }));
            if (part != "name")
            {
                box.Children.Add(new Border { Margin = new Thickness(90, 0, 0, 0), Child = pages });
            }

            Preview();
        }

        return box;
    }

    private static Control Row(string label, Control c) => new StackPanel
    {
        Orientation = Orientation.Horizontal, Spacing = 8,
        Children = { new TextBlock { Text = label, Width = 82, VerticalAlignment = VerticalAlignment.Center }, c },
    };

    /// <summary>Writes the battle's file without drawing the window again (typing stays in its box).</summary>
    private void Save(int id, JsonObject battle)
    {
        ModBattles.Save(_root, id, battle);
        if (Problem(id, battle, speaker: true) is { } error)
        {
            _status($"battles/{id:D3}.json: {error}");
        }
    }

    /// <summary>A line for the Message box: the portrait it opens with, its number and text.</summary>
    private Control LineItem(BattleLine line)
    {
        var row = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8 };
        if (_portraits is { } p && line.Portrait >= 0 && line.Portrait < p.Count && p.FacesOf(line.Portrait).ToList() is { Count: > 0 } faces)
        {
            var image = new Image { Source = MainWindow.ToBitmapAlpha(p.Render(line.Portrait, faces.Contains(line.Face) ? line.Face : faces[0])), Width = 32, Height = 32 };
            RenderOptions.SetBitmapInterpolationMode(image, Avalonia.Media.Imaging.BitmapInterpolationMode.None);
            row.Children.Add(image);
        }
        else
        {
            row.Children.Add(new Border { Width = 32, Height = 32 });
        }

        var text = line.Text.Length > 70 ? line.Text[..70] + "…" : line.Text;
        row.Children.Add(new TextBlock
        {
            Text = $"{line.Id:D2}  {text}" + (line.Side != 0 ? "   (the player's portrait)" : ""),
            VerticalAlignment = VerticalAlignment.Center,
        });
        return row;
    }

    private void Write(int id, JsonObject battle)
    {
        ModBattles.Save(_root, id, battle);
        if (Problem(id, battle, speaker: false) is { } error)
        {
            _status($"battles/{id:D3}.json: {error}");
        }

        Fill();
    }

    /// <summary>What Meda2 ReCore (a mod) or the ROM build (a ROM project) would refuse in the file, or null.</summary>
    private string? Problem(int id, JsonObject battle, bool speaker) =>
        _db is null ? null
        : _romProject ? ModBattles.CheckRom(battle, _db, id)
        : ModBattles.Check(battle, _db, _modBots.ToHashSet(), id, ModMedals.NewIds(_root).ToHashSet())
          ?? (speaker ? ModBattles.CheckSpeakerLines(battle, _root) : null);

    /// <summary>
    /// Opens Meda2 ReCore on a new game of the mod's first ruleset (--playtest, at its start) and starts battle id a few
    /// seconds into it (--battle id@+frames), after the game's own check of the mod.
    /// </summary>
    private async Task FightNow(int id)
    {
        if (_project?.Mod is not { } mod || !File.Exists(_settings.NativeExe))
        {
            _status($"Meda2 ReCore not found ({_settings.NativeExe}): set \"native_exe\" in the Studio's settings.json.");
            return;
        }

        if (mod.FirstRuleset is not { } ruleset)
        {
            _status("The mod has no ruleset in manifest.json: the game has no new game to start the battle from.");
            return;
        }

        await ModCheck();
        if (!_check.Text?.StartsWith("Meda2 ReCore: ok", StringComparison.Ordinal) ?? true)
        {
            _status("The game does not take the mod (see the check under the list): the battle would be the game's.");
            return;
        }

        var (area, x, y) = mod.Start(ruleset) ?? (2, 3, 3);
        var psi = new ProcessStartInfo(_settings.NativeExe)
        {
            WorkingDirectory = Path.GetDirectoryName(_settings.NativeExe)!, UseShellExecute = false,
            ArgumentList = { "--mods", Path.GetDirectoryName(Path.GetFullPath(mod.Root))!, "--playtest", $"mod:{mod.Id}:{ruleset}@{area},{x},{y}", "--battle", $"{id}@+{FightAfter}" },
        };
        try
        {
            Process.Start(psi);
            _status($"Robattle {id:D3} in Meda2 ReCore (ruleset {ruleset}); its saves go to the playtest folder.");
        }
        catch (System.ComponentModel.Win32Exception ex)
        {
            _status($"Could not start Meda2 ReCore: {ex.Message}");
        }
    }

    private const int FightAfter = 300; // frames after the playtest's new game starts: the map is up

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
        var lines = (await output).Split('\n').Select(l => l.Trim()).Where(l => l.StartsWith("ok", StringComparison.Ordinal) || l.StartsWith("error", StringComparison.Ordinal) || l.StartsWith("battles", StringComparison.Ordinal)).ToList();
        _check.Text = "Meda2 ReCore: " + (lines.Count > 0 ? string.Join("; ", lines) : "no answer");
        _check.Foreground = lines.FirstOrDefault()?.StartsWith("ok", StringComparison.Ordinal) == true ? Brushes.LightGreen : Brushes.Orange;
    }
}
