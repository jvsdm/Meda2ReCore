using System.Text.RegularExpressions;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Layout;
using Avalonia.Media;
using Avalonia.Platform.Storage;
using Medabots.Data.Mods;
using Medabots.Data.Project;
using Medabots.Data.Text;

namespace Medabots.Studio;

/// <summary>
/// A Meda2 ReCore mod's lines (lang/&lt;code&gt;/messages.txt), like RPG Maker's message editor: the keys on the left;
/// on the right one box per language and the message box as the game lays it out (the ROM's font: two lines of 208
/// px, a page per "||"), and where main.lua says the key. A text is written to its file when the box is left.
/// </summary>
public sealed class ModMessagesWindow : Window
{
    private readonly StudioProject _project;
    private readonly Action<string> _status;
    private readonly Dictionary<string, ModMessageFile> _files = [];
    private readonly ListBox _list = new();
    private readonly TextBox _search = new() { PlaceholderText = "Search keys and text…" };
    private readonly ContentControl _detail = new();
    private readonly TextBlock _count = new() { Opacity = 0.7, Margin = new Thickness(0, 4) };
    private static readonly FontFamily Mono = new("Consolas,Menlo,monospace");
    private bool _filling;

    public ModMessagesWindow() : this(null!, _ => { })
    {
    }

    /// <summary>Shows the keys and texts that have this (from Find everywhere).</summary>
    public void Find(string text) => _search.Text = text;

    public ModMessagesWindow(StudioProject project, Action<string> status)
    {
        _project = project;
        _status = status;
        Title = "Lines (mod) — " + (project?.Name ?? "");
        Width = 1250;
        Height = 800;
        WindowStartupLocation = WindowStartupLocation.CenterOwner;
        _search.TextChanged += (_, _) => FillList();
        _list.SelectionChanged += (_, _) =>
        {
            if (!_filling && _list.SelectedItem is ListBoxItem { Tag: string key })
            {
                Show(key);
            }
        };
        var add = new Button { Content = "+ Key", HorizontalAlignment = HorizontalAlignment.Stretch };
        add.Click += (_, _) => AddKey();
        var lang = new Button { Content = "+ Language", HorizontalAlignment = HorizontalAlignment.Stretch };
        ToolTip.SetTip(lang, "A new lang/<code>/messages.txt (es, pt-BR, fr…): the game shows the language picked in OPTIONS, then en-US");
        lang.Click += async (_, _) => await AddLanguage();
        var export = new Button { Content = "Export sheet…", HorizontalAlignment = HorizontalAlignment.Stretch };
        ToolTip.SetTip(export, "Every key in one CSV for translators: where the game shows it, then a column per language (en-US, pt-BR, es and the mod's others). Opens in Excel, LibreOffice or Google Sheets.");
        export.Click += async (_, _) => await ExportSheet();
        var import = new Button { Content = "Import sheet…", HorizontalAlignment = HorizontalAlignment.Stretch };
        ToolTip.SetTip(import, "Reads a translated sheet back: only cells with text that changed are written; an empty cell keeps the line; a key the mod does not have is reported, not added.");
        import.Click += async (_, _) => await ImportSheet();
        var buttons = new Avalonia.Controls.Primitives.UniformGrid { Columns = 2, Margin = new Thickness(0, 6, 0, 0) };
        buttons.Children.Add(add);
        buttons.Children.Add(lang);
        buttons.Children.Add(export);
        buttons.Children.Add(import);
        var left = new DockPanel { Width = 320, Margin = new Thickness(8) };
        DockPanel.SetDock(_search, Dock.Top);
        DockPanel.SetDock(_count, Dock.Top);
        DockPanel.SetDock(buttons, Dock.Bottom);
        left.Children.Add(_search);
        left.Children.Add(_count);
        left.Children.Add(buttons);
        left.Children.Add(_list);
        var root = new DockPanel();
        DockPanel.SetDock(left, Dock.Left);
        root.Children.Add(left);
        root.Children.Add(new ScrollViewer { Content = _detail, Padding = new Thickness(8) });
        Content = root;
        Closing += (_, _) => SaveAll();
        if (project?.Mod is not null)
        {
            Load();
            FillList();
        }
    }

    private string ModRoot => _project.Mod!.Root;

