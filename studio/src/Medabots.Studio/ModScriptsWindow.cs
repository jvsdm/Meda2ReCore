using System.Diagnostics;
using System.Globalization;
using System.Text;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Input;
using Avalonia.Layout;
using Avalonia.Media;
using Medabots.Data.Mods;
using Medabots.Data.Project;

namespace Medabots.Studio;

/// <summary>
/// A Meda2 ReCore mod's story: the game's map scripts it replaces (events/NNNN.evt, opened in the script editor, which
/// starts from the game's script) and its scenes in Lua (main.lua: the scenes it replaces, the calls of the scene API,
/// the game's script of a scene beside it with its lines as s:say_game, and Meda2 ReCore's check that goes to the line
/// of the error).
/// </summary>
public sealed class ModScriptsWindow : Window
{
    private static readonly FontFamily Mono = new("Cascadia Mono, Consolas, Courier New, monospace");

    private readonly StudioProject _project;
    private readonly StudioSettings _settings;
    private readonly Action<string> _status;
    private readonly string _root;
    private readonly ListBox _scripts = new();
    private readonly ListBox _scenes = new();
    private readonly TextBox _lua = new()
    {
        AcceptsReturn = true, AcceptsTab = true, TextWrapping = TextWrapping.NoWrap, FontFamily = Mono, FontSize = 13,
    };
    private readonly TextBox _game = new() { IsReadOnly = true, TextWrapping = TextWrapping.NoWrap, FontFamily = Mono, FontSize = 12 };
    private readonly TextBlock _gameTitle = new() { FontWeight = FontWeight.SemiBold };
    private readonly TextBlock _luaStatus = new() { TextWrapping = TextWrapping.Wrap, Opacity = 0.9 };
    private bool _dirty, _loading;

    public ModScriptsWindow() : this(null!, new StudioSettings(), _ => { })
    {
    }

    public ModScriptsWindow(StudioProject project, StudioSettings settings, Action<string> status)
    {
        _project = project;
        _settings = settings;
        _status = status;
        _root = project?.Mod?.Root ?? "";
        Title = $"Scenes and scripts (mod) — {project?.Mod?.Name}";
        Width = 1280;
        Height = 820;
        WindowStartupLocation = WindowStartupLocation.CenterOwner;

        Content = new TabControl
        {
            Margin = new Thickness(6),
            ItemsSource = new[]
            {
                new TabItem { Header = "Scenes in Lua (main.lua)", Content = LuaTab() },
                new TabItem { Header = "Map scripts (events/)", Content = ScriptsTab() },
            },
        };
        Closing += (_, _) =>
        {
            if (_dirty)
            {
                SaveLua();
            }
        };
        if (project is not null)
        {
            LoadLua();
            FillScripts();
        }
    }

    // ---- map scripts ----

    private Control ScriptsTab()
    {
        var count = _project?.Story.Scripts.Scripts.Count ?? 1;
        var id = new NumericUpDown { Minimum = 0, Maximum = count - 1, Value = 205, FormatString = "0", Width = 140 };
        var open = new Button { Content = "Open script…" };
        open.Click += (_, _) => OpenScript((int)(id.Value ?? 0));
        _scripts.DoubleTapped += (_, _) => OpenSelected();
        _scripts.AddHandler(KeyDownEvent, (_, e) =>
        {
            if (e.Key == Key.Enter)
            {
                OpenSelected();
                e.Handled = true;
            }
        }, Avalonia.Interactivity.RoutingStrategies.Tunnel);

        var top = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8, Margin = new Thickness(0, 0, 0, 8) };
        top.Children.Add(new TextBlock { Text = "Script of the game", VerticalAlignment = VerticalAlignment.Center });
        top.Children.Add(id);
        top.Children.Add(open);
        top.Children.Add(new TextBlock
        {
            Text = $"0-{count - 1}: what an NPC, a step or a door runs (the Events mode, Ctrl+3, shows each one's). The mod's copy plays while a save of its rulesets is open.",
            VerticalAlignment = VerticalAlignment.Center, Opacity = 0.75, TextWrapping = TextWrapping.Wrap, MaxWidth = 760,
        });

