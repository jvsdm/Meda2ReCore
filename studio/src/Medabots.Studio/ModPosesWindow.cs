using System.Globalization;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Input;
using Avalonia.Layout;
using Avalonia.Media;
using Avalonia.Threading;
using Medabots.Data.Database;
using Medabots.Data.Graphics;
using Medabots.Data.Mods;
using Medabots.Data.Project;

namespace Medabots.Studio;

/// <summary>
/// A Meda2 ReCore mod's own battle poses (anim/poses/&lt;key&gt;.json, Medabots-Native docs/MODS.md "Poses"): the list on
/// the left (a new one starts as a copy of one of the game's), the Medabot at the keyframe picked in the middle (drag a
/// piece to turn it, with Shift to shift it) over the keyframes, and on the right the pieces and their numbers. Play runs
/// it as the battle does, from the standing pose. A pose edited and not saved stays so (*) until Save or the close.
/// </summary>
public sealed class ModPosesWindow : Window
{
    private const int Size = 160, Zoom = 3, BotX = 80, BotY = 100, StandLine = 0x29, Rest = 40;
    private static readonly string[] Parts = ["Head", "Right arm", "Left arm", "Legs"];
    private static readonly SolidColorBrush Back = new(Color.FromRgb(0x30, 0x30, 0x40));
    private readonly StudioProject _project;
    private readonly Action<string> _status;
    private readonly byte[]? _rom;
    private readonly MedabotDatabase? _db;
    private readonly BotRenderer? _renderer;
    private readonly BotPoses? _game;
    private readonly Dictionary<string, PoseScript> _edited = []; // changed and not saved
    private readonly Stack<(string Key, string Json, int At)> _undo = new();
    private readonly ListBox _list = new();
    private readonly Image _image = new() { Width = Size * Zoom, Height = Size * Zoom, Stretch = Stretch.Fill };
    private readonly WrapPanel _keys = new();
    private readonly ComboBox _bot = new() { Width = 260, MaxDropDownHeight = 500 };
    private readonly ListBox _pieces = new() { Height = 250 };
    private readonly NumericUpDown _frames = Number(1, 255, 1);
    private readonly NumericUpDown _angle = Number(-180, 180, 5);
    private readonly NumericUpDown _down = Number(-128, 127, 1);
    private readonly NumericUpDown _right = Number(-128, 127, 1);
    private readonly CheckBox _alike = new() { Content = "In every kind of part", IsChecked = true };
    private readonly Button _play = new() { Content = "▶ Play" };
    private readonly Button _save = new() { Content = "Save" };
    private readonly TextBlock _info = new() { TextWrapping = TextWrapping.Wrap, Opacity = 0.75, FontSize = 12 };
    private readonly Control _editor;
    private readonly DispatcherTimer _timer = new() { Interval = TimeSpan.FromSeconds(1 / 60.0) };
    private readonly byte[] _nodeOf = new byte[Size * Size];
    private readonly Dictionary<int, BotRenderer.Joint> _joints = [];
    private List<PoseFrame> _run = [];
    private string? _key;
    private PoseScript? _pose;
    private int _at, _node = 1, _runAt;
    private bool _filling, _closing, _dragged;
    private (Point From, (short Angle, sbyte Down, sbyte Right) Was, BotRenderer.Joint Joint, bool Shift)? _drag;

    public ModPosesWindow() : this(null!, _ => { })
    {
    }

