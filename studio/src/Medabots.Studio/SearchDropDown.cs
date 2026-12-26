using Avalonia;
using Avalonia.Controls;
using Avalonia.Controls.Primitives;
using Avalonia.Input;
using Avalonia.Layout;
using Avalonia.Media;
using Avalonia.Threading;

namespace Medabots.Studio;

/// <summary>
/// A drop-down list with a search box: the button shows the item chosen; opened, the whole list is there and typing
/// filters it (every word, anywhere in the item: "11", "henry room"). Up / Down move, Enter or a click picks, Esc closes.
/// </summary>
public sealed class SearchDropDown : UserControl
{
    private readonly TextBlock _shown = new() { VerticalAlignment = VerticalAlignment.Center, TextTrimming = TextTrimming.CharacterEllipsis };
    private readonly TextBox _search = new() { Watermark = "Type to search (name or number)" };
    private readonly ListBox _list = new() { MaxHeight = 520 };
    private readonly Flyout _flyout;
    private IReadOnlyList<string> _items = [];
    private string? _selected;

    /// <summary>An item was picked from the list (not raised when <see cref="Selected"/> is set from code).</summary>
    public event EventHandler<string>? Picked;

    public IReadOnlyList<string> Items
    {
        get => _items;
        set
        {
            _items = value;
            Filter();
        }
    }

    public string? Selected
    {
        get => _selected;
        set
        {
            _selected = value;
            _shown.Text = value ?? "";
        }
    }

    public string Watermark { get; set; } = "Pick…";

    public SearchDropDown()
    {
        var chevron = new Avalonia.Controls.Shapes.Path
        {
            Data = Geometry.Parse("M0,0 L5,5 L10,0"), Stroke = Brushes.Gray, StrokeThickness = 1.5,
            VerticalAlignment = VerticalAlignment.Center, Margin = new Thickness(8, 0, 2, 0),
        };
        var face = new DockPanel();
        DockPanel.SetDock(chevron, Dock.Right);
        face.Children.Add(chevron);
        face.Children.Add(_shown);
        var button = new Button
        {
            Content = face, HorizontalAlignment = HorizontalAlignment.Stretch, HorizontalContentAlignment = HorizontalAlignment.Stretch,
        };

        var panel = new DockPanel { Width = 360 };
        DockPanel.SetDock(_search, Dock.Top);
        _search.Margin = new Thickness(0, 0, 0, 6);
        panel.Children.Add(_search);
        panel.Children.Add(_list);
        _flyout = new Flyout { Content = panel, Placement = PlacementMode.BottomEdgeAlignedLeft };
        button.Flyout = _flyout;
        _flyout.Opened += (_, _) =>
        {
            _search.Text = "";
            Filter();
            Dispatcher.UIThread.Post(() =>
            {
                _search.Focus();
                if (_list.SelectedItem is { } s)
                {
                    _list.ScrollIntoView(s);
                }
            }, DispatcherPriority.Background);
        };

        _search.TextChanged += (_, _) => Filter();
        _search.KeyDown += OnSearchKey;
        _list.Tapped += (_, _) => Pick(_list.SelectedItem as string);
        _list.KeyDown += (_, e) =>
        {
            if (e.Key == Key.Enter)
            {
                Pick(_list.SelectedItem as string);
                e.Handled = true;
            }
        };
        Content = button;
    }

    /// <summary>Opens the list with the search box focused (a keyboard shortcut).</summary>
    public void Open() => _flyout.ShowAt((Control)Content!);

    private void Filter()
    {
        var words = (_search.Text ?? "").Split(' ', StringSplitOptions.RemoveEmptyEntries);
        var shown = _items.Where(i => words.All(w => i.Contains(w, StringComparison.OrdinalIgnoreCase))).ToList();
        _list.ItemsSource = shown;
        _list.SelectedItem = words.Length == 0 && _selected is not null && shown.Contains(_selected) ? _selected : shown.FirstOrDefault();
    }

    private void OnSearchKey(object? sender, KeyEventArgs e)
    {
        var count = _list.ItemCount;
        switch (e.Key)
        {
            case Key.Down when count > 0:
                _list.SelectedIndex = Math.Min(count - 1, _list.SelectedIndex + 1);
                break;
            case Key.Up when count > 0:
                _list.SelectedIndex = Math.Max(0, _list.SelectedIndex - 1);
                break;
            case Key.PageDown when count > 0:
                _list.SelectedIndex = Math.Min(count - 1, _list.SelectedIndex + 10);
                break;
            case Key.PageUp when count > 0:
                _list.SelectedIndex = Math.Max(0, _list.SelectedIndex - 10);
                break;
            case Key.Enter:
                Pick(_list.SelectedItem as string);
                break;
            case Key.Escape:
                _flyout.Hide();
                break;
            default:
                return;
        }

        if (_list.SelectedItem is { } s)
        {
            _list.ScrollIntoView(s);
        }

        e.Handled = true;
    }

    private void Pick(string? item)
    {
        if (item is null)
        {
            return;
        }

        _flyout.Hide();
        Selected = item;
        Picked?.Invoke(this, item);
    }
}
