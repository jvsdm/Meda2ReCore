using Avalonia;
using Avalonia.Controls;
using Avalonia.Layout;

namespace Medabots.Studio;

/// <summary>New mod of Meda2 ReCore: its id (the folder and the save's ruleset), name and author.</summary>
public sealed class NewModDialog : Window
{
    private readonly TextBox _name = new() { Text = "My mod" };
    private readonly TextBox _id = new() { Text = "my_mod" };
    private readonly TextBox _author = new() { Text = Environment.UserName };
    private readonly TextBlock _error = new() { Foreground = Avalonia.Media.Brushes.OrangeRed, TextWrapping = Avalonia.Media.TextWrapping.Wrap };

    public string ModName => string.IsNullOrWhiteSpace(_name.Text) ? "My mod" : _name.Text.Trim();
    public string ModId => (_id.Text ?? "").Trim();
    public string Author => (_author.Text ?? "").Trim();

    public NewModDialog()
    {
        Title = "New mod (Meda2 ReCore)";
        Width = 440;
        SizeToContent = SizeToContent.Height;
        CanResize = false;
        WindowStartupLocation = WindowStartupLocation.CenterOwner;
        _name.TextChanged += (_, _) => _id.Text = IdOf(_name.Text ?? "");
        var ok = new Button { Content = "Next: pick a folder", IsDefault = true, MinWidth = 90 };
        var cancel = new Button { Content = "Cancel", IsCancel = true, MinWidth = 90 };
        ok.Click += (_, _) =>
        {
            if (!Medabots.Data.Mods.NativeMod.ValidId(ModId))
            {
                _error.Text = $"The id is 1 to {Medabots.Data.Mods.NativeMod.MaxIdLength} lower case letters, digits and '_'.";
                return;
            }

            Close(true);
        };
        cancel.Click += (_, _) => Close(false);
        var panel = new StackPanel { Margin = new Thickness(16), Spacing = 6 };
        panel.Children.Add(new TextBlock { Text = "Name (shown in the game's list of rules)" });
        panel.Children.Add(_name);
        panel.Children.Add(new TextBlock { Text = "Id (the mod's folder; saves remember it)" });
        panel.Children.Add(_id);
        panel.Children.Add(new TextBlock { Text = "Author" });
        panel.Children.Add(_author);
        panel.Children.Add(new TextBlock
        {
            Text = "The mod starts over the 2 Core: paint any map of the game and it joins the mod. The game reads the folder as it is, no build.",
            Opacity = 0.75, TextWrapping = Avalonia.Media.TextWrapping.Wrap,
        });
        panel.Children.Add(_error);
        var buttons = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8, HorizontalAlignment = HorizontalAlignment.Right, Margin = new Thickness(0, 10, 0, 0) };
        buttons.Children.Add(cancel);
        buttons.Children.Add(ok);
        panel.Children.Add(buttons);
        Content = panel;
    }

    private static string IdOf(string name)
    {
        var id = new string(name.ToLowerInvariant().Select(c => c is >= 'a' and <= 'z' or >= '0' and <= '9' ? c : '_').ToArray()).Trim('_');
        while (id.Contains("__"))
        {
            id = id.Replace("__", "_");
        }

        return id.Length > Medabots.Data.Mods.NativeMod.MaxIdLength ? id[..Medabots.Data.Mods.NativeMod.MaxIdLength].TrimEnd('_') : id;
    }
}
