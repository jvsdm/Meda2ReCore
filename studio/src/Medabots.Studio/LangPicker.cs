using Avalonia.Controls;
using Avalonia.Input;
using Avalonia.Layout;
using Avalonia.Media;
using Medabots.Data.Mods;

namespace Medabots.Studio;

/// <summary>The "+" next to a mod's names: asks a language code (ISO: fr, de, pt-PT, zh-Hant) and hands it over.</summary>
public static class LangPicker
{
    public static Button Button(IEnumerable<string> have, Action<string> add)
    {
        var langs = have.ToList();
        var box = new TextBox { PlaceholderText = "ISO code: fr, de, it, pt-PT…", Width = 220 };
        var say = new TextBlock { Foreground = Brushes.Orange, TextWrapping = TextWrapping.Wrap, MaxWidth = 220, IsVisible = false };
        var ok = new Button { Content = "Add language" };
        var flyout = new Flyout { Content = new StackPanel { Spacing = 6, Children = { box, say, ok } } };
        var plus = new Button { Content = "+", FontWeight = FontWeight.Bold, VerticalAlignment = VerticalAlignment.Center, Flyout = flyout };
        ToolTip.SetTip(plus, "Names in one more language, by its ISO code; as many as you want");

        void Add()
        {
            var code = ModLangs.Canon(box.Text ?? "");
            var why = !ModLangs.Valid(code) ? $"\"{code}\" is not a language code: 2 or 3 letters (fr), with a region or script if needed (pt-PT, zh-Hant)."
                : langs.Contains(code, StringComparer.OrdinalIgnoreCase) ? $"{code} is there already." : null;
            (say.Text, say.IsVisible) = (why, why is not null);
            if (why is null)
            {
                flyout.Hide();
                add(code);
            }
        }

        ok.Click += (_, _) => Add();
        box.KeyDown += (_, e) =>
        {
            if (e.Key == Key.Enter)
            {
                e.Handled = true;
                Add();
            }
        };
        flyout.Opened += (_, _) => box.Focus();
        return plus;
    }
}
