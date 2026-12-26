using Avalonia;
using Avalonia.Controls;
using Avalonia.Layout;
using Avalonia.Media;
using Medabots.Data.Database;
using Medabots.Data.Mods;
using Medabots.Data.Project;

namespace Medabots.Studio;

/// <summary>
/// Skills and parts: the game's 60 skills and 7 leg types on the left (how many parts use each), on the right what
/// the game says the skill does and every part with it, the game's and the mod's, side by side and sortable (success,
/// power, charge, armor, ◎, price). What a skill does is the engine's code; the numbers are each part's, edited in
/// the mod's bots (Database → Medabots and parts for the ROM project).
/// </summary>
public sealed class SkillsWindow : Window
{
    private readonly StudioProject? _project;
    private readonly StudioSettings _settings;
    private readonly Action<string> _status;
    private readonly List<SkillInfo> _skills = [];
    private readonly List<PartRow> _parts = [];
    private readonly string[] _types = [];
    private readonly ListBox _list = new();
    private readonly TextBox _search = new() { PlaceholderText = "Search a skill, a bot or a part…" };
    private readonly ContentControl _detail = new();
    private string _sort = "power";
    private bool _down = true;

    public SkillsWindow() : this(null, new StudioSettings(), _ => { })
    {
    }

    public SkillsWindow(StudioProject? project, StudioSettings settings, Action<string> status)
    {
        _project = project;
        _settings = settings;
        _status = status;
        Title = "Skills and parts — " + (project?.Name ?? "");
        Width = 1240;
        Height = 800;
        WindowStartupLocation = WindowStartupLocation.CenterOwner;
        var romFile = project?.BaseRomFile is { } f && File.Exists(f) ? f : project is null ? null : Path.Combine(project.Root, "baserom.gba");
        if (romFile is not null && File.Exists(romFile))
        {
            var rom = File.ReadAllBytes(romFile);
            _skills = PartCatalog.ReadSkills(rom);
            _types = MedabotDatabase.GameLists(rom).SkillTypes;
            _parts = PartCatalog.Parts(MedabotDatabase.Extract(rom), project?.Mod?.Root);
        }

        _search.TextChanged += (_, _) => Fill();
        _list.SelectionChanged += (_, _) =>
        {
            if (_list.SelectedItem is ListBoxItem { Tag: int id })
            {
                Show(id);
            }
        };
        var left = new DockPanel { Width = 330, Margin = new Thickness(8) };
        DockPanel.SetDock(_search, Dock.Top);
        left.Children.Add(_search);
        left.Children.Add(_list);
        var dock = new DockPanel();
        DockPanel.SetDock(left, Dock.Left);
        dock.Children.Add(left);
        dock.Children.Add(new ScrollViewer { Content = _detail, Padding = new Thickness(10) });
        Content = dock;
        Fill();
        if (_skills.Count == 0)
        {
            _detail.Content = new TextBlock { Text = "The skills come from your Rokusho (USA) ROM: set it in File → Your original ROM.", TextWrapping = TextWrapping.Wrap };
        }
    }

    private void Fill()
    {
        var q = _search.Text?.Trim() ?? "";
        var keep = (_list.SelectedItem as ListBoxItem)?.Tag;
        var items = new List<ListBoxItem>();
        foreach (var s in _skills)
        {
            var with = PartCatalog.WithSkill(_parts, s.Id).ToList();
            var text = $"{s.Id:D3}  {s.Name}  ({with.Count})";
            if (q.Length > 0 && !text.Contains(q, StringComparison.OrdinalIgnoreCase)
                && !with.Any(p => p.BotName.Contains(q, StringComparison.OrdinalIgnoreCase) || p.PartName.Contains(q, StringComparison.OrdinalIgnoreCase)))
            {
                continue;
            }

            var item = new ListBoxItem { Content = text, Tag = s.Id };
            if (with.Any(p => p.ModKey is not null))
            {
                item.Foreground = Brushes.LightGreen; // a part of the mod has it
            }

            items.Add(item);
        }

        _list.ItemsSource = items;
        _list.SelectedItem = items.FirstOrDefault(i => Equals(i.Tag, keep)) ?? items.FirstOrDefault();
    }

    private static readonly string[] Kinds = ["Head", "Right arm", "Left arm", "Legs"];

    private void Show(int id)
    {
        var s = _skills.First(x => x.Id == id);
        var legs = id >= PartCatalog.FirstLeg;
        var panel = new StackPanel { Spacing = 8 };
        panel.Children.Add(new TextBlock { Text = s.Name, FontSize = 20, FontWeight = FontWeight.SemiBold });
        panel.Children.Add(new TextBlock { Text = legs ? $"Leg type {id - PartCatalog.FirstLeg} (skill id {id})" : $"Skill {id} (head and arms)", Opacity = 0.7 });
        panel.Children.Add(new Border
        {
            Background = new SolidColorBrush(Color.FromArgb(40, 255, 255, 255)), Padding = new Thickness(10, 6), CornerRadius = new CornerRadius(4),
            Child = new TextBlock { Text = s.Help.Length > 0 ? s.Help : "(the game has no help for it)", TextWrapping = TextWrapping.Wrap },
        });
        panel.Children.Add(new TextBlock
        {
            Text = "What the skill does is the engine's code (its action script and the AI's handlers): a part picks it by its skill id. " +
                   (legs ? "A leg type's numbers are propulsion (turn order), evasion, defense, proximity, remoteness." : "Success and power are the part's; charge is an arm's wait (a head's: its uses)."),
            Opacity = 0.7, TextWrapping = TextWrapping.Wrap,
        });
        var rows = PartCatalog.WithSkill(_parts, id).ToList();
        panel.Children.Add(new TextBlock { Text = $"{rows.Count} parts (green: the mod's). Click a column to sort.", FontWeight = FontWeight.SemiBold, Margin = new Thickness(0, 6, 0, 0) });
        panel.Children.Add(Table(rows, legs, id));
        _detail.Content = panel;
    }

