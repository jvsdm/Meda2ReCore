using Avalonia;
using Avalonia.Controls;
using Avalonia.Layout;
using Avalonia.Media;
using Medabots.Data.Mods;

namespace Medabots.Studio;

/// <summary>
/// Two mod folders side by side: what the second has that the first has not, file by file under the mod's folders,
/// and inside each changed file the keys (or lines) that changed. To review a contribution or a new version.
/// </summary>
public sealed class ModDiffWindow : Window
{
    private string _before;
    private string _after;
    private readonly Func<string, string, List<ModChange>> _compare;
    private readonly ContentControl _body = new();
    private readonly TextBlock _head = new() { FontSize = 16, FontWeight = FontWeight.SemiBold, TextWrapping = TextWrapping.Wrap };

    public ModDiffWindow(string before, string after) : this(before, after, "Compare two mods", ModDiff.Compare)
    {
    }

    public ModDiffWindow() : this(".", ".")
    {
    }

    /// <summary>Two ROMs (or anything else compared by path): the same view, with its own comparison.</summary>
    public ModDiffWindow(string before, string after, string title, Func<string, string, List<ModChange>> compare)
    {
        (_before, _after, _compare) = (before, after, compare);
        Title = title;
        Width = 980;
        Height = 760;
        WindowStartupLocation = WindowStartupLocation.CenterOwner;
        var swap = new Button { Content = "Swap (which one is before)" };
        swap.Click += (_, _) =>
        {
            (_before, _after) = (_after, _before);
            Fill();
        };
        var top = new StackPanel { Spacing = 6, Margin = new Thickness(10), Children = { _head, swap } };
        var dock = new DockPanel();
        DockPanel.SetDock(top, Dock.Top);
        dock.Children.Add(top);
        dock.Children.Add(new ScrollViewer { Content = _body, Padding = new Thickness(10, 0, 10, 10) });
        Content = dock;
        Fill();
    }

    private void Fill()
    {
        _head.Text = $"From {_before}\nto {_after}";
        var list = _compare(_before, _after);
        var panel = new StackPanel { Spacing = 6 };
        if (list.Count == 0)
        {
            panel.Children.Add(new TextBlock { Text = "No difference.", Opacity = 0.8 });
        }

        panel.Children.Add(new TextBlock
        {
            Text = $"{list.Count(c => c.Kind == "Added")} added, {list.Count(c => c.Kind == "Removed")} removed, {list.Count(c => c.Kind == "Changed")} changed",
            Opacity = 0.8,
        });
        foreach (var group in list.GroupBy(c => c.Group))
        {
            var files = new StackPanel { Spacing = 2, Margin = new Thickness(12, 0, 0, 0) };
            foreach (var c in group)
            {
                var colour = c.Kind switch { "Added" => Brushes.LightGreen, "Removed" => Brushes.OrangeRed, _ => Brushes.Khaki };
                var line = new TextBlock { Text = $"{c.Kind,-8}  {c.File}", Foreground = colour, FontFamily = new FontFamily("Consolas,Menlo,monospace") };
                if (c.Details.Count == 0)
                {
                    line.Margin = new Thickness(17, 4, 0, 4); // in line with the text of the expanders' headers
                    files.Children.Add(line);
                    continue;
                }

                var details = new StackPanel { Margin = new Thickness(18, 0, 0, 4) };
                foreach (var d in c.Details)
                {
                    details.Children.Add(new SelectableTextBlock { Text = d, TextWrapping = TextWrapping.Wrap, Opacity = 0.9 });
                }

                files.Children.Add(new Expander { Header = line, Content = details, IsExpanded = c.Details.Count <= 6, HorizontalAlignment = HorizontalAlignment.Stretch });
            }

            panel.Children.Add(new Expander
            {
                Header = new TextBlock { Text = $"{group.Key}  ({group.Count()})", FontWeight = FontWeight.SemiBold },
                Content = files, IsExpanded = true, HorizontalAlignment = HorizontalAlignment.Stretch,
            });
        }

        _body.Content = panel;
    }
}
