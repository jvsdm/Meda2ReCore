using Avalonia;
using Avalonia.Controls;
using Avalonia.Layout;
using Avalonia.Media;
using Avalonia.Threading;
using Medabots.Data.Gba;
using Medabots.Data.Graphics;

namespace Medabots.Studio;

/// <summary>
/// A Medabot moving, beside its name in the bot editor: the attacking part and a move (the part's own by default: its
/// "anim", else its technique's), played as the game plays it for the actor (MovePlayer: its poses, the dash, the
/// moves, back home), the move taken as a hit, at 60 frames a second, a short rest at the end, again. The game's moves
/// come first (0-131), then the mod's anim/seq ones.
/// </summary>
public sealed class BotAnimPreview : StackPanel
{
    private static readonly string[] Slots = ["Head", "Right arm", "Left arm"];
    private const int Size = 192, HomeX = 56, HomeY = 120, Rest = 40;
    private readonly BotRig _rig;
    private readonly MovePlayer _player;
    private readonly byte[] _rom;
    private readonly GbaColor[]? _palette;
    private readonly Func<int, int> _moveOf;
    private readonly IReadOnlyList<MoveScript> _modMoves;
    private readonly IReadOnlyDictionary<(int Kind, int Piece), byte[]>? _art;
    private readonly Image _image = new() { Width = 288, Height = 288, Stretch = Stretch.Fill };
    private readonly ComboBox _slot = new() { ItemsSource = Slots, SelectedIndex = 1, Width = 288 };
    private readonly ComboBox _move = new() { Width = 288, MaxDropDownHeight = 420 };
    private readonly TextBlock _info = new() { FontSize = 11, Opacity = 0.65, Width = 288, TextWrapping = TextWrapping.Wrap };
    private readonly DispatcherTimer _timer = new() { Interval = TimeSpan.FromSeconds(1 / 60.0) };
    private readonly Dictionary<int, Avalonia.Media.Imaging.WriteableBitmap> _cache = [];
    private List<MoveFrame> _frames = [];
    private int _at;

    /// <param name="rig">what draws the bot (a ROM bot's, or a Medachange form's from Meda2 ReCore); its legs' column picks the poses</param>
    /// <param name="moveOf">the move each part (0 head, 1 right arm, 2 left arm) plays: an index of the list (game moves, then <paramref name="modMoves"/>)</param>
    /// <param name="skills">the game's technique names (moves 0-59)</param>
    /// <param name="modMoves">the mod's own moves (anim/seq), after the game's</param>
    public BotAnimPreview(BotRig rig, byte[] rom, BotPoses poses, GbaColor[]? palette, Func<int, int> moveOf, string[] skills,
        IReadOnlyList<MoveScript>? modMoves = null, IReadOnlyDictionary<(int Kind, int Piece), byte[]>? art = null)
    {
        (_rig, _rom, _palette, _moveOf, _art) = (rig, rom, palette, moveOf, art);
        _player = new MovePlayer(rom, poses);
        _modMoves = modMoves ?? [];
        Spacing = 4;
        VerticalAlignment = VerticalAlignment.Center;
        RenderOptions.SetBitmapInterpolationMode(_image, Avalonia.Media.Imaging.BitmapInterpolationMode.None);
        _move.ItemsSource = Enumerable.Range(0, BotPoses.Moves).Select(m => MoveName(m, skills)).Concat(_modMoves.Select(m => $"mod: {m.Name}")).ToList();
        ToolTip.SetTip(_slot, "The part that attacks (the legs only carry the pose)");
        ToolTip.SetTip(_move, "The move: by default the part's own (its anim, else its technique's)");
        _slot.SelectionChanged += (_, _) => PickPartMove();
        _move.SelectionChanged += (_, _) => Load();
        Children.Add(new Border { Background = new SolidColorBrush(Color.FromRgb(0x30, 0x30, 0x40)), CornerRadius = new CornerRadius(4), Child = _image, HorizontalAlignment = HorizontalAlignment.Left, ClipToBounds = true });
        Children.Add(_slot);
        Children.Add(_move);
        Children.Add(_info);
        _timer.Tick += (_, _) => Step();
        AttachedToVisualTree += (_, _) => _timer.Start();
        DetachedFromVisualTree += (_, _) => _timer.Stop();
        PickPartMove();
    }

    /// <summary>A move's name in the list: "2  RIFLE", "85  Medaforce 5", "70  (unused)".</summary>
    public static string MoveName(int m, string[] skills) =>
        m < skills.Length && !string.IsNullOrWhiteSpace(skills[m]) ? $"{m}  {skills[m]}" : m >= 0x50 ? $"{m}  Medaforce {m - 0x50}" : $"{m}  (unused)";

    private void PickPartMove()
    {
        var t = Math.Clamp(_moveOf(Math.Max(0, _slot.SelectedIndex)), 0, BotPoses.Moves + _modMoves.Count - 1);
        if (_move.SelectedIndex == t)
        {
            Load();
        }
        else
        {
            _move.SelectedIndex = t;
        }
    }

    private void Load()
    {
        var (slot, move) = (Math.Max(0, _slot.SelectedIndex), Math.Max(0, _move.SelectedIndex));
        var script = move < BotPoses.Moves ? MoveScript.FromRom(_rom, move) : _modMoves[move - BotPoses.Moves];
        _frames = _player.Play(script, slot, _rig.LegsColumn);
        _cache.Clear();
        _at = 0;
        var far = _frames.Count == 0 ? 0 : _frames.Max(f => Math.Max(Math.Abs(f.X), Math.Abs(f.Y)));
        _info.Text = _frames.Count == 0
            ? "This move strikes no pose for that part."
            : $"{_frames.Count} frames{(far > 0 ? $", up to {far} px from home" : "")}; played as a hit";
        Show();
    }

    private void Step()
    {
        if (_frames.Count == 0 || !IsVisible)
        {
            return;
        }

        _at = (_at + 1) % (_frames.Count + Rest);
        if (_at <= _frames.Count)
        {
            Show();
        }
    }

    private void Show()
    {
        var i = Math.Min(_at, Math.Max(0, _frames.Count - 1));
        if (!_cache.TryGetValue(i, out var bmp))
        {
            var f = _frames.Count > 0 ? _frames[i] : null;
            bmp = MainWindow.ToBitmapAlpha(BotRenderer.Render(_rig, null, Size, _palette, f?.Pose, HomeX + (f?.X ?? 0), _art, HomeY + (f?.Y ?? 0)));
            _cache[i] = bmp;
        }

        _image.Source = bmp;
    }
}