    private async Task ExportSheet()
    {
        SaveAll();
        var file = await StorageProvider.SaveFilePickerAsync(new FilePickerSaveOptions
        {
            Title = "The mod's lines as a sheet", SuggestedFileName = $"{_project.Mod!.Id}_lines.csv",
            FileTypeChoices = [new FilePickerFileType("CSV") { Patterns = ["*.csv"] }],
        });
        if (file?.TryGetLocalPath() is { } path)
        {
            var n = ModTranslation.Export(ModRoot, path);
            _status($"{n} lines in {Path.GetFileName(path)}: {string.Join(", ", ModTranslation.Langs(ModRoot))}. Keep the key column; | a new line, || a new box.");
        }
    }

    private async Task ImportSheet()
    {
        SaveAll();
        var files = await StorageProvider.OpenFilePickerAsync(new FilePickerOpenOptions
        {
            Title = "A translated sheet of the mod's lines",
            FileTypeFilter = [new FilePickerFileType("CSV") { Patterns = ["*.csv"] }],
        });
        if (files.Count == 0 || files[0].TryGetLocalPath() is not { } path)
        {
            return;
        }

        TranslationImport report;
        try
        {
            report = ModTranslation.Import(ModRoot, path);
        }
        catch (Exception e) when (e is FormatException or IOException)
        {
            _status($"{Path.GetFileName(path)}: {e.Message}");
            return;
        }

        Load();
        FillList();
        var said = new List<string> { $"{report.Changed} lines written, {report.Same} already so" };
        if (report.NewLanguages.Count > 0)
        {
            said.Add("new languages: " + string.Join(", ", report.NewLanguages));
        }

        if (report.UnknownKeys.Count > 0)
        {
            said.Add($"{report.UnknownKeys.Count} keys the mod does not have (skipped): " + string.Join(", ", report.UnknownKeys.Take(8)) + (report.UnknownKeys.Count > 8 ? "…" : ""));
        }

        said.AddRange(report.Problems.Take(5));
        _status(string.Join("; ", said));
    }

    private void Load()
    {
        _files.Clear();
        foreach (var code in ModMessageFile.Langs(ModRoot))
        {
            _files[code] = ModMessageFile.Load(ModMessageFile.FileOf(ModRoot, code));
        }

        if (_files.Count == 0)
        {
            _files["en-US"] = ModMessageFile.Load(ModMessageFile.FileOf(ModRoot, "en-US"));
        }
    }

    private List<string> AllKeys() => _files.Values.SelectMany(f => f.Keys).Distinct().ToList();

    private void FillList(string? select = null)
    {
        _filling = true;
        select ??= (_list.SelectedItem as ListBoxItem)?.Tag as string;
        _list.Items.Clear();
        var q = _search.Text?.Trim() ?? "";
        var en = _files.GetValueOrDefault("en-US") ?? _files.Values.First();
        ListBoxItem? pick = null;
        var keys = AllKeys();
        foreach (var key in keys)
        {
            var text = en.Get(key) ?? _files.Values.Select(f => f.Get(key)).FirstOrDefault(t => t is not null) ?? "";
            if (q.Length > 0 && !key.Contains(q, StringComparison.OrdinalIgnoreCase) &&
                !_files.Values.Any(f => f.Get(key)?.Contains(q, StringComparison.OrdinalIgnoreCase) == true))
            {
                continue;
            }

            var shown = Regex.Replace(text, "<[^>]*>", "").Replace("||", " ").Replace("|", " ");
            var item = new ListBoxItem
            {
                Tag = key,
                Content = new StackPanel
                {
                    Children =
                    {
                        new TextBlock { Text = key, FontWeight = FontWeight.SemiBold },
                        new TextBlock { Text = shown, FontSize = 11, Opacity = 0.7, TextTrimming = TextTrimming.CharacterEllipsis },
                    },
                },
            };
            _list.Items.Add(item);
            if (key == select)
            {
                pick = item;
            }
        }

        var bad = _files.SelectMany(f => f.Value.Bad.Select(b => $"lang/{f.Key}/messages.txt:{b.Line}")).ToList();
        _count.Text = $"{keys.Count} keys · {string.Join(", ", _files.Keys)}" + (bad.Count > 0 ? $"\nThe game refuses (not key = text): {string.Join(", ", bad.Take(5))}" : "");
        _filling = false;
        if (pick is not null)
        {
            _list.SelectedItem = pick;
            Show(select!);
        }
    }