    public ModPosesWindow(StudioProject project, Action<string> status)
    {
        _project = project;
        _status = status;
        _editor = new Panel();
        Title = "Poses (mod) — " + (project?.Name ?? "");
        Width = 1100;
        Height = 780;
        WindowStartupLocation = WindowStartupLocation.CenterOwner;
        string[] skills = [];
        if (project?.BaseRomFile is { } romFile && File.Exists(romFile))
        {
            _rom = File.ReadAllBytes(romFile);
            _db = MedabotDatabase.Extract(_rom);
            _renderer = new BotRenderer(_rom);
            _game = new BotPoses(_rom);
            (skills, _, _) = MedabotDatabase.GameLists(_rom);
        }

        if (project?.Mod is null || _rom is null)
        {
            Content = new TextBlock { Text = "Open a mod made from a ROM first.", Margin = new Thickness(16) };
            return;
        }

        // left: the poses
        var line = new ComboBox { ItemsSource = LineNames(_rom, skills), SelectedIndex = 4, Width = 230, MaxDropDownHeight = 420 };
        var newKey = new TextBox { PlaceholderText = "key (file name), e.g. uppercut", Width = 230, HorizontalAlignment = HorizontalAlignment.Left };
        var add = new Button { Content = "New pose from it" };
        ToolTip.SetTip(add, "anim/poses/<key>.json, starting as a copy of the game's pose picked above, as the Medabot on the right strikes it");
        add.Click += (_, _) => NewPose(newKey.Text?.Trim().ToLowerInvariant() ?? "", Math.Max(0, line.SelectedIndex));
        var delete = new Button { Content = "Delete" };
        delete.Click += (_, _) => Delete();
        var left = new DockPanel { Width = 250, Margin = new Thickness(8) };
        var addPanel = new StackPanel { Spacing = 4, Margin = new Thickness(0, 8, 0, 0), Children = { new TextBlock { Text = "A new pose, from the game's:", Opacity = 0.75 }, line, newKey, add, delete } };
        DockPanel.SetDock(addPanel, Dock.Bottom);
        left.Children.Add(addPanel);
        left.Children.Add(_list);
        _list.SelectionChanged += (_, _) =>
        {
            if (!_filling && _list.SelectedItem is ListBoxItem { Tag: string key })
            {
                Open(key);
            }
        };

        // middle: the Medabot and the keyframes
        RenderOptions.SetBitmapInterpolationMode(_image, Avalonia.Media.Imaging.BitmapInterpolationMode.None);
        _image.PointerPressed += OnPress;
        _image.PointerMoved += OnDrag;
        _image.PointerReleased += (_, _) => _drag = null;
        ToolTip.SetTip(_frames, "How many frames (60 a second) this keyframe takes to arrive");
        _frames.ValueChanged += (_, _) => Change(() => _pose!.Ends[_at] = (int)(_frames.Value ?? 1), keys: true);
        var copy = Small("+ Copy", "A copy of this keyframe after it, to change", () => Change(() => _pose!.Duplicate(_at++), keys: true, when: () => _pose!.Ends.Count < PoseScript.MaxKeys));
        var remove = Small("−", "Take this keyframe out", () => Change(() =>
        {
            _pose!.Remove(_at);
            _at = Math.Min(_at, _pose.Ends.Count - 1);
        }, keys: true, when: () => _pose!.Ends.Count > 1));
        var back = Small("◀", "This keyframe earlier", () => Change(() => _pose!.Swap(_at, --_at), keys: true, when: () => _at > 0));
        var on = Small("▶", "This keyframe later", () => Change(() => _pose!.Swap(_at, ++_at), keys: true, when: () => _at + 1 < _pose!.Ends.Count));
        _play.Click += (_, _) => Play(!_timer.IsEnabled);
        _save.Click += (_, _) => Save();
        _timer.Tick += (_, _) => Step();
        var keyTools = new StackPanel
        {
            Orientation = Orientation.Horizontal, Spacing = 6,
            Children = { _play, new TextBlock { Text = "Frames", VerticalAlignment = VerticalAlignment.Center }, _frames, copy, remove, back, on },
        };
        var middle = new StackPanel
        {
            Margin = new Thickness(8), Spacing = 6, Width = Size * Zoom,
            Children =
            {
                new Border { Background = Back, CornerRadius = new CornerRadius(4), Child = _image, ClipToBounds = true },
                new TextBlock { Text = "Click a piece and drag to turn it around its joint; Shift + drag shifts it. Ctrl+Z undoes.", Opacity = 0.7, FontSize = 12, TextWrapping = TextWrapping.Wrap },
                new TextBlock { Text = "Keyframes (the number below: frames to arrive)", Opacity = 0.75 },
                _keys, keyTools,
            },
        };

        // right: the pieces and their numbers
        _bot.ItemsSource = Enumerable.Range(0, ModBots.GameBots).Select(id => $"{id:D3}  {_db!.BotNames.Text(id)}").ToList();
        _bot.SelectedIndex = 1;
        _bot.SelectionChanged += (_, _) =>
        {
            FillPieces();
            Show(_timer.IsEnabled);
        };
        _pieces.SelectionChanged += (_, _) =>
        {
            if (!_filling && _pieces.SelectedItem is ListBoxItem { Tag: int node })
            {
                _node = node;
                ShowNumbers();
            }
        };
        ToolTip.SetTip(_alike, "The same numbers for the molds that do this piece's job in other Medabots (heads 7, 9 and 11; walking legs 20, 31 and 36...), so the pose serves them all");
        ToolTip.SetTip(_angle, "Degrees, + clockwise (the game turns in steps of 1.4)");
        _angle.ValueChanged += (_, _) => SetPiece(angle: (int)Math.Round((double)(_angle.Value ?? 0) * 65536 / 360));
        _down.ValueChanged += (_, _) => SetPiece(down: (int)(_down.Value ?? 0));
        _right.ValueChanged += (_, _) => SetPiece(right: (int)(_right.Value ?? 0));
        var neutral = new Button { Content = "Piece to neutral" };
        neutral.Click += (_, _) => SetPiece(0, 0, 0);
        var numbers = new Grid { ColumnDefinitions = new ColumnDefinitions("70,*"), RowDefinitions = new RowDefinitions("Auto,Auto,Auto"), RowSpacing = 4 };
        foreach (var (i, text, box) in new[] { (0, "Angle", _angle), (1, "Down", _down), (2, "Right", _right) })
        {
            var label = new TextBlock { Text = text, VerticalAlignment = VerticalAlignment.Center };
            Grid.SetRow(label, i);
            Grid.SetRow(box, i);
            Grid.SetColumn(box, 1);
            numbers.Children.Add(label);
            numbers.Children.Add(box);
        }

        var right = new StackPanel
        {
            Width = 270, Margin = new Thickness(8), Spacing = 6,
            Children = { new TextBlock { Text = "Struck by", Opacity = 0.75 }, _bot, _pieces, numbers, _alike, neutral, _info, _save },
        };
        _editor = new StackPanel { Orientation = Orientation.Horizontal, Children = { middle, right } };
        var grid = new Grid { ColumnDefinitions = new ColumnDefinitions("Auto,*") };
        grid.Children.Add(left);
        var scroll = new ScrollViewer { Content = _editor };
        Grid.SetColumn(scroll, 1);
        grid.Children.Add(scroll);
        Content = grid;
        Closing += OnClosing;
        Closed += (_, _) => _timer.Stop();
        FillPieces();
        Fill();
    }

