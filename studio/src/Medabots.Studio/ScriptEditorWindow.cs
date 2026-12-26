using System.Globalization;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Layout;
using Avalonia.Media;
using Medabots.Data.Mods;
using Medabots.Data.Project;
using Medabots.Data.Scripts;
using Medabots.Data.Text;

namespace Medabots.Studio;

/// <summary>
/// The event script of an NPC or trigger, as text (data/scripts/NNNN.evt). The panel on the right edits the command
/// under the cursor field by field (map, facing, steps, flag…), and for a message shows the text box as the game lays
/// it out (its font, 208 px, two lines a page), who speaks, and lets the text be edited or a new message be made.
/// In a Meda2 ReCore mod the same editor writes the mod's events/NNNN.evt (it starts from the game's script); the game's
/// lines are shown as they are, and "message mod, N" is the mod's line N (Database → Lines).
/// </summary>
public sealed class ScriptEditorWindow : Window
{
    private readonly StudioProject _project;
    private readonly int _scriptId;
    private readonly Action _changed;
    private readonly string? _mod;   // a mod's folder: the script is its events/NNNN.evt
    private readonly bool _foreign;  // the mod's events/_opcodes.json is not the Studio's: plain text, the engine checks
    private readonly TextBox _editor;
    private readonly StackPanel _inspector = new() { Spacing = 6 };
    private readonly StackPanel _messageArea = new() { Spacing = 6 };
    private readonly TextBlock _status = new() { TextWrapping = TextWrapping.Wrap, Opacity = 0.85 };
    private readonly AutoCompleteBox _commandPicker;
    private int _shownLine = -1;
    private bool _rewriting;

    // the line the panel edits: where it is in the text, its command, its argument values, its comment
    private int _lineStart, _lineLength;
    private ScriptCommand? _cmd;
    private string[] _args = [];
    private string _comment = "";

    private static readonly string[] Facings = ["up", "down", "left", "right"];
    private static readonly FontFamily Mono = new("Cascadia Mono, Consolas, Courier New, monospace");

    public ScriptEditorWindow() : this(null!, 0, "", () => { })
    {
    }

    public ScriptEditorWindow(StudioProject project, int scriptId, string who, Action changed)
    {
        _project = project;
        _scriptId = scriptId;
        _changed = changed;
        _mod = project?.Mod?.Root;
        _foreign = _mod is not null && !ModEvents.TableIsOurs(_mod);
        Width = 1180;
        Height = 760;
        WindowStartupLocation = WindowStartupLocation.CenterOwner;
        var story = project?.Story;
        var owner = story?.Owner(scriptId);
        Title = $"Event {scriptId} (0x{scriptId:X3}){(string.IsNullOrEmpty(who) ? "" : " — " + who)}" + (_mod is null ? "" : " — mod");
        var modFile = _mod is null ? null : ModEvents.FileOf(_mod, scriptId);
        var modText = _mod is null ? null : _foreign
            ? (File.Exists(modFile) ? File.ReadAllText(modFile!).Replace("\r", "") : null)
            : ModEvents.Read(_mod, scriptId);

        _editor = new TextBox
        {
            AcceptsReturn = true, AcceptsTab = true, TextWrapping = TextWrapping.NoWrap, FontFamily = Mono, FontSize = 13,
            Text = modText ?? story?.ScriptSource(scriptId) ?? "",
        };
        _editor.PropertyChanged += (_, e) =>
        {
            if (!_rewriting && (e.Property == TextBox.CaretIndexProperty || e.Property == TextBox.TextProperty))
            {
                Inspect();
            }
        };

        _commandPicker = new AutoCompleteBox
        {
            Watermark = "Command to insert…", FilterMode = AutoCompleteFilterMode.ContainsOrdinal, MinWidth = 260,
            ItemsSource = ScriptText.Commands.Select(c => c.Name).Order().ToList(),
        };
        var insert = new Button { Content = "Insert" };
        insert.Click += (_, _) => InsertCommand();
        var check = new Button { Content = "Check" };
        check.Click += (_, _) => Assemble();
        var apply = new Button { Content = "Apply" };
        apply.Click += (_, _) => Apply();
        var close = new Button { Content = "Close", IsCancel = true };
        close.Click += (_, _) => Close();

        var top = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 6, Margin = new Thickness(8) };
        top.Children.Add(_commandPicker);
        top.Children.Add(insert);
        if (_mod is not null)
        {
            var back = new Button { Content = "Back to the game's", IsEnabled = modText is not null };
            ToolTip.SetTip(back, $"Deletes events/{scriptId:D4}.evt: the mod plays the game's script {scriptId} again");
            back.Click += (_, _) =>
            {
                ModEvents.Remove(_mod, scriptId);
                _editor.Text = story?.ScriptSource(scriptId) ?? "";
                back.IsEnabled = false;
                _changed();
                _status.Text = $"events/{scriptId:D4}.evt deleted: the game's script {scriptId} plays.";
            };
            top.Children.Add(back);
            top.Children.Add(new TextBlock
            {
                Text = modText is not null ? $"The mod's events/{scriptId:D4}.evt." : $"The game's script {scriptId}: Apply writes it to the mod as events/{scriptId:D4}.evt.",
                VerticalAlignment = VerticalAlignment.Center, Opacity = 0.8, Margin = new Thickness(12, 0, 0, 0),
            });
            if (_foreign)
            {
                top.Children.Add(new TextBlock
                {
                    Text = modText is null
                        ? "The mod's events/_opcodes.json has other names: write this script in them (shown: the game's, in the Studio's names)."
                        : "Names of the mod's events/_opcodes.json: Check and Apply go through Meda2 ReCore's assembler.",
                    Foreground = Brushes.DarkOrange, VerticalAlignment = VerticalAlignment.Center, Margin = new Thickness(12, 0, 0, 0),
                    TextWrapping = TextWrapping.Wrap, MaxWidth = 520,
                });
            }
        }
        else if (owner is not null && owner.Id != scriptId)
        {
            top.Children.Add(new TextBlock
            {
                Text = $"Shares its code with event {owner.Id}: a change applies to both.", VerticalAlignment = VerticalAlignment.Center,
                Foreground = Brushes.DarkOrange, Margin = new Thickness(12, 0, 0, 0),
            });
        }