    private void Show(string key)
    {
        var panel = new StackPanel { Spacing = 8 };
        panel.Children.Add(new TextBlock { Text = key, FontSize = 20 });
        panel.Children.Add(new TextBlock
        {
            Text = "\"|\" a new line, \"||\" a new box (the player presses A), <FB 00 13 00> raw bytes (here: Dr. Aki's face on the right). " +
                   "A key of digits is also line N of the mod's bank, what a script's bank=mod, id=N shows. An empty language shows en-US.",
            TextWrapping = TextWrapping.Wrap, Opacity = 0.7,
        });
        var uses = Uses(key);
        panel.Children.Add(new TextBlock { Text = uses.Count == 0 ? "main.lua does not say it." : "main.lua: " + string.Join(", ", uses), Opacity = 0.8, TextWrapping = TextWrapping.Wrap });
        var pages = new StackPanel { Spacing = 4 };
        var warn = new TextBlock { TextWrapping = TextWrapping.Wrap, Foreground = Brushes.Orange };
        void Preview(string text)
        {
            pages.Children.Clear();
            warn.Text = "";
            if (_project.Font is not { } font)
            {
                warn.Text = "The box preview needs the original ROM (File → Your original ROM).";
                return;
            }

            byte[] bytes;
            List<char> missing;
            try
            {
                bytes = ModMessageFile.ToGame(text, out missing);
            }
            catch (FormatException e)
            {
                warn.Text = e.Message;
                return;
            }

            foreach (var page in MessageLayout.Layout(bytes, font, (string?)_project.Mod?.Manifest["rulesets"]?[0]?["start"]?["player_name"] ?? "Ikki"))
            {
                var image = new Image
                {
                    Source = MainWindow.ToBitmapAlpha(MessageLayout.Render(page, font)), Width = MessageLayout.BoxWidth * 2,
                    Height = MessageLayout.LineHeight * MessageLayout.Lines * 2, Stretch = Stretch.Fill, HorizontalAlignment = HorizontalAlignment.Left,
                };
                RenderOptions.SetBitmapInterpolationMode(image, Avalonia.Media.Imaging.BitmapInterpolationMode.None);
                pages.Children.Add(new Border
                {
                    BorderBrush = page.Overflow ? Brushes.OrangeRed : Brushes.Gray, BorderThickness = new Thickness(page.Overflow ? 2 : 1), Child = image,
                    HorizontalAlignment = HorizontalAlignment.Left,
                });
            }

            var notes = new List<string>();
            if (missing.Count > 0)
            {
                notes.Add($"Not in the ROM's font, shown as '?': {string.Join(" ", missing)} (Meda2 ReCore's fonts have the accents; --mod-check names a character no font has).");
            }

            if (pages.Children.OfType<Border>().Any(b => b.BorderThickness.Left > 1))
            {
                notes.Add("Red: the text did not fit in two lines, so the game waits for A there by itself. Put a | or || where you want the break.");
            }

            warn.Text = string.Join("\n", notes);
        }

        foreach (var (code, file) in _files)
        {
            var box = new TextBox
            {
                Text = file.Get(key) ?? "", AcceptsReturn = false, TextWrapping = TextWrapping.Wrap, FontFamily = Mono, FontSize = 13, MinHeight = 60,
                PlaceholderText = code == "en-US" ? "" : "(empty: en-US shows)",
            };
            box.GotFocus += (_, _) => Preview(box.Text ?? "");
            box.TextChanged += (_, _) => Preview(box.Text ?? "");
            box.LostFocus += (_, _) =>
            {
                file.Set(key, box.Text ?? "");
                if (file.Changed)
                {
                    file.Save();
                    _status($"lang/{code}/messages.txt: {key} saved.");
                }
            };
            panel.Children.Add(new TextBlock { Text = code, FontWeight = FontWeight.Bold, Margin = new Thickness(0, 6, 0, 0) });
            panel.Children.Add(box);
        }

        panel.Children.Add(new TextBlock { Text = "In the game's box (the language you are typing in)", FontWeight = FontWeight.Bold, Margin = new Thickness(0, 10, 0, 0) });
        panel.Children.Add(pages);
        panel.Children.Add(warn);
        var rename = new TextBox { Text = key, Width = 260 };
        var renameButton = new Button { Content = "Rename key" };
        ToolTip.SetTip(renameButton, "In every language and in main.lua's say(\"key\") / ask(\"key\")");
        renameButton.Click += (_, _) => Rename(key, (rename.Text ?? "").Trim());
        var delete = new Button { Content = "Delete key (all languages)" };
        delete.Click += (_, _) =>
        {
            foreach (var f in _files.Values)
            {
                f.Set(key, "");
                f.Save();
            }

            _status($"{key} deleted.");
            _detail.Content = null;
            FillList();
        };
        panel.Children.Add(new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8, Margin = new Thickness(0, 12, 0, 0), Children = { rename, renameButton, delete } });
        _detail.Content = panel;
        Preview(_files.Values.Select(f => f.Get(key)).FirstOrDefault(t => t is not null) ?? "");
    }

    /// <summary>Where main.lua says the key: s:say("key") / s:ask("key"), by line.</summary>
    private List<string> Uses(string key)
    {
        var lua = Path.Combine(ModRoot, "main.lua");
        if (!File.Exists(lua))
        {
            return [];
        }

        var lines = File.ReadAllLines(lua);
        var found = new List<string>();
        var quoted = Regex.Escape(key);
        for (var i = 0; i < lines.Length; i++)
        {
            if (Regex.IsMatch(lines[i], $@"\b(say|ask)\s*\(\s*([""']){quoted}\2"))
            {
                found.Add($"line {i + 1}");
            }
        }

        return found;
    }

    private void Rename(string key, string to)
    {
        if (to == key)
        {
            return;
        }

        if (!ModMessageFile.ValidKey(to) || AllKeys().Contains(to))
        {
            _status(AllKeys().Contains(to) ? $"{to}: that key exists already." : $"\"{to}\": a key has no \" = \" and does not start with #.");
            return;
        }

        foreach (var f in _files.Values)
        {
            f.Rename(key, to);
            f.Save();
        }

        var lua = Path.Combine(ModRoot, "main.lua");
        var n = 0;
        if (File.Exists(lua))
        {
            var text = File.ReadAllText(lua);
            var renamed = Regex.Replace(text, $@"\b(say|ask)(\s*\(\s*)([""']){Regex.Escape(key)}\3", m =>
            {
                n++;
                return $"{m.Groups[1].Value}{m.Groups[2].Value}{m.Groups[3].Value}{to}{m.Groups[3].Value}";
            });
            if (n > 0)
            {
                File.WriteAllText(lua, renamed);
            }
        }

        _status($"{key} → {to}" + (n > 0 ? $" (and {n} in main.lua)" : ""));
        FillList(to);
    }

    private void AddKey()
    {
        var keys = AllKeys();
        var key = "line";
        for (var i = 2; keys.Contains(key); i++)
        {
            key = $"line{i}";
        }

        var en = _files.GetValueOrDefault("en-US") ?? _files.Values.First();
        en.Set(key, "...");
        en.Save();
        _search.Text = "";
        FillList(key);
        _status($"{key}: a new line (rename it to what it says).");
    }

    private async Task AddLanguage()
    {
        var box = new TextBox { Width = 200, PlaceholderText = "es, pt-BR, fr…" };
        var dialog = new Window { Title = "New language", Width = 360, SizeToContent = SizeToContent.Height, WindowStartupLocation = WindowStartupLocation.CenterOwner, CanResize = false };
        var ok = new Button { Content = "Add" };
        ok.Click += (_, _) => dialog.Close(true);
        dialog.Content = new StackPanel { Margin = new Thickness(16), Spacing = 10, Children = { new TextBlock { Text = "The language's code (its folder in lang/):" }, box, ok } };
        if (!await dialog.ShowDialog<bool>(this))
        {
            return;
        }

        var code = (box.Text ?? "").Trim();
        if (code.Length == 0 || code.Any(c => !char.IsAsciiLetterOrDigit(c) && c != '-') || _files.ContainsKey(code))
        {
            _status($"\"{code}\": a code like es, pt-BR or fr that the mod does not have yet.");
            return;
        }

        var path = ModMessageFile.FileOf(ModRoot, code);
        Directory.CreateDirectory(Path.GetDirectoryName(path)!);
        File.WriteAllText(path, $"# The mod's lines in {code}. One line is: key = text\n");
        Load();
        FillList();
        _status($"lang/{code}/messages.txt added.");
    }

    private void SaveAll()
    {
        foreach (var f in _files.Values)
        {
            f.Save();
        }
    }
}
