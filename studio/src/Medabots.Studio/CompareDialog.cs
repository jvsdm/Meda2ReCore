using Avalonia;
using Avalonia.Controls;
using Avalonia.Layout;
using Avalonia.Media;
using Medabots.Data.Maps;

namespace Medabots.Studio;

/// <summary>Two pictures side by side (before, after) and what changes, to decide by eye: OK or Cancel.</summary>
public sealed class CompareDialog : Window
{
    public CompareDialog(string title, MapRenderer.Frame before, MapRenderer.Frame after, string beforeLabel, string afterLabel, IEnumerable<string> lines)
    {
        Title = title;
        SizeToContent = SizeToContent.WidthAndHeight;
        MaxWidth = 1200;
        MaxHeight = 900;
        WindowStartupLocation = WindowStartupLocation.CenterOwner;
        var zoom = Math.Clamp(420 / Math.Max(1, Math.Max(before.Width, before.Height)), 1, 4);
        var pictures = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 16 };
        pictures.Children.Add(Labelled(beforeLabel, before, zoom));
        pictures.Children.Add(Labelled(afterLabel, after, zoom));
        var panel = new StackPanel { Margin = new Thickness(16), Spacing = 8 };
        panel.Children.Add(pictures);
        foreach (var l in lines.Where(l => l.Length > 0))
        {
            panel.Children.Add(new TextBlock { Text = l, TextWrapping = TextWrapping.Wrap, MaxWidth = 900 });
        }

        var ok = new Button { Content = "OK", IsDefault = true, MinWidth = 90 };
        var cancel = new Button { Content = "Cancel", IsCancel = true, MinWidth = 90 };
        ok.Click += (_, _) => Close(true);
        cancel.Click += (_, _) => Close(false);
        var buttons = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8, HorizontalAlignment = HorizontalAlignment.Right };
        buttons.Children.Add(cancel);
        buttons.Children.Add(ok);
        panel.Children.Add(buttons);
        Content = new ScrollViewer { Content = panel, HorizontalScrollBarVisibility = Avalonia.Controls.Primitives.ScrollBarVisibility.Auto };
    }

    private static Control Labelled(string label, MapRenderer.Frame frame, int zoom)
    {
        var img = new Image { Source = MainWindow.ToBitmapAlpha(frame), Width = frame.Width * zoom, Height = frame.Height * zoom, Stretch = Stretch.Fill };
        RenderOptions.SetBitmapInterpolationMode(img, Avalonia.Media.Imaging.BitmapInterpolationMode.None);
        var box = new StackPanel { Spacing = 4 };
        box.Children.Add(new TextBlock { Text = label, FontWeight = FontWeight.SemiBold });
        box.Children.Add(img);
        return box;
    }
}
