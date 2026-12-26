using System.Buffers.Binary;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Input;
using Avalonia.Layout;
using Avalonia.Media;
using Medabots.Data.Project;
using Medabots.Data.Rom;

namespace Medabots.Studio;

/// <summary>
/// The base ROM as bytes with the game's names on them: go to a name or an address, see what an address is
/// ("gShopStock + 0x8"), what the word there points at, and the words of the ROM that point here (tables, code).
/// </summary>
public sealed class RomInspectorWindow : Window
{
    private const int Rows = 32;
    private static readonly FontFamily Mono = new("Consolas,Menlo,monospace");

    private readonly byte[] _rom;
    private readonly RomSymbols _syms = RomSymbols.RokushoUs;
    private readonly List<int> _history = [];
    private int _page;
    private int _cursor;

    private readonly TextBox _goto = new() { Watermark = "a name (gShopStock) or an address (0x483E50, 08483E50)", Width = 420 };
    private readonly ListBox _found = new() { MaxHeight = 160, IsVisible = false, FontFamily = Mono };
    private readonly ListBox _hex = new() { FontFamily = Mono, FontSize = 13 };
    private readonly TextBlock _here = new() { TextWrapping = TextWrapping.Wrap, FontFamily = Mono };
    private readonly Button _follow = new() { Content = "Follow the pointer", IsVisible = false };
    private readonly TextBlock _whoHead = new() { FontWeight = FontWeight.SemiBold };
    private readonly ListBox _who = new() { FontFamily = Mono };
    private int _followTo = -1;

    public RomInspectorWindow() : this(new byte[0x100])
    {
    }

    public RomInspectorWindow(byte[] rom)
    {
        _rom = rom;
        Title = "ROM inspector (Rokusho USA)";
        Width = 1180;
        Height = 820;
        WindowStartupLocation = WindowStartupLocation.CenterOwner;

        var go = new Button { Content = "Go" };
        go.Click += (_, _) => GoText();
        var back = new Button { Content = "Back" };
        back.Click += (_, _) =>
        {
            if (_history.Count > 0)
            {
                var to = _history[^1];
                _history.RemoveAt(_history.Count - 1);
                GoTo(to, remember: false);
            }
        };
        var prev = new Button { Content = "◀ Page" };
        prev.Click += (_, _) => Page(_page - Rows * 16);
        var next = new Button { Content = "Page ▶" };
        next.Click += (_, _) => Page(_page + Rows * 16);
        var nextName = new Button { Content = "Next name ▶" };
        nextName.Click += (_, _) =>
        {
            var after = _syms.All.FirstOrDefault(s => s.Offset > _cursor && s.Offset < _rom.Length);
            if (after is not null)
            {
                GoTo(after.Offset);
            }
        };

        _goto.KeyDown += (_, e) =>
        {
            if (e.Key == Key.Enter)
            {
                GoText();
            }
            else if (e.Key == Key.Down && _found.IsVisible && _found.ItemCount > 0)
            {
                _found.SelectedIndex = 0;
                _found.Focus();
            }
        };
        _goto.TextChanged += (_, _) => Suggest();
        _found.KeyDown += (_, e) =>
        {
            if (e.Key == Key.Enter)
            {
                PickFound();
            }
        };
        _found.DoubleTapped += (_, _) => PickFound();

        _hex.SelectionChanged += (_, _) =>
        {
            // a row picked by hand: its first byte (a jump keeps the address it went to, inside the row)
            if (_hex.SelectedItem is ListBoxItem { Tag: int at } && (_cursor < at || _cursor >= at + 16))
            {
                _cursor = at;
                ShowHere();
            }
        };
        _follow.Click += (_, _) =>
        {
            if (_followTo >= 0)
            {
                GoTo(_followTo);
            }
        };
        _who.DoubleTapped += (_, _) =>
        {
            if (_who.SelectedItem is ListBoxItem { Tag: int at })
            {
                GoTo(at);
            }
        };

        var bar = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 6, Children = { _goto, go, back, prev, next, nextName } };
        var top = new StackPanel { Spacing = 4, Margin = new Thickness(10), Children = { bar, _found } };
        var side = new DockPanel { Margin = new Thickness(10, 0, 10, 10), Width = 430 };
        var sideTop = new StackPanel
        {
            Spacing = 6,
            Children =
            {
                new TextBlock { Text = "What is here", FontWeight = FontWeight.SemiBold },
                _here, _follow, _whoHead,
                new TextBlock { Text = "Double-click one to go there.", Opacity = 0.7, FontSize = 12 },
            },
        };
        DockPanel.SetDock(sideTop, Dock.Top);
        side.Children.Add(sideTop);
        side.Children.Add(_who);

