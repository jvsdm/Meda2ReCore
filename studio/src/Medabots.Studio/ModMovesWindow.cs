using Avalonia;
using Avalonia.Controls;
using Avalonia.Layout;
using Avalonia.Media;
using Medabots.Data.Database;
using Medabots.Data.Graphics;
using Medabots.Data.Mods;
using Medabots.Data.Project;

namespace Medabots.Studio;

/// <summary>
/// A Meda2 ReCore mod's own battle moves (anim/seq/&lt;key&gt;.json, Medabots-Native docs/MODS.md "Moves"): the list on
/// the left (a new one starts as a copy of one of the game's moves), the commands in the middle, one per line
/// ("actor_move 6, 0, 12"), checked as Meda2 ReCore checks them, and on the right a bot playing the move as typed
/// (MovePlayer: poses, dash, moves, home; taken as a hit). Save writes the file; a part plays it with its anim field
/// (Medabots and parts).
/// </summary>
public sealed class ModMovesWindow : Window
{
    private static readonly FontFamily Mono = new("Cascadia Mono, Consolas, Courier New");
    private readonly StudioProject _project;
    private readonly Action<string> _status;
    private readonly byte[]? _rom;
    private readonly MedabotDatabase? _db;
    private readonly BotRenderer? _renderer;
    private readonly BotPoses? _gamePoses;
    private BotPoses? _poses; // the game's and the mod's own (anim/poses), read again when the window comes back to the front
    private readonly string[] _skills = [];
    private readonly ListBox _list = new();
    private readonly TextBox _text = new() { AcceptsReturn = true, FontFamily = Mono, FontSize = 13, TextWrapping = TextWrapping.NoWrap };
    private readonly TextBlock _check = new() { TextWrapping = TextWrapping.Wrap };
    private readonly ComboBox _bot = new() { Width = 288, MaxDropDownHeight = 500 };
    private readonly ContentControl _preview = new();
    private readonly Button _save = new() { Content = "Save" };
    private string? _key;
    private MoveScript? _typed;