    private static NumericUpDown Number(int min, int max, int step) =>
        new() { Minimum = min, Maximum = max, Increment = step, FormatString = "0.#", Width = 130, HorizontalAlignment = HorizontalAlignment.Left };

    private static Button Small(string text, string tip, Action click)
    {
        var b = new Button { Content = text };
        ToolTip.SetTip(b, tip);
        b.Click += (_, _) => click();
        return b;
    }

    /// <summary>The game's pose lines, each with the part and the first techniques whose moves strike it.</summary>
    private static List<string> LineNames(byte[] rom, string[] skills)
    {
        var uses = Enumerable.Range(0, BotPoses.Lines).Select(_ => new List<string>()).ToArray();
        for (var m = 0; m < Math.Min(60, skills.Length); m++)
        {
            foreach (var c in MoveScript.FromRom(rom, m).Commands.Where(c => MoveCommand.TakesPoses(c.Name)))
            {
                for (var k = 1; k <= 3; k++)
                {
                    var who = c.Name.StartsWith("target", StringComparison.Ordinal) ? "the target" : Parts[k - 1].ToLowerInvariant();
                    var text = $"{who}, {skills[m].Trim()}";
                    if (c.Args[k] is >= 0 and < BotPoses.Lines && !uses[c.Args[k]].Contains(text))
                    {
                        uses[c.Args[k]].Add(text);
                    }
                }
            }
        }

        return uses.Select((u, i) => i == StandLine ? $"{i}  standing" : u.Count == 0 ? $"{i}" : $"{i}  {u[0]}{(u.Count > 1 ? $" +{u.Count - 1}" : "")}").ToList();
    }

    private BotRig Rig()
    {
        var b = Math.Max(0, _bot.SelectedIndex);
        return _renderer!.Rig([b, b, b, b]);
    }

    // ---- the list ----

