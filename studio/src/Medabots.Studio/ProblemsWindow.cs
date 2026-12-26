using System.Diagnostics;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Input;
using Avalonia.Layout;
using Avalonia.Media;
using Medabots.Data.Mods;
using Medabots.Data.Project;

namespace Medabots.Studio;

/// <summary>
/// A mod's problems (F8), like an IDE's error list: Meda2 ReCore's --mod-check verdict first, then what the Studio
/// finds (<see cref="ModProblems"/>). Double-click or Enter opens the place; "Check again" after a fix.
/// </summary>
public sealed class ProblemsWindow : Window
{
    private readonly StudioProject _project;
    private readonly StudioSettings _settings;
    private readonly Action<string> _status;
    private readonly Action<int> _goToArea;
    private readonly ListBox _list = new();
    private readonly TextBlock _engine = new() { TextWrapping = TextWrapping.Wrap, FontWeight = FontWeight.SemiBold };
    private readonly TextBlock _count = new() { Opacity = 0.8, VerticalAlignment = VerticalAlignment.Center };
    private readonly Dictionary<Severity, CheckBox> _show = [];
    private List<ModProblem> _all = [];
    private List<ModProblem> _shown = [];

    public ProblemsWindow() : this(null!, new StudioSettings(), _ => { }, _ => { })
    {
    }

    public ProblemsWindow(StudioProject project, StudioSettings settings, Action<string> status, Action<int> goToArea)
    {
        _project = project;
        _settings = settings;
        _status = status;
        _goToArea = goToArea;
        Title = $"Problems of the mod — {project?.Mod?.Name}";
        Width = 1100;
        Height = 700;
        WindowStartupLocation = WindowStartupLocation.CenterOwner;

        var again = new Button { Content = "Check again" };
        again.Click += async (_, _) => await Run();
        var top = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 12, Margin = new Thickness(8) };
        top.Children.Add(again);
        foreach (var (s, label) in new[] { (Severity.Error, "Errors"), (Severity.Warning, "Warnings"), (Severity.Note, "Notes") })
        {
            var box = new CheckBox { Content = label, IsChecked = true };
            box.IsCheckedChanged += (_, _) => Fill();
            _show[s] = box;
            top.Children.Add(box);
        }

        top.Children.Add(_count);
        _list.DoubleTapped += (_, _) => OpenSelected();
        _list.AddHandler(KeyDownEvent, (_, e) =>
        {
            if (e.Key == Key.Enter)
            {
                OpenSelected();
                e.Handled = true;
            }
        }, Avalonia.Interactivity.RoutingStrategies.Tunnel);
        var engine = new Border { Padding = new Thickness(8, 0, 8, 6), Child = _engine };
        var dock = new DockPanel();
        DockPanel.SetDock(top, Dock.Top);
        DockPanel.SetDock(engine, Dock.Top);
        dock.Children.Add(top);
        dock.Children.Add(engine);
        dock.Children.Add(_list);
        Content = dock;
        Opened += async (_, _) => await Run();
    }

    private async Task Run()
    {
        if (_project is null)
        {
            return;
        }

        _engine.Text = "Meda2 ReCore: checking…";
        _engine.Foreground = Brushes.Gray;
        _all = await Task.Run(() => ModProblems.Find(_project));
        Fill();
        var (ok, said) = await ModCheck();
        _engine.Text = "Meda2 ReCore (--mod-check): " + said;
        _engine.Foreground = ok ? Brushes.LightGreen : Brushes.OrangeRed;
        _status($"Problems: {_all.Count(p => p.Severity == Severity.Error)} error(s), {_all.Count(p => p.Severity == Severity.Warning)} warning(s); Meda2 ReCore: {said}");
    }

    private void Fill()
    {
        _shown = _all.Where(p => _show[p.Severity].IsChecked == true).ToList();
        _list.ItemsSource = _shown.Select(Row).ToList();
        _count.Text = $"{_all.Count(p => p.Severity == Severity.Error)} errors · {_all.Count(p => p.Severity == Severity.Warning)} warnings · {_all.Count(p => p.Severity == Severity.Note)} notes";
    }

    private static Control Row(ModProblem p)
    {
        var (mark, colour) = p.Severity switch
        {
            Severity.Error => ("✖", Brushes.OrangeRed),
            Severity.Warning => ("▲", Brushes.Gold),
            _ => ("•", Brushes.LightSkyBlue),
        };
        var row = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 10 };
        row.Children.Add(new TextBlock { Text = mark, Foreground = colour, Width = 16 });
        row.Children.Add(new TextBlock { Text = p.Message, TextWrapping = TextWrapping.Wrap, MaxWidth = 1000 });
        return row;
    }

    private void OpenSelected()
    {
        if (_list.SelectedIndex is var i && i >= 0 && i < _shown.Count)
        {
            HitOpener.Open(this, _project, _settings, _status, _goToArea, _shown[i].Where);
        }
    }

    private async Task<(bool Ok, string Said)> ModCheck()
    {
        if (!File.Exists(_settings.NativeExe))
        {
            return (false, $"not found ({_settings.NativeExe})");
        }

        var psi = new ProcessStartInfo(_settings.NativeExe)
        {
            WorkingDirectory = Path.GetDirectoryName(_settings.NativeExe)!, UseShellExecute = false, CreateNoWindow = true,
            RedirectStandardOutput = true, RedirectStandardError = true, ArgumentList = { "--mod-check", _project.Mod!.Root },
        };
        using var p = Process.Start(psi)!;
        var output = p.StandardOutput.ReadToEndAsync();
        _ = p.StandardError.ReadToEndAsync();
        await p.WaitForExitAsync();
        var said = (await output).Split('\n').Select(l => l.Trim())
            .LastOrDefault(l => l.StartsWith("ok", StringComparison.Ordinal) || l.StartsWith("error", StringComparison.Ordinal)) ?? "no answer";
        return (said.StartsWith("ok", StringComparison.Ordinal), said);
    }
}
