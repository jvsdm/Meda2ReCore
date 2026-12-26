using Avalonia.Controls;
using Avalonia.Interactivity;
using Avalonia.Layout;
using Avalonia.Media;
using Medabots.Data.Maps;

namespace Medabots.Studio;

/// <summary>
/// Stamps: pieces of map saved with a name (a TV, a bed, a table with its chairs) to paint again, as RPG Maker users keep
/// their furniture. One list per tileset; the project keeps them (StudioProject.Stamps).
/// </summary>
public partial class MainWindow
{
    private List<SavedStamp> _stampsShown = [];

    private void FillStamps()
    {
        if (_project is null || _area is null)
        {
            StampList.ItemsSource = null;
            return;
        }

        var book = _project.Stamps;
        _stampsShown = book.For(_area.Tiles ?? _area.FreeTileset).ToList();
        StampList.ItemsSource = _stampsShown.Select(StampItem).ToList();
        var others = book.Stamps.Count - _stampsShown.Count;
        StampInfo.Text = _stampsShown.Count == 0 && others == 0 ? "No stamps yet."
            : others > 0 ? $"{others} more for other tilesets." : "";
    }

    private Control StampItem(SavedStamp s)
    {
        var row = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8 };
        var image = new Image { Source = ToBitmap(StampFrame(s)), Stretch = Stretch.Uniform, MaxWidth = 64, MaxHeight = 48 };
        RenderOptions.SetBitmapInterpolationMode(image, Avalonia.Media.Imaging.BitmapInterpolationMode.None);
        row.Children.Add(new Border { Width = 64, Height = 48, Background = new SolidColorBrush(Color.FromRgb(0x20, 0x20, 0x20)), Child = image });
        var layers = string.Join(" + ", Enumerable.Range(0, 3).Where(l => s.Layers[l] is not null).Select(l => (l + 1).ToString()));
        row.Children.Add(new TextBlock
        {
            Text = $"{s.Name}{Environment.NewLine}{s.Width / 2.0:0.#}×{s.Height / 2.0:0.#} tiles, layers {layers}",
            VerticalAlignment = VerticalAlignment.Center,
        });
        return row;
    }

    private MapRenderer.Frame StampFrame(SavedStamp s)
    {
        var frame = new MapRenderer.Frame(s.Width * 8, s.Height * 8, new byte[s.Width * s.Height * 64 * 4]);
        FillRect(frame, 0, 0, frame.Width, frame.Height, 0x30, 0x30, 0x30, 1);
        if (_project is null || !HasArt(_area))
        {
            return frame;
        }

        var paint = MapRenderer.Painter(_project.Areas, _area!);
        for (var l = 2; l >= 0; l--)
        {
            for (var i = 0; s.Layers[l] is { } cells && i < cells.Length; i++)
            {
                paint(cells[i], frame.Bgra, frame.Width, i % s.Width * 8, i / s.Width * 8, false);
            }
        }

        return frame;
    }

    /// <summary>The selection of the map, with the layers shown, becomes a stamp of this tileset.</summary>
    private void OnSaveStamp(object? sender, RoutedEventArgs e)
    {
        if (_project is null || !HasArt(_area))
        {
            return;
        }

        if (_mode != Mode.Layers || _selection is not { } sel)
        {
            Status("First select a piece of the map: Layers mode, Select tool (M), drag a rectangle.");
            return;
        }

        var (w, h) = (sel.X1 - sel.X0 + 1, sel.Y1 - sel.Y0 + 1);
        var shown = new[] { Show1.IsChecked == true, Show2.IsChecked == true, Show3.IsChecked == true };
        var layers = new uint[]?[3];
        for (var l = 0; l < 3; l++)
        {
            if (!shown[l] || _area.Tilemaps[l] is not { } name)
            {
                continue;
            }

            var blob = _project.Areas.GfxData[name];
            var cells = new uint[w * h];
            for (var y = 0; y < h; y++)
            {
                for (var x = 0; x < w; x++)
                {
                    cells[y * w + x] = MapRenderer.GetMapCell(_area, blob, sel.X0 + x, sel.Y0 + y);
                }
            }

            layers[l] = cells.Any(c => CellBits.Used(c, _area.IsFree)) ? cells : null;
        }

        if (layers.All(l => l is null))
        {
            Status("The selection is empty on the layers shown.");
            return;
        }

        var stampName = string.IsNullOrWhiteSpace(StampName.Text) ? $"Stamp {_project.Stamps.Stamps.Count + 1}" : StampName.Text.Trim();
        var stamp = new SavedStamp(stampName, StampBook.TilesetKey(_area!.Tiles ?? _area.FreeTileset!), w, h, layers, sel.X0 & 1, sel.Y0 & 1);
        try
        {
            _project.Stamps.Add(stamp);
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
        {
            Status("Could not save the stamp: " + ex.Message);
            return;
        }

        StampName.Text = "";
        FillStamps();
        LeftTabs.SelectedIndex = 3;
        StampList.SelectedIndex = _stampsShown.IndexOf(stamp);
        Status($"Stamp \"{stampName}\" saved ({w}×{h} cells). Pick it in Stamps and paint with the pencil.");
    }

    private void OnStampPicked(object? sender, SelectionChangedEventArgs e)
    {
        if (StampList.SelectedIndex < 0 || StampList.SelectedIndex >= _stampsShown.Count)
        {
            return;
        }

        var s = _stampsShown[StampList.SelectedIndex];
        _selectedObject = null;
        _stamp = new Stamp(s.Width, s.Height, s.Layers.Select(l => (uint[]?)l?.Clone()).ToArray(), s.Imported, $"stamp {s.Name}", s.GridX, s.GridY);   // a picture: its transparent parts leave the map as it is
        if (_mode != Mode.Layers)
        {
            SetMode(Mode.Layers);
        }

        SetTool(Tool.Pencil);
        RenderBrushPreview();
        Status($"Brush: stamp \"{s.Name}\". Click on the map to paint it.");
    }

    private void OnDeleteStamp(object? sender, RoutedEventArgs e)
    {
        if (_project is null || StampList.SelectedIndex < 0 || StampList.SelectedIndex >= _stampsShown.Count)
        {
            Status("Pick a stamp in the list to delete it.");
            return;
        }

        var s = _stampsShown[StampList.SelectedIndex];
        _project.Stamps.Remove(s);
        _sheet = null;
        _sheetSel = null;
        RenderTileset();
        FillStamps();
        Status($"Stamp \"{s.Name}\" deleted.");
    }
}
