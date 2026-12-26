using Avalonia;
using Avalonia.Controls;
using Avalonia.Layout;

namespace Medabots.Studio;

/// <summary>New map: name, size in 16 px tiles, and whether the ground starts filled with the brush's tile.</summary>
public sealed class NewMapDialog : Window
{
    private readonly TextBox _title = new() { Text = "New map" };
    private readonly NumericUpDown _width = new() { Minimum = 8, Maximum = 256, Value = 15, FormatString = "0", Increment = 1 };
    private readonly NumericUpDown _height = new() { Minimum = 6, Maximum = 256, Value = 10, FormatString = "0", Increment = 1 };
    private readonly TextBlock _settingsOf = new() { Opacity = 0.75, TextWrapping = Avalonia.Media.TextWrapping.Wrap };
    private readonly CheckBox _fill = new() { Content = "Fill the ground (layer 3) with the brush's tile" };
    private readonly RadioButton _sameTileset = new() { GroupName = "tileset", IsChecked = true, Content = "The tileset and palette of:" };
    private readonly SearchDropDown _tilesetOf = new() { Margin = new Thickness(24, 0, 0, 0) };
    private readonly RadioButton _ownTileset = new() { GroupName = "tileset", Content = "Its own tileset, from a PNG of yours (next: pick the picture)" };

    /// <summary>The map gets a tileset of its own made of a picture (mods).</summary>
    public bool OwnTileset => _ownTileset.IsChecked == true;

    /// <summary>The map whose tileset, palette, music and battle settings the new one takes (a label of the list).</summary>
    public string TilesetOf => _tilesetOf.Selected;

    public string MapTitle => string.IsNullOrWhiteSpace(_title.Text) ? "New map" : _title.Text.Trim();
    public int MapWidth => (int)(_width.Value ?? 15);
    public int MapHeight => (int)(_height.Value ?? 10);
    public bool FillGround => _fill.IsChecked == true;

    public NewMapDialog() : this("", [], false)
    {
    }

    public NewMapDialog(string tilesetOf, IReadOnlyList<string> maps, bool canFill, bool canOwnTileset = false)
    {
        Title = "New map";
        Width = 420;
        SizeToContent = SizeToContent.Height;
        CanResize = false;
        WindowStartupLocation = WindowStartupLocation.CenterOwner;
        _fill.IsEnabled = canFill;
        _fill.IsChecked = canFill;
        var ok = new Button { Content = "Create", IsDefault = true, MinWidth = 90 };
        var cancel = new Button { Content = "Cancel", IsCancel = true, MinWidth = 90 };
        ok.Click += (_, _) => Close(true);
        cancel.Click += (_, _) => Close(false);
        var panel = new StackPanel { Margin = new Thickness(16), Spacing = 6 };
        panel.Children.Add(new TextBlock { Text = "Name" });
        panel.Children.Add(_title);
        panel.Children.Add(new TextBlock { Text = "Width × height (tiles of 16 px; the screen shows 15 × 10)" });
        var size = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8 };
        size.Children.Add(_width);
        size.Children.Add(new TextBlock { Text = "×", VerticalAlignment = VerticalAlignment.Center });
        size.Children.Add(_height);
        panel.Children.Add(size);
        panel.Children.Add(new TextBlock { Text = "Tileset" });
        _tilesetOf.Items = maps.Count > 0 ? maps : [tilesetOf];
        _tilesetOf.Selected = tilesetOf;
        _tilesetOf.Picked += (_, label) =>
        {
            _sameTileset.IsChecked = true;
            _fill.IsEnabled = canFill && label == tilesetOf;
            _fill.IsChecked = _fill.IsEnabled && _fill.IsChecked == true;
            _settingsOf.Text = $"Music and battle settings of: {label}";
        };
        panel.Children.Add(_sameTileset);
        panel.Children.Add(_tilesetOf);
        panel.Children.Add(_ownTileset);
        _ownTileset.IsEnabled = canOwnTileset;
        _ownTileset.IsCheckedChanged += (_, _) => _fill.IsEnabled = canFill && !OwnTileset && TilesetOf == tilesetOf;
        if (!canOwnTileset)
        {
            ToolTip.SetTip(_ownTileset, "For mods of Meda2 ReCore");
        }

        _settingsOf.Text = $"Music and battle settings of: {tilesetOf}";
        panel.Children.Add(_settingsOf);
        panel.Children.Add(_fill);
        var buttons = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8, HorizontalAlignment = HorizontalAlignment.Right, Margin = new Thickness(0, 10, 0, 0) };
        buttons.Children.Add(cancel);
        buttons.Children.Add(ok);
        panel.Children.Add(buttons);
        Content = panel;
    }
}