    private void Fill(string? select = null)
    {
        _filling = true;
        var items = new List<ListBoxItem>();
        foreach (var p in ModPoses.Load(_project.Mod!.Root))
        {
            var text = _edited.ContainsKey(p.Key) ? p.Key + " *" : p.Error is null ? $"{p.Key}  ({p.Script!.Ends.Count} keyframes)" : p.Key + "  (broken)";
            var item = new ListBoxItem { Content = text, Tag = p.Key };
            if (p.Error is not null)
            {
                item.Foreground = Brushes.Orange;
                ToolTip.SetTip(item, p.Error);
            }

            items.Add(item);
        }

        _list.ItemsSource = items;
        var pick = items.FirstOrDefault(i => (string)i.Tag! == (select ?? _key)) ?? items.FirstOrDefault();
        _list.SelectedItem = pick;
        _filling = false;
        if (pick is null)
        {
            (_key, _pose) = (null, null);
            _info.Text = "The mod has no poses of its own yet: make one from a pose of the game (bottom left).";
            _editor.IsEnabled = false;
            Play(false);
            FillKeys();
        }
        else if ((string)pick.Tag! != _key)
        {
            Open((string)pick.Tag!);
        }
    }

    private void Open(string key)
    {
        var p = ModPoses.Load(_project.Mod!.Root).FirstOrDefault(x => x.Key == key);
        (_key, _at) = (key, 0);
        _pose = _edited.GetValueOrDefault(key) ?? p?.Script;
        _editor.IsEnabled = _pose is not null;
        _info.Text = _pose is null ? p?.Error + " (fix the file, or delete it)" : $"A move strikes it by name, in the place of a pose line: actor_pose 0, {key}, {key}, {key}, {key}, {key}, {key}";
        _info.ClearValue(TextBlock.ForegroundProperty);
        Play(false);
        FillKeys();
    }

    private void NewPose(string key, int line)
    {
        if (!ModMoves.ValidKey(key) || int.TryParse(key, out _))
        {
            _status("A pose's key: letters, digits, _ or -, at most 31 characters, and not a number alone.");
            return;
        }

        if (File.Exists(ModPoses.FileOf(_project.Mod!.Root, key)))
        {
            _status($"anim/poses/{key}.json is there already.");
            return;
        }

        ModPoses.Save(_project.Mod!.Root, key, _game!.Script(_game.PoseScriptOfColumn(line, Rig().LegsColumn)));
        _status($"anim/poses/{key}.json: a copy of the game's pose {line}.");
        Fill(key);
    }

    private async void Delete()
    {
        if (_key is not { } key)
        {
            return;
        }

        var used = ModPoses.UsedBy(_project.Mod!.Root, key);
        if (await Ask($"Delete anim/poses/{key}.json?" + (used.Count > 0 ? $" The moves {string.Join(", ", used)} name it: the game will refuse the mod until they do not." : ""), "Delete") != true)
        {
            return;
        }

        ModPoses.Delete(_project.Mod!.Root, key);
        _edited.Remove(key);
        _key = null;
        _status($"anim/poses/{key}.json deleted.");
        Fill();
    }

    private void Save()
    {
        if (_key is null || _pose is null)
        {
            return;
        }

        ModPoses.Save(_project.Mod!.Root, _key, _pose);
        _edited.Remove(_key);
        _status($"anim/poses/{_key}.json saved.");
        Fill();
    }

    private async void OnClosing(object? sender, WindowClosingEventArgs e)
    {
        if (_edited.Count == 0 || _closing)
        {
            return;
        }

        e.Cancel = true;
        var answer = await Ask($"Save the poses changed ({string.Join(", ", _edited.Keys)})?", "Save", "Don't save");
        if (answer is null)
        {
            return;
        }

        if (answer == true)
        {
            foreach (var (key, pose) in _edited)
            {
                ModPoses.Save(_project.Mod!.Root, key, pose);
            }
        }

        _closing = true;
        Close();
    }

    /// <summary>true: yes; false: the other answer, when there is one; null: cancelled.</summary>
    private async Task<bool?> Ask(string text, string yes, string? other = null)
    {
        var dialog = new Window { Title = "Sure?", Width = 460, SizeToContent = SizeToContent.Height, WindowStartupLocation = WindowStartupLocation.CenterOwner, CanResize = false };
        var row = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8, HorizontalAlignment = HorizontalAlignment.Right };
        foreach (var (label, value) in new (string?, bool?)[] { (yes, true), (other, false), ("Cancel", null) })
        {
            if (label is not null)
            {
                var b = new Button { Content = label };
                b.Click += (_, _) => dialog.Close(value);
                row.Children.Add(b);
            }
        }