        var dock = new DockPanel();
        DockPanel.SetDock(top, Dock.Top);
        dock.Children.Add(top);
        var note = new TextBlock { Opacity = 0.75, Margin = new Thickness(0, 6, 0, 0), TextWrapping = TextWrapping.Wrap };
        if (_project is not null)
        {
            note.Text = ModEvents.TableIsOurs(_root)
                ? "The mod's scripts are in the Studio's command names (events/_opcodes.json is the Studio's)."
                : "events/_opcodes.json is the mod's own table: the editor keeps its names and Meda2 ReCore's assembler checks them.";
        }

        DockPanel.SetDock(note, Dock.Bottom);
        dock.Children.Add(note);
        dock.Children.Add(_scripts);
        return dock;
    }

    private void FillScripts()
    {
        var items = new List<string>();
        foreach (var n in ModEvents.Ids(_root))
        {
            var lines = File.ReadAllLines(ModEvents.FileOf(_root, n)).Count(l => l.Trim().Length > 0 && !l.TrimStart().StartsWith(';'));
            var scene = ModLua.Scenes(_lua.Text ?? "").Any(s => s.Id == n) ? "   (main.lua replaces it too: the Lua plays)" : "";
            items.Add($"{n:D4}   events/{n:D4}.evt, {lines} lines{scene}");
        }

        _scripts.ItemsSource = items.Count > 0 ? items : ["(the mod replaces no script: open one by its id above)"];
    }

    private void OpenSelected()
    {
        if (_scripts.SelectedItem is string s && int.TryParse(s[..4], NumberStyles.Integer, CultureInfo.InvariantCulture, out var n))
        {
            OpenScript(n);
        }
    }

    private void OpenScript(int id)
    {
        var w = new ScriptEditorWindow(_project, id, "", () =>
        {
            FillScripts();
            _status($"Script {id} of the mod changed (events/{id:D4}.evt).");
        });
        w.Closed += (_, _) => FillScripts();
        w.Show(this);
    }

    // ---- scenes in Lua ----

    private Control LuaTab()
    {
        var calls = new ComboBox { ItemsSource = ModLua.Calls.Select(c => c.Label).ToList(), SelectedIndex = 0, MinWidth = 220 };
        var insert = new Button { Content = "Insert" };
        ToolTip.SetTip(insert, "Puts the call on a new line under the cursor (the scene API of docs/MODS.md)");
        insert.Click += (_, _) => InsertCall(ModLua.Calls[Math.Max(0, calls.SelectedIndex)].Code);
        var save = new Button { Content = "Save" };
        save.Click += (_, _) => SaveLua();
        var check = new Button { Content = "Check with Meda2 ReCore" };
        check.Click += async (_, _) => await CheckLua();
        var lines = new Button { Content = "Lines…" };
        ToolTip.SetTip(lines, "The mod's lines (lang/<code>/messages.txt), the keys s:say takes");
        lines.Click += (_, _) => new ModMessagesWindow(_project, _status).Show(this);

        var top = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 6, Margin = new Thickness(0, 0, 0, 6) };
        top.Children.Add(calls);
        top.Children.Add(insert);
        top.Children.Add(new Border { Width = 16 });
        top.Children.Add(save);
        top.Children.Add(check);
        top.Children.Add(lines);

        var sceneId = new NumericUpDown { Minimum = 0, Maximum = 65535, Value = 205, FormatString = "0", Width = 130 };
        var add = new Button { Content = "+ Scene" };
        ToolTip.SetTip(add, "mod.scenes:replace(id, function(s) ... end): the mod's scene plays in place of the game's script id");
        add.Click += (_, _) => AddScene((int)(sceneId.Value ?? 0));
        var addRow = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 6, Margin = new Thickness(0, 6, 0, 0) };
        addRow.Children.Add(sceneId);
        addRow.Children.Add(add);
        _scenes.SelectionChanged += (_, _) => SceneSelected();
        var left = new DockPanel { Width = 230, Margin = new Thickness(0, 0, 6, 0) };
        var leftTitle = new TextBlock { Text = "Scenes it replaces", FontWeight = FontWeight.SemiBold, Margin = new Thickness(0, 0, 0, 4) };
        DockPanel.SetDock(leftTitle, Dock.Top);
        DockPanel.SetDock(addRow, Dock.Bottom);
        left.Children.Add(leftTitle);
        left.Children.Add(addRow);
        left.Children.Add(_scenes);

        var right = new DockPanel { Width = 430, Margin = new Thickness(6, 0, 0, 0) };
        var rightNote = new TextBlock
        {
            Text = "The game's script, for reference: its lines written as s:say_game(bank, id), the call that says them.",
            Opacity = 0.75, TextWrapping = TextWrapping.Wrap, Margin = new Thickness(0, 4, 0, 0),
        };
        DockPanel.SetDock(_gameTitle, Dock.Top);
        DockPanel.SetDock(rightNote, Dock.Bottom);
        right.Children.Add(_gameTitle);
        right.Children.Add(rightNote);
        right.Children.Add(_game);

        _lua.TextChanged += (_, _) =>
        {
            if (_loading)
            {
                return;
            }

            _dirty = true;
            FillScenes();
        };
        _lua.PropertyChanged += (_, e) =>
        {
            if (e.Property == TextBox.CaretIndexProperty)
            {
                ShowCaretLine();
            }
        };

        var dock = new DockPanel();
        DockPanel.SetDock(top, Dock.Top);
        DockPanel.SetDock(_luaStatus, Dock.Bottom);
        DockPanel.SetDock(left, Dock.Left);
        DockPanel.SetDock(right, Dock.Right);
        dock.Children.Add(top);
        dock.Children.Add(_luaStatus);
        dock.Children.Add(left);
        dock.Children.Add(right);
        dock.Children.Add(_lua);
        return dock;
    }

    private void LoadLua()
    {
        var path = ModLua.FileOf(_root);
        _loading = true;
        _lua.Text = File.Exists(path) ? File.ReadAllText(path).Replace("\r", "") : ModLua.Template;
        _loading = false;
        _dirty = false;
        FillScenes();
        _luaStatus.Text = File.Exists(path)
            ? "main.lua: Save writes it; Check asks Meda2 ReCore (and the Studio looks for calls the scene API does not have)."
            : "The mod has no main.lua yet: + Scene starts one (Save writes it and sets \"api\": 2 in manifest.json).";
    }

    private void FillScenes()
    {
        var keep = _scenes.SelectedItem as string;
        _scenes.ItemsSource = ModLua.Scenes(_lua.Text ?? "").Select(s => $"{s.Id}   line {s.Line}   {SceneName(s.Id)}").ToList();
        _scenes.SelectedItem = keep;
    }

    private string SceneName(int id) =>
        _project is null || id >= _project.Story.Scripts.Scripts.Count ? "(not a game script)" : FirstLine(id) is { } t ? "“" + t + "”" : "";

    /// <summary>The first line the game's script says, short, to tell scenes apart.</summary>
    private string? FirstLine(int id)
    {
        foreach (var (bank, msg) in Messages(_project.Story.ScriptSource(id)))
        {
            if (_project.Story.Message(bank, msg) is { } text)
            {
                var t = System.Text.RegularExpressions.Regex.Replace(text, "<[^>]*>", " ").Replace('\n', ' ').Trim();
                t = System.Text.RegularExpressions.Regex.Replace(t, @"\s+", " ");
                return t.Length > 28 ? t[..28] + "…" : t;
            }
        }

        return null;
    }

    /// <summary>The lines a script says: (bank byte, id) of each "message b, id" / "skip_message b, id".</summary>
    private static IEnumerable<(int Bank, int Id)> Messages(string source)
    {
        foreach (var line in source.Split('\n'))
        {
            var t = line.Trim();
            var at = t.StartsWith("message ", StringComparison.Ordinal) ? 8 : t.StartsWith("skip_message ", StringComparison.Ordinal) ? 13 : -1;
            if (at < 0)
            {
                continue;
            }

            var a = t[at..].Split(';')[0].Split(',', StringSplitOptions.TrimEntries);
            if (a.Length == 2 && int.TryParse(a[0], out var b) && int.TryParse(a[1], out var m))
            {
                yield return (b, m);
            }
        }
    }

    private void SceneSelected()
    {
        if (_scenes.SelectedItem is not string s || !int.TryParse(s.Split(' ')[0], out var id))
        {
            return;
        }

        var line = ModLua.Scenes(_lua.Text ?? "").FirstOrDefault(x => x.Id == id).Line;
        GoToLine(line);
        ShowGame(id);
    }

    private void ShowCaretLine()
    {
        var text = _lua.Text ?? "";
        var caret = Math.Clamp(_lua.CaretIndex, 0, text.Length);
        var line = text[..caret].Count(c => c == '\n') + 1;
        var scene = ModLua.Scenes(text).LastOrDefault(x => x.Line <= line);
        if (scene.Line > 0)
        {
            ShowGame(scene.Id);
        }
    }

    private int _shownGame = -1;

    /// <summary>The game's script id beside the editor, each line it says followed by its text.</summary>
    private void ShowGame(int id)
    {
        if (_project is null || id == _shownGame)
        {
            return;
        }

        _shownGame = id;
        var story = _project.Story;
        if (id >= story.Scripts.Scripts.Count)
        {
            _gameTitle.Text = $"Script {id}: past the game's last ({story.Scripts.Scripts.Count - 1})";
            _game.Text = "";
            return;
        }

        _gameTitle.Text = $"The game's script {id}" + (File.Exists(ModEvents.FileOf(_root, id)) ? $" (the mod also has events/{id:D4}.evt)" : "");
        var sb = new StringBuilder();
        foreach (var line in story.ScriptSource(id).Split('\n'))
        {
            sb.Append(line).Append('\n');
            foreach (var (b, m) in Messages(line))
            {
                var text = System.Text.RegularExpressions.Regex.Replace(story.Message(b, m) ?? "?", "<[^>]*>", " ").Replace("\n", " ");
                sb.Append($"    -- s:say_game({b - 2}, {m})  “{System.Text.RegularExpressions.Regex.Replace(text, @"\s+", " ").Trim()}”\n");
            }
        }

        _game.Text = sb.ToString();
    }

    /// <summary>The Lua tab at a line of main.lua (from Find everywhere).</summary>
    public void ShowLuaLine(int line)
    {
        if (Content is TabControl tabs)
        {
            tabs.SelectedIndex = 0;
        }

        Avalonia.Threading.Dispatcher.UIThread.Post(() => GoToLine(line), Avalonia.Threading.DispatcherPriority.Background);
    }

    private void GoToLine(int line)
    {
        var text = _lua.Text ?? "";
        var at = 0;
        for (var i = 1; i < line && at >= 0; i++)
        {
            at = text.IndexOf('\n', at) is var n and >= 0 ? n + 1 : -1;
        }

        if (at < 0)
        {
            return;
        }

        _lua.Focus();
        _lua.CaretIndex = text.Length;   // past the line first, so the box scrolls it into view
        _lua.CaretIndex = at;
    }

    private void InsertCall(string code)
    {
        var text = _lua.Text ?? "";
        var caret = Math.Clamp(_lua.CaretIndex, 0, text.Length);
        var lineStart = caret == 0 ? 0 : text.LastIndexOf('\n', caret - 1) + 1;
        var lineEnd = text.IndexOf('\n', caret) is var e and >= 0 ? e : text.Length;
        var current = text[lineStart..lineEnd];
        var indent = new string(' ', current.Length - current.TrimStart().Length);
        var block = string.Join('\n', code.Split('\n').Select(l => indent + l));
        string result;
        int newCaret;
        if (current.Trim().Length == 0)
        {
            result = text[..lineStart] + block + text[lineEnd..];
            newCaret = lineStart + block.Length;
        }
        else
        {
            result = text[..lineEnd] + "\n" + block + text[lineEnd..];
            newCaret = lineEnd + 1 + block.Length;
        }

        _lua.Text = result;
        _lua.CaretIndex = newCaret;
        _lua.Focus();
    }

    private void AddScene(int id)
    {
        if (ModLua.Scenes(_lua.Text ?? "").Any(s => s.Id == id))
        {
            _luaStatus.Text = $"main.lua already replaces scene {id}.";
            return;
        }

        try
        {
            var (text, line) = ModLua.AddScene(_lua.Text ?? "", id);
            _lua.Text = text;
            FillScenes();
            GoToLine(line);
            _lua.CaretIndex += 4;
            ShowGame(id);
            _luaStatus.Text = $"Scene {id} added: write its calls (Insert), Save, then Check.";
        }
        catch (FormatException e)
        {
            _luaStatus.Text = e.Message;
        }
    }

    private void SaveLua()
    {
        if (_project is null)
        {
            return;
        }

        File.WriteAllText(ModLua.FileOf(_root), (_lua.Text ?? "").Replace("\r", ""));
        _dirty = false;
        _luaStatus.ClearValue(TextBlock.ForegroundProperty);
        var api = ModLua.NeedApi2(_root);
        _luaStatus.Text = "main.lua saved." + (api ? " manifest.json now says \"api\": 2 (a mod with main.lua)." : "");
        _status("main.lua saved.");
    }

    private async Task CheckLua()
    {
        SaveLua();
        var unknown = ModLua.UnknownCalls(_lua.Text ?? "");
        if (unknown.Count > 0)
        {
            var (line, name) = unknown[0];
            _luaStatus.Text = $"main.lua:{line}: s:{name} is not a call of the scene API ({string.Join(", ", ModLua.Api.Order())}).";
            _luaStatus.Foreground = Brushes.Orange;
            GoToLine(line);
            return;
        }

        if (!File.Exists(_settings.NativeExe))
        {
            _luaStatus.Text = $"Meda2 ReCore not found ({_settings.NativeExe}).";
            return;
        }

        _luaStatus.Text = "Checking…";
        var psi = new ProcessStartInfo(_settings.NativeExe)
        {
            WorkingDirectory = Path.GetDirectoryName(_settings.NativeExe)!, UseShellExecute = false, CreateNoWindow = true,
            RedirectStandardOutput = true, RedirectStandardError = true, ArgumentList = { "--mod-check", _root },
        };
        using var p = Process.Start(psi)!;
        var output = p.StandardOutput.ReadToEndAsync();
        _ = p.StandardError.ReadToEndAsync();
        await p.WaitForExitAsync();
        var said = (await output).Split('\n').Select(l => l.Trim())
            .LastOrDefault(l => l.StartsWith("ok", StringComparison.Ordinal) || l.StartsWith("error", StringComparison.Ordinal)) ?? "no answer";
        var ok = said.StartsWith("ok", StringComparison.Ordinal);
        _luaStatus.Text = "Meda2 ReCore: " + said;
        _luaStatus.Foreground = ok ? Brushes.LightGreen : Brushes.Orange;
        if (!ok && ModLua.ErrorLine(said) is { } at)
        {
            GoToLine(at);
        }
    }
}