        var dock = new DockPanel();
        DockPanel.SetDock(top, Dock.Top);
        DockPanel.SetDock(side, Dock.Right);
        dock.Children.Add(top);
        dock.Children.Add(side);
        dock.Children.Add(new Border { Child = _hex, Margin = new Thickness(10, 0, 0, 10) });
        Content = dock;
        GoTo(_syms.Resolve("gShopStock") is var s and >= 0 && s < _rom.Length ? s : 0, remember: false);
    }

    private void GoText()
    {
        var at = _syms.Resolve(_goto.Text ?? "");
        if (at < 0 && _syms.Search(_goto.Text?.Trim() ?? "", 1).FirstOrDefault() is { } first)
        {
            at = first.Offset; // part of a name: the first that has it, as the list shows
        }

        if (at < 0 || at >= _rom.Length)
        {
            _here.Text = $"\"{_goto.Text}\" is not a name of the ROM nor an address inside it (0 to 0x{_rom.Length - 1:X}).";
            return;
        }

        _found.IsVisible = false;
        GoTo(at);
    }

    private void Suggest()
    {
        var text = _goto.Text?.Trim() ?? "";
        if (text.Length < 2 || _syms.Resolve(text) >= 0 && !text.Any(char.IsLetter))
        {
            _found.IsVisible = false;
            return;
        }

        var items = _syms.Search(text, 40).Select(s => new ListBoxItem { Content = $"{s.Address:X8}  {s.Name}", Tag = s.Offset }).ToList();
        _found.ItemsSource = items;
        _found.IsVisible = items.Count > 0 && !(items.Count == 1 && _syms.All.Any(s => s.Name == text));
    }

    private void PickFound()
    {
        if (_found.SelectedItem is ListBoxItem { Tag: int at })
        {
            _found.IsVisible = false;
            GoTo(at);
        }
    }

    private void GoTo(int offset, bool remember = true)
    {
        if (remember)
        {
            _history.Add(_cursor);
        }

        _cursor = Math.Clamp(offset, 0, _rom.Length - 1);
        Page(_cursor & ~0xF, select: _cursor);
    }

    private void Page(int start, int select = -1)
    {
        _page = Math.Clamp(start, 0, Math.Max(0, (_rom.Length - 1) & ~0xF));
        var items = new List<ListBoxItem>();
        ListBoxItem? chosen = null;
        var label = _syms.At(_page);
        if (label is not null && label.Offset < _page)
        {
            items.Add(Label($"… {_syms.Describe(_page)}"));
        }

        for (var row = 0; row < Rows; row++)
        {
            var at = _page + row * 16;
            if (at >= _rom.Length)
            {
                break;
            }

            // names that start inside this row
            foreach (var s in _syms.All.Where(s => s.Offset >= at && s.Offset < at + 16))
            {
                items.Add(Label(s.Offset == at ? s.Name : $"{s.Name}  (at +{s.Offset - at:X})"));
            }

            var n = Math.Min(16, _rom.Length - at);
            var hex = string.Join(" ", Enumerable.Range(0, n).Select(i => _rom[at + i].ToString("X2")));
            var text = new string(Enumerable.Range(0, n).Select(i => _rom[at + i] is >= 0x20 and < 0x7F ? (char)_rom[at + i] : '.').ToArray());
            var item = new ListBoxItem { Content = $"{at + 0x08000000:X8}  {hex,-47}  {text}", Tag = at, Padding = new Thickness(6, 1) };
            items.Add(item);
            if (select >= at && select < at + 16)
            {
                chosen = item;
            }
        }

        _hex.ItemsSource = items;
        if (chosen is not null)
        {
            _hex.SelectedItem = chosen;
            _hex.ScrollIntoView(chosen);
        }

        ShowHere();
    }

    private static ListBoxItem Label(string text) => new()
    {
        Content = text, Foreground = Brushes.Khaki, FontWeight = FontWeight.SemiBold, Padding = new Thickness(6, 4, 6, 0), IsHitTestVisible = false,
    };

    private void ShowHere()
    {
        var at = _cursor;
        var lines = new List<string> { $"0x{at:X6}  ({at + 0x08000000:X8})", _syms.Describe(at) };
        if (_syms.At(at) is { } s)
        {
            var nextSym = _syms.All.FirstOrDefault(x => x.Address > s.Address);
            if (nextSym is not null)
            {
                lines.Add($"{s.Name} is 0x{nextSym.Address - s.Address:X} bytes (next: {nextSym.Name})");
            }
        }

        _followTo = -1;
        if (at + 4 <= _rom.Length)
        {
            var w = BinaryPrimitives.ReadUInt32LittleEndian(_rom.AsSpan(at));
            var h = BinaryPrimitives.ReadUInt16LittleEndian(_rom.AsSpan(at));
            lines.Add($"u8 {_rom[at]}   u16 {h} (0x{h:X})   u32 0x{w:X8}");
            if (w >= 0x08000000 && w < 0x08000000 + (uint)_rom.Length)
            {
                var to = (int)(w - 0x08000000) & ~1;
                lines.Add($"a pointer to {_syms.Describe(to)}{((w & 1) == 1 ? " (Thumb code)" : "")}");
                _followTo = to;
            }
            else if (w >= 0x02000000 && w < 0x02040000)
            {
                lines.Add("an address in EWRAM (the game's work memory)");
            }
            else if (w >= 0x03000000 && w < 0x03008000)
            {
                lines.Add("an address in IWRAM (the game's fast memory)");
            }
        }

        _here.Text = string.Join("\n", lines);
        _follow.IsVisible = _followTo >= 0;

        // who points here: the start of the name this falls in is what tables and code point at
        var target = _syms.At(at) is { } own && at - own.Offset < 16 ? own.Offset : at;
        var who = RomSymbols.PointersTo(_rom, target);
        _whoHead.Text = who.Count == 0
            ? $"Nothing in the ROM points at {_syms.Describe(target)}"
            : $"{who.Count} word{(who.Count == 1 ? "" : "s")} of the ROM point at {_syms.Describe(target)}";
        _who.ItemsSource = who.Take(500).Select(w => new ListBoxItem { Content = $"{w + 0x08000000:X8}  {_syms.Describe(w)}", Tag = w }).ToList();
    }
}
