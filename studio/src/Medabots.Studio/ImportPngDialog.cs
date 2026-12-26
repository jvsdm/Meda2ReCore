using Avalonia;
using Avalonia.Controls;
using Avalonia.Layout;
using Avalonia.Media;
using Medabots.Data.Formats;
using Medabots.Data.Maps;

namespace Medabots.Studio;

/// <summary>
/// A picture about to join a map's tileset: the picture and what the game will draw side by side (when the colours had
/// to be reduced, the eye decides), what it costs in tiles and banks, and its name in the palette and the stamps.
/// </summary>
public sealed class ImportPngDialog : Window
{
    private readonly TextBox _name;

    public string PieceName => string.IsNullOrWhiteSpace(_name.Text) ? "Picture" : _name.Text.Trim();

    public ImportPngDialog(string file, RgbaImage picture, TilesetImportResult result, int tilesBefore)
    {
        Title = "Import a picture into this map's tileset";
        SizeToContent = SizeToContent.WidthAndHeight;
        MaxWidth = 1200;
        MaxHeight = 900;
        WindowStartupLocation = WindowStartupLocation.CenterOwner;
        _name = new TextBox { Text = Path.GetFileNameWithoutExtension(file), Width = 260, HorizontalAlignment = HorizontalAlignment.Left };

        var zoom = Math.Clamp(480 / Math.Max(picture.Width, picture.Height), 1, 4);
        var pictures = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 16 };
        pictures.Children.Add(Labelled("Your picture", Picture(picture), zoom));
        pictures.Children.Add(Labelled("In the game", MainWindow.ToBitmapAlpha(result.Render()), zoom));

        var tilesNow = result.Tiles.Length / 32;
        var lines = new List<string>
        {
            $"{result.Width}×{result.Height} cells of 8 px: {result.NewTiles} new tiles, {result.ReusedTiles} the tileset has already " +
            $"(identical or mirrored). The tileset goes from {tilesBefore} to {tilesNow} of {TilesetImport.MaxTiles}.",
            result.BanksFilled.Count == 0
                ? "Colours: all in banks the maps use already."
                : $"Colours: banks {string.Join(", ", result.BanksFilled)} (free until now)" +
                  (result.BanksShared.Count > 0 ? $", and the game's banks {string.Join(", ", result.BanksShared)} where your colours are the game's." : "."),
        };
        if (result.TopBank >= 13)
        {
            lines.Add("Bank 13 is past the game's 13 banks: the maps painted with it load 14 (\"palette_banks\"), written on Save.");
        }

        var panel = new StackPanel { Margin = new Thickness(16), Spacing = 8 };
        panel.Children.Add(pictures);
        foreach (var l in lines)
        {
            panel.Children.Add(new TextBlock { Text = l, TextWrapping = TextWrapping.Wrap, MaxWidth = 900 });
        }

        if (result.Reduced)
        {
            panel.Children.Add(new TextBlock
            {
                Text = $"The picture has {result.ColoursBefore} colours and only {result.ColoursAfter} fit (15 a bank, 8 px tiles of one bank each): " +
                       "the nearest were merged. Compare the two pictures; to choose the colours yourself, reduce them in your editor and import again.",
                Foreground = Brushes.Orange, TextWrapping = TextWrapping.Wrap, MaxWidth = 900,
            });
        }

        panel.Children.Add(new TextBlock { Text = "Name (in the palette and in Stamps)" });
        panel.Children.Add(_name);
        panel.Children.Add(new TextBlock
        {
            Text = "It shows in the palette right after this map, ready to paint. Save (Ctrl+S) writes it into the mod; closing without saving drops it.",
            Opacity = 0.75, TextWrapping = TextWrapping.Wrap, MaxWidth = 900,
        });

        var ok = new Button { Content = "Import", IsDefault = true, MinWidth = 90 };
        var cancel = new Button { Content = "Cancel", IsCancel = true, MinWidth = 90 };
        ok.Click += (_, _) => Close(true);
        cancel.Click += (_, _) => Close(false);
        var buttons = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8, HorizontalAlignment = HorizontalAlignment.Right };
        buttons.Children.Add(cancel);
        buttons.Children.Add(ok);
        panel.Children.Add(buttons);
        Content = new ScrollViewer { Content = panel, HorizontalScrollBarVisibility = Avalonia.Controls.Primitives.ScrollBarVisibility.Auto };
    }

    private static Control Labelled(string label, IImage image, int zoom)
    {
        var size = image.Size;
        var img = new Image { Source = image, Width = size.Width * zoom, Height = size.Height * zoom, Stretch = Stretch.Fill };
        RenderOptions.SetBitmapInterpolationMode(img, Avalonia.Media.Imaging.BitmapInterpolationMode.None);
        var box = new StackPanel { Spacing = 4 };
        box.Children.Add(new TextBlock { Text = label, FontWeight = FontWeight.SemiBold });
        box.Children.Add(new Border { Background = new SolidColorBrush(Color.FromRgb(0x3A, 0x3D, 0x42)), Child = img, HorizontalAlignment = HorizontalAlignment.Left });
        return box;
    }

    private static IImage Picture(RgbaImage p)
    {
        var bgra = new byte[p.Width * p.Height * 4];
        for (var i = 0; i < p.Pixels.Length; i++)
        {
            var c = p.Pixels[i];
            (bgra[i * 4], bgra[i * 4 + 1], bgra[i * 4 + 2], bgra[i * 4 + 3]) = ((byte)c, (byte)(c >> 8), (byte)(c >> 16), (byte)(c >> 24));
        }

        return MainWindow.ToBitmapAlpha(new MapRenderer.Frame(p.Width, p.Height, bgra));
    }
}