    public ModMovesWindow() : this(null!, _ => { })
    {
    }
    public ModMovesWindow(StudioProject project, Action<string> status)
    {
        _project = project;
        _status = status;
        Title = "Moves (mod) — " + (project?.Name ?? "");
        Width = 1240;
        Height = 780;
        WindowStartupLocation = WindowStartupLocation.CenterOwner;
        if (project?.BaseRomFile is { } romFile && File.Exists(romFile))
        {
            _rom = File.ReadAllBytes(romFile);
            _db = MedabotDatabase.Extract(_rom);
            _renderer = new BotRenderer(_rom);
            _gamePoses = new BotPoses(_rom);
            (_skills, _, _) = MedabotDatabase.GameLists(_rom);
        }
        if (project?.Mod is null || _rom is null)
        {
            Content = new TextBlock { Text = "Open a mod made from a ROM first.", Margin = new Thickness(16) };
            return;
        }
        _poses = ModPoses.Of(_gamePoses!, project.Mod.Root);
        Activated += (_, _) =>
        {
            _poses = ModPoses.Of(_gamePoses!, project.Mod.Root);
            Parse();
        };

        // left: the moves
        var gameMove = new ComboBox { ItemsSource = Enumerable.Range(0, BotPoses.Moves).Select(m => BotAnimPreview.MoveName(m, _skills)).ToList(), SelectedIndex = 1, Width = 230, MaxDropDownHeight = 420 };
        var newKey = new TextBox { PlaceholderText = "key (file name), e.g. shoryuken", Width = 230, HorizontalAlignment = HorizontalAlignment.Left };
        var add = new Button { Content = "New move from it" };
        ToolTip.SetTip(add, "anim/seq/<key>.json, starting as a copy of the game's move picked above");
        add.Click += (_, _) => NewMove(newKey.Text?.Trim().ToLowerInvariant() ?? "", Math.Max(0, gameMove.SelectedIndex));
        var delete = new Button { Content = "Delete" };
        delete.Click += (_, _) => Delete();
        var left = new DockPanel { Width = 250, Margin = new Thickness(8) };
        var addPanel = new StackPanel { Spacing = 4, Margin = new Thickness(0, 8, 0, 0), Children = { new TextBlock { Text = "A new move, from the game's:", Opacity = 0.75 }, gameMove, newKey, add, delete } };
        DockPanel.SetDock(addPanel, Dock.Bottom);
        left.Children.Add(addPanel);
        left.Children.Add(_list);
        _list.SelectionChanged += (_, _) =>
        {
            if (_list.SelectedItem is ListBoxItem { Tag: string key })
            {
                Open(key);
            }        };

        // middle: the commands
        _save.Click += (_, _) => Save();
        var help = new TextBlock
        {
            Text = "One command per line: name and operands (\"actor_move 6, 0, 12\"); \"label 128\" marks a place for goto/branch; " +
                   "// starts a note (not kept). actor_move: speed 1-31, direction (0 up, 8 toward the opponent, 16 down, 24 back), frames. " +
                   "actor_pose: delay, then the pose line for head, right arm, left arm (bot on the left) and the same three (on the right): " +
                   "the game's lines 0-46, or the key of one of the mod's poses (Database > Poses). " +
                   "A dash and a move end each other: wait for the dash before moving. End with actor_home and end, as the game's moves do.",
            TextWrapping = TextWrapping.Wrap, Opacity = 0.7, FontSize = 12,
        };
        var middle = new DockPanel { Margin = new Thickness(8) };
        var top = new StackPanel { Spacing = 4, Children = { help } };
        var bottom = new StackPanel { Spacing = 4, Margin = new Thickness(0, 6, 0, 0), Children = { _check, _save } };
        DockPanel.SetDock(top, Dock.Top);
        DockPanel.SetDock(bottom, Dock.Bottom);
        middle.Children.Add(top);
        middle.Children.Add(bottom);
        middle.Children.Add(_text);
        _text.TextChanged += (_, _) => Parse();

        // right: a bot playing it
        _bot.ItemsSource = Enumerable.Range(0, ModBots.GameBots).Select(id => $"{id:D3}  {_db!.BotNames.Text(id)}").ToList();
        _bot.SelectedIndex = 1;
        _bot.SelectionChanged += (_, _) => ShowPreview();
        var right = new StackPanel { Width = 300, Margin = new Thickness(8), Spacing = 4, Children = { new TextBlock { Text = "Played by", Opacity = 0.75 }, _bot, _preview } };

        var grid = new Grid { ColumnDefinitions = new ColumnDefinitions("Auto,*,Auto") };
        grid.Children.Add(left);
        Grid.SetColumn(middle, 1);
        grid.Children.Add(middle);
        Grid.SetColumn(right, 2);
        grid.Children.Add(right);
        Content = grid;
        Fill();
    }
    private void Fill(string? select = null)
    {
        var items = new List<ListBoxItem>();
        foreach (var m in ModMoves.Load(_project.Mod!.Root))
        {
            var item = new ListBoxItem { Content = m.Error is null ? $"{m.Key}  ({m.Script!.Commands.Count} commands)" : $"{m.Key}  (broken)", Tag = m.Key };
            if (m.Error is not null)
            {
                item.Foreground = Brushes.Orange; // a null Foreground would hide the text
            }

            items.Add(item);
        }
        _list.ItemsSource = items;
        _list.SelectedItem = items.FirstOrDefault(i => (string)i.Tag! == (select ?? _key)) ?? items.FirstOrDefault();
        if (items.Count == 0)
        {
            (_key, _text.Text) = (null, "");
            _check.Text = "The mod has no moves of its own yet: make one from a game move (bottom left).";
            _check.ClearValue(TextBlock.ForegroundProperty);
        }    }
    private void Open(string key)
    {
        _key = key;
        var m = ModMoves.Load(_project.Mod!.Root).FirstOrDefault(x => x.Key == key);
        _text.Text = m?.Script?.ToText() ?? File.ReadAllText(ModMoves.FileOf(_project.Mod!.Root, key));
        Parse();
        if (m?.Error is { } err)
        {
            _check.Text = err + " (the file as it is: fix it here and Save to write it as commands)";
        }    }
    private void Parse()
    {
        if (_key is null)
        {
            return;
        }
        try
        {
            _typed = MoveScript.FromText(_key, _text.Text ?? "", ModPoses.Keys(_project.Mod!.Root));
            _check.Text = $"{_typed.Commands.Count} commands; Meda2 ReCore takes it.";
            _check.Foreground = Brushes.LightGreen;
            _save.IsEnabled = true;
            ShowPreview();
        }        catch (FormatException e)
        {
            _typed = null;
            _check.Text = e.Message;
            _check.Foreground = Brushes.Orange;
            _save.IsEnabled = false;
        }    }
    private void ShowPreview()
    {
        if (_typed is null || _renderer is null)
        {
            return;
        }
        var bot = Math.Max(0, _bot.SelectedIndex);
        var script = _typed;
        _preview.Content = new BotAnimPreview(_renderer.Rig([bot, bot, bot, bot]), _rom!, _poses!, null, _ => BotPoses.Moves, _skills, [script]);
    }
    private void Save()
    {
        if (_key is null || _typed is null)
        {
            return;
        }
        var old = ModMoves.Load(_project.Mod!.Root).FirstOrDefault(m => m.Key == _key)?.Script?.Name;
        _typed.Name = string.IsNullOrEmpty(old) ? _key.ToUpperInvariant() : old;
        ModMoves.Save(_project.Mod!.Root, _key, _typed);
        _status($"anim/seq/{_key}.json saved: a part plays it with \"anim\": \"{_key}\".");
        Fill(_key);
    }
    private void NewMove(string key, int from)
    {
        if (!ModMoves.ValidKey(key))
        {
            _status("A move's key: letters, digits, _ or -, at most 31 characters.");
            return;
        }
        if (File.Exists(ModMoves.FileOf(_project.Mod!.Root, key)))
        {
            _status($"anim/seq/{key}.json is there already.");
            return;
        }
        var s = MoveScript.FromRom(_rom!, from);
        s.Name = key.ToUpperInvariant();
        ModMoves.Save(_project.Mod!.Root, key, s);
        _status($"anim/seq/{key}.json: a copy of the game's move {from}.");
        Fill(key);
    }
    private async void Delete()
    {
        if (_key is null)
        {
            return;
        }
        var key = _key;
        if (!await Ask($"Delete anim/seq/{key}.json? A part whose anim names it makes the game refuse the mod."))
        {
            return;
        }
        ModMoves.Delete(_project.Mod!.Root, key);
        _key = null;
        _status($"anim/seq/{key}.json deleted.");
        Fill();
    }
    private async Task<bool> Ask(string text)
    {
        var dialog = new Window { Title = "Sure?", Width = 460, SizeToContent = SizeToContent.Height, WindowStartupLocation = WindowStartupLocation.CenterOwner, CanResize = false };
        var yes = new Button { Content = "Yes" };
        yes.Click += (_, _) => dialog.Close(true);
        var no = new Button { Content = "Cancel" };
        no.Click += (_, _) => dialog.Close(false);
        dialog.Content = new StackPanel
        {
            Margin = new Thickness(16), Spacing = 12,
            Children = { new TextBlock { Text = text, TextWrapping = TextWrapping.Wrap }, new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8, HorizontalAlignment = HorizontalAlignment.Right, Children = { yes, no } } },
        };
        return await dialog.ShowDialog<bool>(this);
    }
}