        dialog.Content = new StackPanel { Margin = new Thickness(16), Spacing = 12, Children = { new TextBlock { Text = text, TextWrapping = TextWrapping.Wrap }, row } };
        return await dialog.ShowDialog<bool?>(this);
    }

    // ---- changing the pose ----

    private void Remember() => _undo.Push((_key!, _pose!.ToJson(), _at));

    private void Change(Action change, bool keys = false, Func<bool>? when = null)
    {
        if (_filling || _pose is null || when?.Invoke() == false)
        {
            return;
        }

        Remember();
        change();
        Changed(keys);
    }

    private void Changed(bool keys)
    {
        var first = _edited.TryAdd(_key!, _pose!);
        Play(false);
        if (keys)
        {
            FillKeys();
        }
        else
        {
            ShowNumbers();
        }

        if (first)
        {
            Fill();
        }
    }

    private void SetPiece(int? angle = null, int? down = null, int? right = null) => Change(() => Put(angle, down, right));

    private void Put(int? angle, int? down, int? right)
    {
        var was = _pose!.At(_node, _at);
        foreach (var n in _alike.IsChecked == true ? PoseScript.SameJob(_node) : [_node])
        {
            _pose.Set(n, _at, angle ?? was.Angle, down ?? was.Down, right ?? was.Right);
        }
    }

    protected override void OnKeyDown(KeyEventArgs e)
    {
        if (e is { Key: Key.Z, KeyModifiers: KeyModifiers.Control } && e.Source is not TextBox && _undo.TryPop(out var last))
        {
            _edited[last.Key] = PoseScript.FromJson(last.Json);
            Open(last.Key);
            _at = last.At;
            FillKeys();
            Fill(last.Key);
            e.Handled = true;
        }

        base.OnKeyDown(e);
    }

    // ---- the mouse ----

    private void OnPress(object? sender, PointerPressedEventArgs e)
    {
        if (_pose is null)
        {
            return;
        }

        if (_timer.IsEnabled)
        {
            Play(false);
        }

        var p = e.GetPosition(_image) / Zoom;
        var (x, y) = ((int)p.X, (int)p.Y);
        if (x < 0 || y < 0 || x >= Size || y >= Size || _nodeOf[y * Size + x] is not (> 0 and var node))
        {
            return;
        }

        _node = node;
        FillPieces();
        ShowNumbers();
        if (_joints.TryGetValue(node, out var j))
        {
            _drag = (p, _pose.At(node, _at), j, e.KeyModifiers.HasFlag(KeyModifiers.Shift) || !j.Turns);
            _dragged = false;
            e.Pointer.Capture(_image);
        }
    }

    private void OnDrag(object? sender, PointerEventArgs e)
    {
        if (_drag is not { } d || _pose is null)
        {
            return;
        }

        var p = e.GetPosition(_image) / Zoom;
        if (!_dragged)
        {
            Remember(); // once a drag, and not for a click alone
            _dragged = true;
        }

        if (d.Shift)
        {
            var (down, right) = d.Joint.ToLocal(p.Y - d.From.Y, p.X - d.From.X);
            Put(null, d.Was.Down + (int)Math.Round(down), d.Was.Right + (int)Math.Round(right));
        }
        else
        {
            var turn = Math.Atan2(p.Y - d.Joint.Y, p.X - d.Joint.X) - Math.Atan2(d.From.Y - d.Joint.Y, d.From.X - d.Joint.X);
            Put((short)(d.Was.Angle + (int)Math.Round(turn * 32768 / Math.PI)), null, null);
        }

        Changed(false);
    }

    // ---- what is shown ----

    private void FillKeys()
    {
        _keys.Children.Clear();
        for (var k = 0; k < (_pose?.Ends.Count ?? 0); k++)
        {
            var key = k;
            var b = new Button
            {
                Margin = new Thickness(0, 0, 4, 4), MinWidth = 44, HorizontalContentAlignment = HorizontalAlignment.Center,
                Content = new StackPanel { Children = { new TextBlock { Text = $"{k + 1}", HorizontalAlignment = HorizontalAlignment.Center }, new TextBlock { Text = $"{_pose!.Ends[k]}", FontSize = 10, Opacity = 0.7, HorizontalAlignment = HorizontalAlignment.Center } } },
            };
            if (k == _at)
            {
                b.Background = Brushes.SteelBlue;
            }

            b.Click += (_, _) =>
            {
                _at = key;
                Play(false);
                FillKeys();
            };
            _keys.Children.Add(b);
        }

        _filling = true;
        _frames.Value = _pose?.Ends[_at] ?? 1;
        _filling = false;
        ShowNumbers();
    }

    private void FillPieces()
    {
        _filling = true;
        var items = new List<ListBoxItem> { new() { Content = "Whole body", Tag = 1 }, new() { Content = "Upper body", Tag = 2 } };
        var rig = Rig();
        for (var kind = 0; kind < 4; kind++)
        {
            var list = rig.Lists[kind];
            items.AddRange(list.Select((e, i) => new ListBoxItem { Content = Parts[kind] + (list.Count > 1 ? $" {i + 1}" : "") + $"  (mold {e.Node})", Tag = e.Node }));
        }

        _pieces.ItemsSource = items;
        _pieces.SelectedItem = items.FirstOrDefault(i => (int)i.Tag! == _node) ?? items[0];
        _node = (int)((ListBoxItem)_pieces.SelectedItem).Tag!;
        _filling = false;
    }

    private void ShowNumbers()
    {
        var v = _pose?.At(_node, _at) ?? default;
        Show(false);
        _filling = true;
        _angle.Value = Math.Round((decimal)v.Angle * 360 / 65536, 1);
        _down.Value = v.Down;
        _right.Value = v.Right;
        _angle.IsEnabled = !_joints.TryGetValue(_node, out var j) || j.Turns; // a one-piece arm only shifts
        _filling = false;
    }

    private void Play(bool on)
    {
        _timer.Stop();
        if (on && _pose is not null)
        {
            var poses = _game!.WithMod([("this", _pose)]);
            _run = [.. poses.Play(poses.ModScript("this"), _game.Play(_game.PoseScriptOfColumn(StandLine, Rig().LegsColumn), null).Last())];
            _runAt = 0;
            _timer.Start();
        }

        _play.Content = on ? "■ Stop" : "▶ Play";
        Show(on);
    }

    private void Step()
    {
        _runAt = (_runAt + 1) % (_run.Count + Rest);
        if (_runAt < _run.Count)
        {
            Show(true);
        }
    }

    private void Show(bool playing)
    {
        var rig = Rig();
        var frame = playing && _run.Count > 0 ? _run[Math.Min(_runAt, _run.Count - 1)] : _pose?.Frame(_at);
        Array.Clear(_nodeOf);
        _joints.Clear();
        BotRenderer.Layout(rig, frame, BotX, BotY, _joints);
        var pic = BotRenderer.Render(rig, null, Size, null, frame, BotX, null, BotY, _nodeOf);
        if (!playing && _pose is not null)
        {
            Mark(pic.Bgra);
        }

        _image.Source = MainWindow.ToBitmapAlpha(pic);
    }

    // the piece picked: its outline, and its joint
    private void Mark(byte[] px)
    {
        void Dot(int x, int y, byte b, byte g, byte r)
        {
            if (x >= 0 && y >= 0 && x < Size && y < Size)
            {
                var o = (y * Size + x) * 4;
                (px[o], px[o + 1], px[o + 2], px[o + 3]) = (b, g, r, 255);
            }
        }

        for (var y = 0; y < Size; y++)
        {
            for (var x = 0; x < Size; x++)
            {
                if (_nodeOf[y * Size + x] == _node)
                {
                    foreach (var (nx, ny) in new[] { (x - 1, y), (x + 1, y), (x, y - 1), (x, y + 1) })
                    {
                        if (nx >= 0 && ny >= 0 && nx < Size && ny < Size && _nodeOf[ny * Size + nx] != _node)
                        {
                            Dot(nx, ny, 0x40, 0xE0, 0xFF);
                        }
                    }
                }
            }
        }

        if (_joints.TryGetValue(_node, out var j))
        {
            var (cx, cy) = ((int)Math.Round(j.X), (int)Math.Round(j.Y));
            for (var d = -2; d <= 2; d++)
            {
                Dot(cx + d, cy, 0x40, 0x40, 0xFF);
                Dot(cx, cy + d, 0x40, 0x40, 0xFF);
            }
        }
    }
}