    private Control Table(List<PartRow> rows, bool legs, int id)
    {
        (string Key, string Head, Func<PartRow, IComparable> Value, Func<PartRow, string> Text, int Width)[] cols = legs
            ?
            [
                ("bot", "Bot", p => p.BotName, p => p.ModKey is null ? $"{p.Bot:D3}  {p.BotName}" : $"[{p.ModKey}]  {p.BotName}", 200),
                ("part", "Part", p => p.PartName, p => p.PartName, 160),
                ("armor", "Armor", p => p.Armor, p => p.Armor.ToString(), 70),
                ("propulsion", "Propulsion", p => p.Record[5], p => p.Record[5].ToString(), 90),
                ("evasion", "Evasion", p => p.Record[6], p => p.Record[6].ToString(), 80),
                ("defense", "Defense", p => p.Record[7], p => p.Record[7].ToString(), 80),
                ("proximity", "Proximity", p => p.Record[8], p => p.Record[8].ToString(), 85),
                ("remoteness", "Remote", p => p.Record[9], p => p.Record[9].ToString(), 75),
                ("price", "Price", p => p.Price, p => ModShops.Money(p.Price), 85),
            ]
            :
            [
                ("bot", "Bot", p => p.BotName, p => p.ModKey is null ? $"{p.Bot:D3}  {p.BotName}" : $"[{p.ModKey}]  {p.BotName}", 190),
                ("part", "Part", p => p.Kind, p => Kinds[p.Kind] + ": " + p.PartName, 220),
                ("type", "Type", p => p.Type, p => p.Type < _types.Length ? _types[p.Type] : p.Type.ToString(), 80),
                ("armor", "Armor", p => p.Armor, p => p.Armor.ToString(), 60),
                ("success", "Success", p => p.Success, p => p.Success.ToString(), 68),
                ("power", "Power", p => p.Power, p => p.Power.ToString(), 70),
                ("charge", "Charge", p => p.Charge, p => (p.Kind == 0 ? "uses " : "") + p.Charge, 72),
                ("chain", "◎", p => p.Chain ? 1 : 0, p => p.Chain ? "◎" : "", 34),
                ("price", "Price", p => p.Price, p => ModShops.Money(p.Price), 76),
            ];
        if (!cols.Any(c => c.Key == _sort))
        {
            _sort = legs ? "propulsion" : "power";
        }

        var col = cols.First(c => c.Key == _sort);
        var sorted = (_down ? rows.OrderByDescending(col.Value) : rows.OrderBy(col.Value)).ThenBy(p => p.Bot).ToList();
        var grid = new Grid { ColumnDefinitions = new ColumnDefinitions(string.Join(",", cols.Select(c => c.Width.ToString()))) };
        for (var r = 0; r <= sorted.Count; r++)
        {
            grid.RowDefinitions.Add(new RowDefinition(GridLength.Auto));
        }

        for (var c = 0; c < cols.Length; c++)
        {
            var key = cols[c].Key;
            var head = new Button
            {
                Content = cols[c].Head + (key == _sort ? (_down ? " ▼" : " ▲") : ""), HorizontalAlignment = HorizontalAlignment.Stretch,
                Padding = new Thickness(6, 2), Margin = new Thickness(0, 0, 2, 4),
            };
            head.Click += (_, _) =>
            {
                _down = key == _sort ? !_down : key is not ("bot" or "part");
                _sort = key;
                Show(id);
            };
            Grid.SetColumn(head, c);
            grid.Children.Add(head);
        }

        for (var r = 0; r < sorted.Count; r++)
        {
            var p = sorted[r];
            for (var c = 0; c < cols.Length; c++)
            {
                var cell = new TextBlock { Text = cols[c].Text(p), Margin = new Thickness(6, 2), TextTrimming = TextTrimming.CharacterEllipsis };
                if (p.ModKey is not null)
                {
                    cell.Foreground = Brushes.LightGreen;
                }

                Grid.SetRow(cell, r + 1);
                Grid.SetColumn(cell, c);
                grid.Children.Add(cell);
            }

            if (p.ModKey is { } key && _project is { IsMod: true } project)
            {
                var open = new Button { Content = "Open", Padding = new Thickness(6, 0), FontSize = 11, HorizontalAlignment = HorizontalAlignment.Right, VerticalAlignment = VerticalAlignment.Center };
                open.Click += (_, _) =>
                {
                    var bots = new ModBotsWindow(project, _settings, _status);
                    bots.Show(this);
                    bots.Find(key);
                };
                Grid.SetRow(open, r + 1);
                Grid.SetColumn(open, 0);
                grid.Children.Add(open);
            }
        }

        return grid;
    }
}
