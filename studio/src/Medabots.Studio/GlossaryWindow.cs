using Avalonia;
using Avalonia.Controls;
using Avalonia.Layout;
using Avalonia.Media;
using Avalonia.Platform.Storage;
using Medabots.Data.Database;
using Medabots.Data.Project;
using Medabots.Data.Text;

namespace Medabots.Studio;

/// <summary>
/// The glossary: the game's names (Medals, skills, places, items, …) in en-US, es, pt-BR and ja side by side, then the
/// mod's bots and new Medals, so a translation keeps the game's words. Searchable, a group at a time, and saved as
/// CSV for a spreadsheet. en-US comes from the ROM; the rest from the translation project (translation_dir).
/// </summary>
public sealed class GlossaryWindow : Window
{
    private readonly List<GlossaryTerm> _terms = [];
    private readonly TextBox _search = new() { PlaceholderText = "Search a word in any language…", Width = 320 };
    private readonly ComboBox _group = new() { Width = 200 };
    private readonly ContentControl _table = new();
    private readonly TextBlock _count = new() { VerticalAlignment = VerticalAlignment.Center, Opacity = 0.7 };

    public GlossaryWindow() : this(null, new StudioSettings(), _ => { })
    {
    }

    public GlossaryWindow(StudioProject? project, StudioSettings settings, Action<string> status)
    {
        Title = "Glossary — " + (project?.Name ?? "");
        Width = 1100;
        Height = 800;
        WindowStartupLocation = WindowStartupLocation.CenterOwner;
        var romFile = project?.BaseRomFile is { } f && File.Exists(f) ? f : project is null ? null : Path.Combine(project.Root, "baserom.gba");
        var note = "";
        if (romFile is not null && File.Exists(romFile))
        {
            var rom = File.ReadAllBytes(romFile);
            var tr = Directory.Exists(settings.TranslationDir) ? settings.TranslationDir : null;
            _terms = Glossary.Read(rom, tr, project?.Mod?.Root, MedabotDatabase.Extract(rom));
            if (tr is null)
            {
                note = $"The translation project was not found ({settings.TranslationDir}): set \"translation_dir\" in the Studio's settings.json for es, pt-BR and ja.";
            }
        }
        else
        {
            note = "The names come from your Rokusho (USA) ROM: set it in File → Your original ROM.";
        }

        _group.ItemsSource = new[] { "All" }.Concat(_terms.Select(t => t.Group).Distinct()).ToList();
        _group.SelectedIndex = 0;
        _group.SelectionChanged += (_, _) => Fill();
        _search.TextChanged += (_, _) => Fill();
        var save = new Button { Content = "Save as CSV…" };
        save.Click += async (_, _) =>
        {
            var file = await StorageProvider.SaveFilePickerAsync(new FilePickerSaveOptions
            {
                SuggestedFileName = "glossary.csv", FileTypeChoices = [new FilePickerFileType("CSV") { Patterns = ["*.csv"] }],
            });
            if (file?.TryGetLocalPath() is { } path)
            {
                File.WriteAllText(path, Glossary.ToCsv(Shown()), new System.Text.UTF8Encoding(true)); // BOM: a spreadsheet reads the accents and kana
                status($"Glossary saved: {path} ({Shown().Count} names).");
            }
        };
        var bar = new StackPanel
        {
            Orientation = Orientation.Horizontal, Spacing = 8, Margin = new Thickness(8),
            Children = { _search, _group, save, _count },
        };
        var dock = new DockPanel();
        DockPanel.SetDock(bar, Dock.Top);
        dock.Children.Add(bar);
        if (note.Length > 0)
        {
            var n = new TextBlock { Text = note, Foreground = Brushes.Orange, Margin = new Thickness(8, 0, 8, 6), TextWrapping = TextWrapping.Wrap };
            DockPanel.SetDock(n, Dock.Top);
            dock.Children.Add(n);
        }

        dock.Children.Add(new ScrollViewer { Content = _table, Padding = new Thickness(8, 0, 8, 8) });
        Content = dock;
        Fill();
    }

    private List<GlossaryTerm> Shown()
    {
        var q = _search.Text?.Trim() ?? "";
        var g = _group.SelectedItem as string ?? "All";
        return _terms.Where(t => (g == "All" || t.Group == g) &&
            (q.Length == 0 || Glossary.Langs.Any(l => t.Of(l).Contains(q, StringComparison.OrdinalIgnoreCase)))).ToList();
    }

    private void Fill()
    {
        var shown = Shown();
        _count.Text = $"{shown.Count} names";
        var grid = new Grid { ColumnDefinitions = new ColumnDefinitions("130,50,210,210,210,210") };
        grid.RowDefinitions.Add(new RowDefinition(GridLength.Auto));
        var heads = new[] { "Group", "#", "en-US", "es", "pt-BR", "ja" };
        for (var c = 0; c < heads.Length; c++)
        {
            var h = new TextBlock { Text = heads[c], FontWeight = FontWeight.SemiBold, Margin = new Thickness(4, 2, 4, 6) };
            Grid.SetColumn(h, c);
            grid.Children.Add(h);
        }

        var r = 1;
        foreach (var t in shown.Take(1500))
        {
            grid.RowDefinitions.Add(new RowDefinition(GridLength.Auto));
            var cells = new[] { t.Group, t.Id.ToString() }.Concat(Glossary.Langs.Select(t.Of)).ToArray();
            for (var c = 0; c < cells.Length; c++)
            {
                var missing = c >= 2 && cells[c].Length == 0;
                var cell = new SelectableTextBlock
                {
                    Text = missing ? "—" : cells[c], Margin = new Thickness(4, 1), TextTrimming = TextTrimming.CharacterEllipsis,
                    Opacity = c < 2 ? 0.6 : 1,
                };
                if (missing)
                {
                    cell.Foreground = Brushes.Orange; // left unset otherwise: a null Foreground draws no text
                    ToolTip.SetTip(cell, "No name in this language yet");
                }

                Grid.SetRow(cell, r);
                Grid.SetColumn(cell, c);
                grid.Children.Add(cell);
            }

            r++;
        }

        _table.Content = grid;
    }
}