        var bottom = new DockPanel { Margin = new Thickness(8) };
        var buttons = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 6 };
        buttons.Children.Add(check);
        buttons.Children.Add(apply);
        buttons.Children.Add(close);
        DockPanel.SetDock(buttons, Dock.Right);
        bottom.Children.Add(buttons);
        bottom.Children.Add(_status);

        var right = new Border
        {
            Width = 470, Padding = new Thickness(10), BorderThickness = new Thickness(1, 0, 0, 0), BorderBrush = Brushes.Gray,
            Child = new ScrollViewer { Content = new StackPanel { Spacing = 6, Children = { _inspector, _messageArea } } },
        };

        var root = new DockPanel();
        DockPanel.SetDock(top, Dock.Top);
        DockPanel.SetDock(bottom, Dock.Bottom);
        DockPanel.SetDock(right, Dock.Right);
        root.Children.Add(top);
        root.Children.Add(bottom);
        root.Children.Add(right);
        root.Children.Add(_editor);
        Content = root;
        _status.Text = _foreign ? "The mod's own command names: bank=mod, id=N says the mod's line N."
            : _mod is not null ? $"{owner?.Bytes.Length ?? 0} bytes in the game; a mod's script can have up to {ModEvents.MaxBytes} bytes. \"message mod, N\" says the mod's line N."
            : owner is null ? "" : owner.OriginalLength > 0
            ? $"{owner.Bytes.Length} bytes; room in place: {owner.OriginalLength} bytes."
            : $"{owner.Bytes.Length} bytes; a new event (the build puts it in a new bank).";
        Inspect();
    }

    /// <summary>The cursor on the first "message bank, id" of the script (from Find everywhere).</summary>
    public void GoToMessage(int bank, int id)
    {
        var lines = (_editor.Text ?? "").Split('\n');
        for (var i = 0; i < lines.Length; i++)
        {
            if (Medabots.Data.Project.ProjectSearch.Lines(lines[i]).Any(m => m.Bank == bank && m.Id == id))
            {
                GoToLine(i + 1);
                return;
            }
        }
    }

    /// <summary>The cursor at the start of a line (from 1).</summary>
    public void GoToLine(int line)
    {
        var text = _editor.Text ?? "";
        var at = 0;
        for (var i = 1; i < line && at >= 0; i++)
        {
            at = text.IndexOf('\n', at) is var n and >= 0 ? n + 1 : -1;
        }

        if (at >= 0)
        {
            Avalonia.Threading.Dispatcher.UIThread.Post(() =>
            {
                _editor.Focus();
                _editor.CaretIndex = text.Length;
                _editor.CaretIndex = at;
            }, Avalonia.Threading.DispatcherPriority.Background);
        }
    }

    // ---- the line under the cursor ----

    private void Inspect()
    {
        var text = _editor.Text ?? "";
        var caret = Math.Clamp(_editor.CaretIndex, 0, text.Length);
        var start = caret == 0 ? 0 : text.LastIndexOf('\n', caret - 1) + 1;
        var end = text.IndexOf('\n', caret);
        end = end < 0 ? text.Length : end;
        var line = text[start..end];
        var key = HashCode.Combine(start, line);
        if (key == _shownLine)
        {
            return;
        }

        _shownLine = key;
        (_lineStart, _lineLength) = (start, end - start);
        _inspector.Children.Clear();
        _messageArea.Children.Clear();
        _cmd = null;
        var semi = line.IndexOf(';');
        _comment = semi >= 0 ? line[semi..] : "";
        var code = (semi >= 0 ? line[..semi] : line).Trim();
        if (code.Length == 0 || code.EndsWith(':') || code.StartsWith('.'))
        {
            Header(code.EndsWith(':') ? $"Label {code[..^1]}" : code.StartsWith('.') ? "Raw bytes" : "Event script");
            Note("Put the cursor on a command to edit its arguments here. Branches name a label (@L_0012); labels end " +
                 "with ':'. 'message <bank>, <id>' shows the text box as the game draws it.");
            return;
        }

        var space = code.IndexOf(' ');
        var name = space < 0 ? code : code[..space];
        string[] args = space < 0 ? [] : code[(space + 1)..].Split(',', StringSplitOptions.TrimEntries | StringSplitOptions.RemoveEmptyEntries);
        if (ScriptText.ByName(name) is not { } cmd)
        {
            Header(name);
            Note("Unknown command.");
            return;
        }

        Header(cmd.Name);
        Note($"Opcode 0x{cmd.Op:X2}, {cmd.Size} argument byte(s){(cmd.Kind is { } k ? $", {k}" : "")}.");
        if (cmd.Args is not { } spec)
        {
            if (cmd.Size > 0)
            {
                Note("Arguments: raw bytes (not named yet); edit them in the text.");
            }

            return;
        }

        _cmd = cmd;
        _args = Enumerable.Range(0, spec.Count).Select(i => i < args.Length ? args[i] : Default(spec[i])).ToArray();
        var grid = new Grid { ColumnDefinitions = new ColumnDefinitions("90,*"), RowSpacing = 6, ColumnSpacing = 8 };
        for (var i = 0; i < spec.Count; i++)
        {
            grid.RowDefinitions.Add(new RowDefinition(GridLength.Auto));
            var label = new TextBlock { Text = spec[i].Name, FontWeight = FontWeight.SemiBold, VerticalAlignment = VerticalAlignment.Center };
            var field = FieldFor(i, spec[i]);
            Grid.SetRow(label, i);
            Grid.SetRow(field, i);
            Grid.SetColumn(field, 1);
            grid.Children.Add(label);
            grid.Children.Add(field);
        }

        _inspector.Children.Add(grid);
        RefreshMessage();
    }

    private static string Default(ScriptArg a) => a.Kind switch { "label" => "@L_END", "text_bank" => "2", "walk" => "0x11", _ => "0" };

    private static int? Int(string s) =>
        s.StartsWith("0x", StringComparison.OrdinalIgnoreCase) && int.TryParse(s[2..], NumberStyles.HexNumber, CultureInfo.InvariantCulture, out var h) ? h
        : int.TryParse(s, NumberStyles.Integer, CultureInfo.InvariantCulture, out var v) ? v : null;

    /// <summary>A field for one argument; a change rewrites the line in the text.</summary>
    private Control FieldFor(int k, ScriptArg a)
    {
        var v = Int(_args[k]) ?? 0;
        switch (a.Kind)
        {
            case "area":
                var maps = new ComboBox
                {
                    ItemsSource = _project.Areas.Areas.Select(x => $"{x.Id:D3}  {x.Title ?? x.Name}").ToList(),
                    SelectedIndex = v < _project.Areas.Areas.Count ? v : -1, HorizontalAlignment = HorizontalAlignment.Stretch,
                };
                maps.SelectionChanged += (_, _) => { if (maps.SelectedIndex >= 0) { SetArg(k, maps.SelectedIndex.ToString(CultureInfo.InvariantCulture)); } };
                return maps;
            case "facing":
                var face = new ComboBox { ItemsSource = Facings, SelectedIndex = v < 4 ? v : -1 };
                face.SelectionChanged += (_, _) => { if (face.SelectedIndex >= 0) { SetArg(k, face.SelectedIndex.ToString(CultureInfo.InvariantCulture)); } };
                return face;
            case "walk":
                var dir = new ComboBox { ItemsSource = Facings.Append("stop").ToList(), SelectedIndex = v == 0xFF ? 4 : Math.Min(v >> 4, 4) };
                var steps = Number(v == 0xFF ? 0 : v & 0xF, 0, 15);
                void Walk()
                {
                    var w = dir.SelectedIndex == 4 ? 0xFF : dir.SelectedIndex << 4 | (int)(steps.Value ?? 0);
                    steps.IsEnabled = dir.SelectedIndex != 4;
                    SetArg(k, $"0x{w:X2}");
                }

                dir.SelectionChanged += (_, _) => Walk();
                steps.ValueChanged += (_, _) => Walk();
                var row = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 6 };
                row.Children.Add(dir);
                row.Children.Add(steps);
                row.Children.Add(new TextBlock { Text = "steps", VerticalAlignment = VerticalAlignment.Center });
                return row;
            case "label":
                var labels = (_editor.Text ?? "").Split('\n').Select(l => l.Trim()).Where(l => l.EndsWith(':') && !l.StartsWith(';'))
                    .Select(l => "@" + l[..^1]).ToList();
                if (!labels.Contains(_args[k]))
                {
                    labels.Insert(0, _args[k]);
                }

                var to = new ComboBox { ItemsSource = labels, SelectedItem = _args[k] };
                to.SelectionChanged += (_, _) => { if (to.SelectedItem is string s) { SetArg(k, s); } };
                return to;
            case "message":
                var bank = Int(_args[Array.FindIndex(_cmd!.Args!.ToArray(), x => x.Kind == "text_bank") is var bi and >= 0 ? bi : 0]) ?? 2;
                var count = _project.Story.MessageCount(bank);
                var id = Number(v, 0, Math.Max(0, count - 1));
                id.ValueChanged += (_, _) => SetArg(k, ((int)(id.Value ?? 0)).ToString(CultureInfo.InvariantCulture));
                var make = new Button { Content = "New message", Margin = new Thickness(6, 0, 0, 0) };
                make.Click += (_, _) =>
                {
                    var b = Int(_args[0]) ?? 2;
                    var nid = _project.Story.AddMessage(b, "...");
                    _changed();
                    id.Maximum = nid;
                    id.Value = nid;
                    _status.Text = $"New message {b}, {nid} (bank file data/text/bank_{b - 2:D2}.txt): write its text below.";
                };
                var mrow = new StackPanel { Orientation = Orientation.Horizontal };
                mrow.Children.Add(id);
                if (_mod is null)
                {
                    mrow.Children.Add(make);
                }

                mrow.Children.Add(new TextBlock { Text = $"  of {count}", VerticalAlignment = VerticalAlignment.Center, Opacity = 0.7 });
                return mrow;
            default:
                var max = a.Bytes == 2 ? 0xFFFF : 0xFF;
                var num = Number(v, 0, max);
                num.ValueChanged += (_, _) => SetArg(k, ((int)(num.Value ?? 0)).ToString(CultureInfo.InvariantCulture));
                var hint = new TextBlock { Text = Explain(a.Kind, v), Opacity = 0.7, VerticalAlignment = VerticalAlignment.Center, Margin = new Thickness(8, 0, 0, 0) };
                num.ValueChanged += (_, _) => hint.Text = Explain(a.Kind, (int)(num.Value ?? 0));
                var drow = new StackPanel { Orientation = Orientation.Horizontal };
                drow.Children.Add(num);
                drow.Children.Add(hint);
                return drow;
        }
    }

    private static NumericUpDown Number(int value, int min, int max) => new()
    {
        Minimum = min, Maximum = max, Value = Math.Clamp(value, min, max), Increment = 1, FormatString = "0", MinWidth = 130,
    };

    private string Explain(string kind, int v) => kind switch
    {
        "text_bank" => v >= 2 ? $"bank {v - 2} (data/text/bank_{v - 2:D2}.txt)" : "the system texts",
        "actor" => $"actor {v & 0xF}{((v & 0xF0) != 0 ? " + flags" : "")}",
        "flag" => $"event flag 0x{v:X3}",
        "counter" => $"event counter 0x{v:X3}",
        "object" => $"event 0x{v:X3} of the map",
        "frames" => $"{v / 60.0:0.##} s",
        "money" => $"{v * 10} money",
        "x" or "y" => "tiles of 16 px",
        _ => "",
    };

    /// <summary>Writes the panel's values back into the line (the comment stays).</summary>
    private void SetArg(int k, string value)
    {
        if (_cmd is null || _args[k] == value)
        {
            return;
        }

        _args[k] = value;
        var text = _editor.Text ?? "";
        var old = text.Substring(_lineStart, _lineLength);
        var indent = old[..(old.Length - old.TrimStart().Length)];
        var line = indent + _cmd.Name + (_args.Length > 0 ? " " + string.Join(", ", _args) : "") + (_comment.Length > 0 ? " " + _comment : "");
        _rewriting = true;
        try
        {
            _editor.Text = text[.._lineStart] + line + text[(_lineStart + _lineLength)..];
            _editor.CaretIndex = _lineStart + line.Length;
        }
        finally
        {
            _rewriting = false;
        }

        _lineLength = line.Length;
        _shownLine = HashCode.Combine(_lineStart, line);
        if (_cmd.Args![k].Kind is "message" or "text_bank")
        {
            RefreshMessage();
        }
    }

    // ---- the message of the line ----

    private void RefreshMessage()
    {
        _messageArea.Children.Clear();
        if (_mod is not null && _cmd is { Name: "message" or "skip_message" } && _args.Length == 2 && ModEvents.IsModBank(_args[0]) && Int(_args[1]) is { } line)
        {
            ModLine(line);
            return;
        }

        if (_cmd is not { Name: "message" or "skip_message" } || Int(_args[0]) is not { } bank || Int(_args[1]) is not { } id)
        {
            return;
        }

        var story = _project.Story;
        if (story.Message(bank, id) is not { } text)
        {
            Note(_messageArea, $"Message {bank}, {id} does not exist.");
            return;
        }

        _messageArea.Children.Add(new Separator { Margin = new Thickness(0, 6) });
        _messageArea.Children.Add(new TextBlock { Text = $"Message {bank}, {id}", FontSize = 16, FontWeight = FontWeight.SemiBold });
        var speakers = new StackPanel();
        var pages = new StackPanel { Spacing = 4 };
        var box = new TextBox { Text = text, AcceptsReturn = true, TextWrapping = TextWrapping.Wrap, MinHeight = 120, FontFamily = Mono, FontSize = 12 };
        var result = new TextBlock { TextWrapping = TextWrapping.Wrap, Opacity = 0.85 };

        void Preview()
        {
            speakers.Children.Clear();
            foreach (var who in Speakers(box.Text ?? ""))
            {
                Note(speakers, who);
            }

            pages.Children.Clear();
            byte[] bytes;
            try
            {
                bytes = TextCodec.Encode(box.Text ?? "", "message");
                result.Text = "";
            }
            catch (FormatException e)
            {
                result.Text = e.Message;
                return;
            }

            if (_project.Font is not { } font)
            {
                return;
            }

            var laid = MessageLayout.Layout(bytes, font);
            foreach (var page in laid)
            {
                var image = new Image
                {
                    Source = MainWindow.ToBitmapAlpha(MessageLayout.Render(page, font)), Width = MessageLayout.BoxWidth * 2,
                    Height = MessageLayout.LineHeight * MessageLayout.Lines * 2, Stretch = Stretch.Fill, HorizontalAlignment = HorizontalAlignment.Left,
                };
                RenderOptions.SetBitmapInterpolationMode(image, Avalonia.Media.Imaging.BitmapInterpolationMode.None);
                pages.Children.Add(new Border { BorderBrush = page.Overflow ? Brushes.OrangeRed : Brushes.Gray, BorderThickness = new Thickness(page.Overflow ? 2 : 1), Child = image, HorizontalAlignment = HorizontalAlignment.Left });
            }

            if (laid.Any(p => p.Overflow))
            {
                result.Text = "Red: the text did not fit in two lines, so the game waits for A there by itself. Add a <page> or a line break where you want it.";
            }
        }

        box.TextChanged += (_, _) => Preview();
        if (_mod is not null)
        {
            box.IsReadOnly = true;
            _messageArea.Children.Add(speakers);
            _messageArea.Children.Add(pages);
            _messageArea.Children.Add(box);
            _messageArea.Children.Add(result);
            Note(_messageArea, "A line of the game: the mod uses it as it is. A line of its own: \"message mod, N\" (N a number key of Database → Lines).");
            Preview();
            return;
        }

        var apply = new Button { Content = "Apply text" };
        apply.Click += (_, _) =>
        {
            try
            {
                story.SetMessage(bank, id, box.Text ?? "");
                _changed();
                result.Text = "Applied. Save writes data/text; the build puts it in the ROM (moved to free space if it grew).";
            }
            catch (FormatException e)
            {
                result.Text = e.Message;
            }
        };
        _messageArea.Children.Add(speakers);
        _messageArea.Children.Add(pages);
        _messageArea.Children.Add(box);
        _messageArea.Children.Add(apply);
        _messageArea.Children.Add(result);
        Note(_messageArea, "Codes: a line break is a new line; <page> waits for A and clears the box; <portrait side who expression> " +
                           "shows a face (side 0 right, 1 left; who 0 = the player); <var 0> is the player's name; <wait n>, <pause n>.");
        Preview();
    }

    /// <summary>A mod's line N (lang/en-US/messages.txt, key N) as the game's box shows it.</summary>
    private void ModLine(int key)
    {
        _messageArea.Children.Add(new Separator { Margin = new Thickness(0, 6) });
        _messageArea.Children.Add(new TextBlock { Text = $"The mod's line {key}", FontSize = 16, FontWeight = FontWeight.SemiBold });
        var file = ModMessageFile.Load(ModMessageFile.FileOf(_mod!, "en-US"));
        if (file.Get(key.ToString(CultureInfo.InvariantCulture)) is not { } text)
        {
            Note(_messageArea, $"lang/en-US/messages.txt has no key {key}: add it in Database → Lines (mod).");
            return;
        }

        _messageArea.Children.Add(new TextBox { Text = text, IsReadOnly = true, TextWrapping = TextWrapping.Wrap, FontFamily = Mono, FontSize = 12 });
        if (_project.Font is { } font)
        {
            foreach (var page in MessageLayout.Layout(ModMessageFile.ToGame(text, out _), font))
            {
                var image = new Image
                {
                    Source = MainWindow.ToBitmapAlpha(MessageLayout.Render(page, font)), Width = MessageLayout.BoxWidth * 2,
                    Height = MessageLayout.LineHeight * MessageLayout.Lines * 2, Stretch = Stretch.Fill, HorizontalAlignment = HorizontalAlignment.Left,
                };
                RenderOptions.SetBitmapInterpolationMode(image, Avalonia.Media.Imaging.BitmapInterpolationMode.None);
                _messageArea.Children.Add(new Border { BorderBrush = Brushes.Gray, BorderThickness = new Thickness(1), Child = image, HorizontalAlignment = HorizontalAlignment.Left });
            }
        }

        Note(_messageArea, "en-US; the other languages and edits: Database → Lines (mod).");
    }

    /// <summary>Who speaks in the message, from its &lt;portrait&gt; codes (the portrait set is the character).</summary>
    private IEnumerable<string> Speakers(string text)
    {
        var seen = new HashSet<string>();
        var i = 0;
        while ((i = text.IndexOf("<portrait ", i, StringComparison.Ordinal)) >= 0)
        {
            var end = text.IndexOf('>', i);
            if (end < 0)
            {
                yield break;
            }

            var parts = text[(i + 10)..end].Split(' ', StringSplitOptions.RemoveEmptyEntries);
            i = end;
            if (parts.Length < 3 || Int(parts[1]) is not { } set)
            {
                continue;
            }

            var name = set == 255 ? "nobody (face hidden)" : set == 0 ? _project.Sprites?.Name(0) ?? "the player"
                : _project.Sprites?.Name(set) ?? $"character {set}";
            var line = $"Speaks: {name}{(set is not 255 ? $" (set {set}, {(parts[0] == "1" ? "left" : "right")}, face {parts[2]})" : "")}";
            if (seen.Add(line))
            {
                yield return line;
            }
        }
    }

    private void Header(string text) =>
        _inspector.Children.Add(new TextBlock { Text = text, FontSize = 16, FontWeight = FontWeight.SemiBold });

    private void Note(string text) => Note(_inspector, text);

    private static void Note(Panel panel, string text) =>
        panel.Children.Add(new TextBlock { Text = text, TextWrapping = TextWrapping.Wrap, Opacity = 0.8 });

    // ---- editing ----

    private void InsertCommand()
    {
        if (ScriptText.ByName(_commandPicker.Text?.Trim() ?? "") is not { } cmd)
        {
            _status.Text = "Pick a command from the list.";
            return;
        }

        IEnumerable<string> args = cmd.Args is { } spec ? spec.Select(Default)
            : cmd.Kind == "switch" ? new[] { "@L_A", "@L_B" }
            : Enumerable.Repeat("0", cmd.Size);
        var line = cmd.Name + (args.Any() ? " " + string.Join(", ", args) : "");
        var text = _editor.Text ?? "";
        var caret = Math.Clamp(_editor.CaretIndex, 0, text.Length);
        var at = caret == 0 ? 0 : text.LastIndexOf('\n', caret - 1) + 1;
        _editor.Text = text[..at] + line + "\n" + text[at..];
        _editor.CaretIndex = at + line.Length;
        _editor.Focus();
        _status.Text = $"Inserted '{cmd.Name}': set its arguments in the panel on the right.";
    }

    private byte[]? Assemble()
    {
        try
        {
            if (_foreign)
            {
                var (ok, said) = ModEvents.EngineCheck(StudioSettings.Load().NativeExe, _mod!, _scriptId, _editor.Text ?? "");
                _status.Text = said;
                return ok ? [] : null;
            }

            if (_mod is not null)
            {
                var b = ModEvents.Assemble(_editor.Text ?? "", _scriptId);
                _status.Text = $"OK: {b.Length} bytes (up to {ModEvents.MaxBytes}).";
                return b;
            }

            var bytes = ScriptText.Assemble(_editor.Text ?? "", $"event {_scriptId}");
            var room = _project.Story.Owner(_scriptId).OriginalLength;
            _status.Text = $"OK: {bytes.Length} bytes" + (room == 0 ? " (a new event: it goes to a new bank)."
                : bytes.Length <= room ? $" (fits in its place, {room} bytes)."
                : $" (more than the {room} bytes it had: the build moves it to a new bank).");
            return bytes;
        }
        catch (FormatException e)
        {
            _status.Text = e.Message;
            return null;
        }
    }

    private void Apply()
    {
        if (Assemble() is null)
        {
            return;
        }

        if (_mod is not null)
        {
            try
            {
                if (_foreign)
                {
                    File.WriteAllText(ModEvents.FileOf(_mod, _scriptId), (_editor.Text ?? "").Replace("\r", "").TrimEnd('\n') + "\n");
                    _changed();
                    _status.Text += $" Written: events/{_scriptId:D4}.evt.";
                    return;
                }

                ModEvents.Save(_mod, _scriptId, _editor.Text ?? "");
                _changed();
                _status.Text += $" Written: events/{_scriptId:D4}.evt (and events/_opcodes.json, the Studio's command table).";
            }
            catch (Exception e) when (e is FormatException or InvalidOperationException or IOException)
            {
                _status.Text = e.Message;
            }

            return;
        }

        _project.Story.SetScript(_scriptId, _editor.Text ?? "");
        _changed();
        _status.Text += " Applied: Save writes data/scripts.";
    }
}
