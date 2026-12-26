using Avalonia;
using Avalonia.Controls;
using Avalonia.Input;
using Avalonia.Layout;
using Avalonia.Media;
using Medabots.Data.Project;

namespace Medabots.Studio;

/// <summary>
/// Find everywhere (Ctrl+Shift+F): the game's lines with the scripts that say them and the maps that run those
/// scripts, map names and numbers, a script by its number, and in a mod its lines, main.lua, scripts and bots.
/// Double-click (or Enter) opens the hit where it is edited.
/// </summary>
public sealed class FindWindow : Window
{
    private readonly StudioProject _project;
    private readonly StudioSettings _settings;
    private readonly Action<string> _status;
    private readonly Action<int> _goToArea;
    private readonly ProjectSearch _search;
    private readonly TextBox _query = new() { PlaceholderText = "A line, a name, a key, a number…", MinWidth = 420 };
    private readonly ListBox _results = new();
    private readonly TextBlock _count = new() { Opacity = 0.8, VerticalAlignment = VerticalAlignment.Center };
    private readonly Dictionary<HitKind, CheckBox> _kinds = [];
    private List<SearchHit> _hits = [];

    public FindWindow() : this(null!, new StudioSettings(), _ => { }, _ => { })
    {
    }

    public FindWindow(StudioProject project, StudioSettings settings, Action<string> status, Action<int> goToArea)
    {
        _project = project;
        _settings = settings;
        _status = status;
        _goToArea = goToArea;
        _search = new ProjectSearch(project);
        Title = "Find everywhere";
        Width = 1100;
        Height = 760;
        WindowStartupLocation = WindowStartupLocation.CenterOwner;

        var go = new Button { Content = "Find" };
        go.Click += (_, _) => Run();
        _query.KeyDown += (_, e) =>
        {
            if (e.Key == Key.Enter)
            {
                Run();
                e.Handled = true;
            }
        };
        var top = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8, Margin = new Thickness(8) };
        top.Children.Add(_query);
        top.Children.Add(go);
        top.Children.Add(_count);

        var kinds = new WrapPanel { Margin = new Thickness(8, 0, 8, 6) };
        var mod = project?.IsMod == true;
        foreach (var (k, label) in new (HitKind, string)[]
        {
            (HitKind.GameLine, "Game lines"), (HitKind.Place, "Where they run"), (HitKind.Script, "Scripts"), (HitKind.Map, "Maps"),
            (HitKind.ModLine, "Mod lines"), (HitKind.Lua, "main.lua"), (HitKind.Bot, "Mod bots"),
        })
        {
            if (!mod && k is HitKind.ModLine or HitKind.Lua or HitKind.Bot)
            {
                continue;
            }

            var box = new CheckBox { Content = label, IsChecked = true, Margin = new Thickness(0, 0, 14, 0) };
            box.IsCheckedChanged += (_, _) => Run();
            _kinds[k] = box;
            kinds.Children.Add(box);
        }

        _results.DoubleTapped += (_, _) => OpenSelected();
        _results.AddHandler(KeyDownEvent, (_, e) =>
        {
            if (e.Key == Key.Enter)
            {
                OpenSelected();
                e.Handled = true;
            }
        }, Avalonia.Interactivity.RoutingStrategies.Tunnel);
        var hint = new TextBlock
        {
            Text = "Double-click opens it: a line or a script in the script editor, a place or a map in the map (its spot in the status bar), "
                   + "a mod line in Lines, main.lua at its line, a bot in Medabots. Indented rows: the maps that run the script above.",
            Opacity = 0.7, TextWrapping = TextWrapping.Wrap, Margin = new Thickness(8),
        };

        var dock = new DockPanel();
        DockPanel.SetDock(top, Dock.Top);
        DockPanel.SetDock(kinds, Dock.Top);
        DockPanel.SetDock(hint, Dock.Bottom);
        dock.Children.Add(top);
        dock.Children.Add(kinds);
        dock.Children.Add(hint);
        dock.Children.Add(_results);
        Content = dock;
        Opened += (_, _) => _query.Focus();
    }

    /// <summary>Starts with a text (the selection of another window, say).</summary>
    public void Find(string text)
    {
        _query.Text = text;
        Run();
    }

    private void Run()
    {
        if (_project is null)
        {
            return;
        }

        var on = _kinds.Where(k => k.Value.IsChecked == true).Select(k => k.Key).ToHashSet();
        _count.Text = "Searching…";
        _hits = _search.Find(_query.Text ?? "", on);
        _results.ItemsSource = _hits.Select(Row).ToList();
        _count.Text = _hits.Count >= ProjectSearch.MaxHits ? $"the first {ProjectSearch.MaxHits} hits" : $"{_hits.Count} hit(s)";
    }

    private static Control Row(SearchHit h)
    {
        var colour = h.Kind switch
        {
            HitKind.GameLine => Brushes.LightSkyBlue,
            HitKind.Place => Brushes.Gray,
            HitKind.Map => Brushes.Khaki,
            HitKind.Script => Brushes.Plum,
            _ => Brushes.LightGreen,
        };
        var p = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 10 };
        p.Children.Add(new TextBlock { Text = h.Where, Foreground = colour, MinWidth = 300 });
        p.Children.Add(new TextBlock { Text = h.Text.Length > 120 ? h.Text[..120] + "…" : h.Text, Opacity = 0.9 });
        return p;
    }

    private void OpenSelected()
    {
        if (_results.SelectedIndex is var i && i >= 0 && i < _hits.Count)
        {
            HitOpener.Open(this, _project, _settings, _status, _goToArea, _hits[i]);
        }
    }
}
