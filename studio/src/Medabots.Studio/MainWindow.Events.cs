using Avalonia.Controls;
using Avalonia.Input;
using Avalonia.Interactivity;
using Avalonia.Layout;
using Medabots.Data.Maps;
using Medabots.Data.Rom;

namespace Medabots.Studio;

/// <summary>
/// Events mode: warps, NPCs / triggers and signs of the map (16 px cells). Click selects, drag moves, the right panel
/// edits the fields; Add puts a new one on the last clicked cell; Del deletes. Editing data the map borrows from
/// another map gives it its own copy first.
/// </summary>
public partial class MainWindow
{
    private enum EventKind { Warp, Npc, Sign }

    private (EventKind Kind, int Index)? _selectedEvent;
    private (int X, int Y) _lastEventCell;
    private bool _movingEvent;

    private Area Owner(AreaDataKind kind) =>
        _area!.Owners.TryGetValue(kind, out var o) ? _allAreas[o] : _area;

    private List<Warp> Warps => Owner(AreaDataKind.Warps).Warps ?? [];
    private List<Npc> Npcs => Owner(AreaDataKind.Npcs).Npcs ?? [];
    private List<AreaExit> Signs => Owner(AreaDataKind.Exits).Exits ?? [];

    /// <summary>The map's sprite sheet list (slot -> code: a byte of the game, or MapEditing.WideCode + sheet).</summary>
    private List<int> SheetSlots() => MapEditing.SheetSlots(Owner(AreaDataKind.SpriteSheets));

    /// <summary>Sheet (resolved) and direction of an NPC; null for triggers without sprite.</summary>
    private (int Sheet, int Dir)? NpcSprite(Npc n)
    {
        if (n.Anim == 0xFF || _project?.Sprites is not { } sprites)
        {
            return null;
        }

        var slots = SheetSlots();
        var slot = n.Anim >> 4;
        return slot < slots.Count ? (sprites.ResolveSlot(slots[slot]), n.Anim & 3) : null;
    }

    private string NpcName(Npc n) =>
        NpcSprite(n) is { } s ? $"{_project!.Sprites!.Name(s.Sheet) ?? (_project.Sprites.ModSheets.ContainsKey(s.Sheet) ? "the mod's sheet " : "sheet ") + s.Sheet}" : n.Kind == 0 ? "NPC" : $"Trigger k{n.Kind}";

    private static readonly string[] Directions = ["up", "down", "left", "right"];

    private string WarpTarget(Warp w)
    {
        var a = _allAreas[Math.Min(w.Target, _allAreas.Count - 1)];
        return a.Title ?? a.Name;
    }

    /// <summary>An entry of the sprite picker: the sheet (-1 = none) and its text.</summary>
    private sealed record SpriteChoice(int Sheet, string Text);

    private static AreaDataKind DataKind(EventKind k) => k switch
    {
        EventKind.Warp => AreaDataKind.Warps, EventKind.Npc => AreaDataKind.Npcs, _ => AreaDataKind.Exits,
    };

    private IEnumerable<(EventKind Kind, int Index, int X, int Y)> AllEvents()
    {
        if (_area is null)
        {
            yield break;
        }

        for (var i = 0; i < Warps.Count; i++)
        {
            yield return (EventKind.Warp, i, Warps[i].X, Warps[i].Y);
        }

        for (var i = 0; i < Npcs.Count; i++)
        {
            yield return (EventKind.Npc, i, Npcs[i].X, Npcs[i].Y);
        }

        for (var i = 0; i < Signs.Count; i++)
        {
            yield return (EventKind.Sign, i, Signs[i].X, Signs[i].Y);
        }
    }

    private string EventLabel(EventKind kind, int i) => kind switch
    {
        EventKind.Warp => $"Warp ({Warps[i].X},{Warps[i].Y}) → {WarpTarget(Warps[i])} ({Warps[i].ToX},{Warps[i].ToY})",
        EventKind.Npc => $"{NpcName(Npcs[i])} ({Npcs[i].X},{Npcs[i].Y}) event 0x{Npcs[i].Event:X3}",
        _ => $"Sign ({Signs[i].X},{Signs[i].Y}) message {Signs[i].Value}",
    };

    private string EventsAt((int X, int Y) c)
    {
        var here = AllEvents().Where(ev => ev.X == c.X && ev.Y == c.Y).Select(ev => EventLabel(ev.Kind, ev.Index)).ToList();
        return here.Count == 0 ? "no event" : string.Join("; ", here);
    }

    private void FillEventList()
    {
        if (_area is null)
        {
            EventList.ItemsSource = null;
            return;
        }

        var items = AllEvents().Select(ev => EventRow(ev.Kind, ev.Index)).ToList();
        EventList.ItemsSource = items;
        if (_selectedEvent is { } s)
        {
            var index = AllEvents().ToList().FindIndex(ev => ev.Kind == s.Kind && ev.Index == s.Index);
            EventList.SelectedIndex = index;
        }
    }

    private bool _fillingList;

    private void OnEventListSelected(object? sender, SelectionChangedEventArgs e)
    {
        if (_fillingList || EventList.SelectedIndex < 0)
        {
            return;
        }

        var ev = AllEvents().ElementAt(EventList.SelectedIndex);
        _selectedEvent = (ev.Kind, ev.Index);
        if (_mode != Mode.Events)
        {
            SetMode(Mode.Events);
        }

        ShowProperties();
        RenderMap();
    }

    // ---- canvas ----

    private void EventsPressed((int X, int Y) c, PointerPressedEventArgs e)
    {
        _lastEventCell = c;
        var hit = AllEvents().Where(ev => ev.X == c.X && ev.Y == c.Y)
            .OrderBy(ev => ev.Kind == EventKind.Npc && NpcSprite(Npcs[ev.Index]) is not null ? 0 : 1).ToList();
        if (hit.Count == 0)
        {
            _selectedEvent = null;
        }
        else
        {
            // clicking again on a cell with several events cycles through them
            var cur = _selectedEvent is { } s ? hit.FindIndex(h => h.Kind == s.Kind && h.Index == s.Index) : -1;
            if (e.ClickCount == 2 && cur >= 0 && hit[cur].Kind == EventKind.Npc)
            {
                OpenScript(hit[cur].Index);              // double click: the NPC's event script
                return;
            }

            var next = hit[(cur + 1) % hit.Count];
            _selectedEvent = (next.Kind, next.Index);
            Begin();
            _movingEvent = true;
            e.Pointer.Capture(MapImage);
        }

        SyncEventSelection();
    }

    private void EventsMoved((int X, int Y) c)
    {
        if (!_movingEvent || _selectedEvent is not { } s)
        {
            return;
        }

        var (x, y) = Position(s);
        if (x != c.X || y != c.Y)
        {
            Edit(s, (byte)c.X, (byte)c.Y, null);
        }
    }

    private void EventsReleased()
    {
        if (_movingEvent)
        {
            _movingEvent = false;
            Commit();
            SyncEventSelection();
        }
    }

    private (int X, int Y) Position((EventKind Kind, int Index) s) => s.Kind switch
    {
        EventKind.Warp => (Warps[s.Index].X, Warps[s.Index].Y),
        EventKind.Npc => (Npcs[s.Index].X, Npcs[s.Index].Y),
        _ => (Signs[s.Index].X, Signs[s.Index].Y),
    };

    private void SyncEventSelection()
    {
        _fillingList = true;
        FillEventList();
        _fillingList = false;
        ShowProperties();
        RenderMap();
    }

    /// <summary>Changes the selected event: a new position and/or one field (by name).</summary>
    private void Edit((EventKind Kind, int Index) s, byte? x, byte? y, (string Field, int Value)? field)
    {
        if (_project is null || _area is null)
        {
            return;
        }

        MapEditing.TakeOwnership(_project.Areas, _area, DataKind(s.Kind));
        int F(string name, int current) => field is { } f && f.Field == name ? f.Value : current;
        switch (s.Kind)
        {
            case EventKind.Warp:
                var w = _area.Warps![s.Index];
                var nw = new Warp(x ?? (byte)F("x", w.X), y ?? (byte)F("y", w.Y), w.ToArea, (byte)F("dir", w.Dir),
                    (byte)F("unused0", w.Unused0), (byte)F("unused1", w.Unused1), (byte)F("to_x", w.ToX), (byte)F("to_y", w.ToY));
                // the target through WithTarget: past 255 (Meda2 ReCore) the unused bytes keep the id's high byte
                _area.Warps[s.Index] = field is { Field: "to_area" } t ? nw.WithTarget(t.Value) : nw;
                break;
            case EventKind.Npc:
                var n = _area.Npcs![s.Index];
                _area.Npcs[s.Index] = new Npc(x ?? (byte)F("x", n.X), y ?? (byte)F("y", n.Y), F("kind", n.Kind), F("event", n.Event),
                    (byte)F("anim", n.Anim), (byte)F("load_order", n.LoadOrder), (ushort)F("phases", n.Phases));
                break;
            default:
                var g = _area.Exits![s.Index];
                _area.Exits[s.Index] = new AreaExit(x ?? (byte)F("x", g.X), y ?? (byte)F("y", g.Y), (byte)F("mask", g.Mask), (ushort)F("message", g.Value));
                break;
        }

        _project.DirtyAreas.Add(_area.Id);
        RenderMap();
    }

    private void DrawEvents(MapRenderer.Frame f)
    {
        foreach (var (kind, index, x, y) in AllEvents().OrderBy(ev => ev.Kind == EventKind.Npc && NpcSprite(Npcs[ev.Index]) is not null ? 1 : 0))
        {
            if (kind == EventKind.Npc && NpcSprite(Npcs[index]) is { } sp && _project!.Sprites!.Frame(sp.Sheet, sp.Dir) is { } px)
            {
                Blit(f, px, 16, 24, x * 16, y * 16 - 8);
                if (_selectedEvent is { } sel && sel.Kind == kind && sel.Index == index)
                {
                    Box(f, x * 16, y * 16 - 8, 16, 24, 255, 255, 255);
                }

                continue;
            }

            var (r, g, b) = kind switch
            {
                EventKind.Warp => ((byte)250, (byte)210, (byte)40),
                EventKind.Npc when Npcs[index].Kind == 0 => ((byte)60, (byte)140, (byte)255),
                EventKind.Npc => ((byte)230, (byte)70, (byte)220),
                _ => ((byte)60, (byte)210, (byte)110),
            };
            FillRect(f, x * 16 + 2, y * 16 + 2, 12, 12, r, g, b, 0.55);
            Box(f, x * 16 + 2, y * 16 + 2, 12, 12, r, g, b);
            if (_selectedEvent is { } s && s.Kind == kind && s.Index == index)
            {
                Box(f, x * 16, y * 16, 16, 16, 255, 255, 255);
                Box(f, x * 16 + 1, y * 16 + 1, 14, 14, 0, 0, 0);
            }
        }
    }

    /// <summary>A row with the sprite (when there is one) and a text: event list, sprite picker.</summary>
    private Control SpriteRow(int sheet, int dir, string text)
    {
        var row = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8 };
        if (sheet >= 0 && _project?.Sprites?.Frame(sheet, dir) is { } px)
        {
            var image = new Image { Source = ToBitmapAlpha(new MapRenderer.Frame(16, 24, px)), Width = 24, Height = 36, Stretch = Avalonia.Media.Stretch.Fill };
            Avalonia.Media.RenderOptions.SetBitmapInterpolationMode(image, Avalonia.Media.Imaging.BitmapInterpolationMode.None);
            row.Children.Add(image);
        }
        else
        {
            row.Children.Add(new Border { Width = 24, Height = 36 });
        }

        row.Children.Add(new TextBlock { Text = text, VerticalAlignment = VerticalAlignment.Center, TextWrapping = Avalonia.Media.TextWrapping.Wrap, MaxWidth = 200 });
        return row;
    }

    private Control EventRow(EventKind kind, int i)
    {
        if (kind == EventKind.Npc && NpcSprite(Npcs[i]) is { } sp)
        {
            return SpriteRow(sp.Sheet, sp.Dir, EventLabel(kind, i));
        }

        var colour = kind switch
        {
            EventKind.Warp => Avalonia.Media.Color.FromRgb(250, 210, 40),
            EventKind.Npc => Avalonia.Media.Color.FromRgb(230, 70, 220),
            _ => Avalonia.Media.Color.FromRgb(60, 210, 110),
        };
        var row = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8 };
        row.Children.Add(new Border
        {
            Width = 24, Height = 24, Background = new Avalonia.Media.SolidColorBrush(colour, 0.6), CornerRadius = new Avalonia.CornerRadius(3),
        });
        row.Children.Add(new TextBlock { Text = EventLabel(kind, i), VerticalAlignment = VerticalAlignment.Center, TextWrapping = Avalonia.Media.TextWrapping.Wrap, MaxWidth = 200 });
        return row;
    }

    /// <summary>NPC sprites only (layer and collision modes), as RPG Maker keeps the events visible.</summary>
    private void DrawNpcSprites(MapRenderer.Frame f)
    {
        for (var i = 0; i < Npcs.Count; i++)
        {
            if (NpcSprite(Npcs[i]) is { } sp && _project!.Sprites!.Frame(sp.Sheet, sp.Dir) is { } px)
            {
                Blit(f, px, 16, 24, Npcs[i].X * 16, Npcs[i].Y * 16 - 8);
            }
        }
    }

    private static void Blit(MapRenderer.Frame f, byte[] px, int w, int h, int x0, int y0)
    {
        for (var y = 0; y < h; y++)
        {
            for (var x = 0; x < w; x++)
            {
                var o = (y * w + x) * 4;
                if (px[o + 3] != 0)
                {
                    Blend(f, x0 + x, y0 + y, px[o + 2], px[o + 1], px[o], 1);
                }
            }
        }
    }

    // ---- map properties (nothing selected) ----

    private void MapProperties()
    {
        var a = _area!;
        PropsTitle.Text = $"{a.Title ?? a.Name}";
        PropsPanel.Children.Add(new TextBlock
        {
            Text = $"{a.Name}, {a.Width / 2}×{a.Height / 2} tiles of 16 px. Select an event to edit it.",
            TextWrapping = Avalonia.Media.TextWrapping.Wrap, Opacity = 0.75,
        });
        MapSong(a);
        MapByte("Type", a.Type, v => a.Type = v);
        MapByte("Place on the town map", a.TownMapPlace, v => a.TownMapPlace = v);
        MapRandomBattles(a);

        for (var i = 0; i < 8; i++)
        {
            var k = i;
            MapByte($"Battle setting {i + 1}", a.BattleSettings[i], v => a.BattleSettings[k] = v);
        }

        var clear = new Button { Content = "Clear map…", Margin = new Avalonia.Thickness(0, 12, 0, 0), HorizontalAlignment = HorizontalAlignment.Stretch };
        ToolTip.SetTip(clear, "Empties the three layers, the collision (all walkable) and removes its warps, NPCs and signs. The map id stays (nothing that points at it breaks).");
        clear.Click += (_, _) =>
        {
            if (!_confirmClear)
            {
                _confirmClear = true;
                clear.Content = "Click again to clear " + a.Name;
                Avalonia.Threading.DispatcherTimer.RunOnce(() => { _confirmClear = false; clear.Content = "Clear map…"; }, TimeSpan.FromSeconds(4));
                return;
            }

            _confirmClear = false;
            ClearMap();
        };
        PropsPanel.Children.Add(clear);
    }

    private bool _confirmClear;

    /// <summary>
    /// The area's random Robattles: the game's 4 groups (40/30/20/10) or, in a mod, a list of any battles (0-65535),
    /// each with its own percent (area.json "encounter_groups" as a list; Meda2 ReCore).
    /// </summary>
    private void MapRandomBattles(Area a)
    {
        var host = new StackPanel { Spacing = 4 };
        PropsPanel.Children.Add(new TextBlock { Text = "Random Robattles", FontWeight = Avalonia.Media.FontWeight.SemiBold, Margin = new Avalonia.Thickness(0, 8, 0, 0) });
        PropsPanel.Children.Add(host);
        void Dirty(string what)
        {
            if (_project is not null && _area is not null)
            {
                _project.DirtyAreas.Add(_area.Id);
                Status($"{_area.Name}: {what} (saved with Ctrl+S)");
            }
        }

        void Build()
        {
            host.Children.Clear();
            if (_project?.IsMod == true)
            {
                var own = new CheckBox { Content = "Own chance per battle (any battle id)", IsChecked = a.RandomBattles is not null };
                ToolTip.SetTip(own, "On: a list of up to 32 battles (the game's 0-245 or the mod's battles/NNN.json, up to 65535), each with its own percent, adding up to 100. Off: the game's 4 groups, rolled 40/30/20/10.");
                own.IsCheckedChanged += (_, _) =>
                {
                    a.RandomBattles = own.IsChecked == true ? RandomBattles.FromGroups(a.EncounterGroups) : null;
                    Dirty(own.IsChecked == true ? "random battles as a list" : "random battles as the 4 groups");
                    Build();
                };
                host.Children.Add(own);
            }

            if (a.RandomBattles is not { } list)
            {
                for (var i = 0; i < 4; i++)
                {
                    var k = i;
                    var box = new NumericUpDown { Minimum = 0, Maximum = 255, Value = a.EncounterGroups[i], FormatString = "0", Increment = 1, HorizontalAlignment = HorizontalAlignment.Stretch };
                    box.ValueChanged += (_, e) =>
                    {
                        if (e.NewValue is { } v && (byte)v != a.EncounterGroups[k])
                        {
                            a.EncounterGroups[k] = (byte)v;
                            Dirty($"encounter group {k + 1} = {(byte)v}");
                        }
                    };
                    host.Children.Add(new TextBlock { Text = $"Group {i + 1} ({RandomBattles.GroupChances[i]}%): battle", Opacity = 0.8 });
                    host.Children.Add(box);
                }

                return;
            }

            var modBattles = _project?.Mod is { } mod ? Medabots.Data.Mods.ModBattles.Ids(mod.Root).ToHashSet() : [];
            var total = new TextBlock { TextWrapping = Avalonia.Media.TextWrapping.Wrap };
            void Total()
            {
                var error = RandomBattles.Check(list, modBattles.Contains);
                total.Text = $"Total {list.Sum(r => r.Chance)}%" + (error is null ? "" : $": {error}");
                if (error is null)
                {
                    total.ClearValue(TextBlock.ForegroundProperty);
                }
                else
                {
                    total.Foreground = Avalonia.Media.Brushes.OrangeRed;
                }
            }

            host.Children.Add(new TextBlock { Text = "Battle id · chance %", Opacity = 0.8 });
            foreach (var row in list)
            {
                var r = row;
                var grid = new Avalonia.Controls.Grid { ColumnDefinitions = new ColumnDefinitions("*,70,Auto"), ColumnSpacing = 4 };
                var battle = new NumericUpDown { Minimum = 0, Maximum = RandomBattles.MaxBattle, Value = r.Battle, FormatString = "0", Increment = 1 };
                var chance = new NumericUpDown { Minimum = 1, Maximum = 100, Value = r.Chance, FormatString = "0", Increment = 1, ShowButtonSpinner = false };
                var remove = new Button { Content = "×", IsEnabled = list.Count > 1 };
                ToolTip.SetTip(battle, "Battle id: 0-245 the game's, any other a battles/NNN.json of the mod");
                ToolTip.SetTip(chance, "Percent of this area's random Robattles");
                battle.ValueChanged += (_, e) =>
                {
                    if (e.NewValue is { } v && (int)v != r.Battle)
                    {
                        r.Battle = (int)v;
                        Dirty($"random battle {r.Battle}");
                        Total();
                    }
                };
                chance.ValueChanged += (_, e) =>
                {
                    if (e.NewValue is { } v && (int)v != r.Chance)
                    {
                        r.Chance = (int)v;
                        Dirty($"battle {r.Battle} at {r.Chance}%");
                        Total();
                    }
                };
                remove.Click += (_, _) =>
                {
                    list.Remove(r);
                    Dirty($"battle {r.Battle} out of the random ones");
                    Build();
                };
                Avalonia.Controls.Grid.SetColumn(chance, 1);
                Avalonia.Controls.Grid.SetColumn(remove, 2);
                grid.Children.Add(battle);
                grid.Children.Add(chance);
                grid.Children.Add(remove);
                host.Children.Add(grid);
            }

            var add = new Button { Content = "+ Battle", IsEnabled = list.Count < RandomBattles.Max, HorizontalAlignment = HorizontalAlignment.Stretch };
            add.Click += (_, _) =>
            {
                list.Add(new RandomBattle { Battle = list[^1].Battle, Chance = Math.Max(1, 100 - list.Sum(x => x.Chance)) });
                Dirty("a random battle added");
                Build();
            };
            host.Children.Add(add);
            Total();
            host.Children.Add(total);
        }

        Build();
    }

    /// <summary>The map's song: a list named by the maps that play each song (and the mod's .ogg files), up to 254 in a mod.</summary>
    private void MapSong(Area a)
    {
        var labels = MusicWindow.Labels(_project!);
        var count = _project!.IsMod ? labels.Length : Medabots.Data.Mods.ModMusic.GameSongs;
        var box = new ComboBox { ItemsSource = labels.Take(count).ToList(), HorizontalAlignment = HorizontalAlignment.Stretch, MaxDropDownHeight = 420 };
        box.SelectedIndex = a.Song < count ? a.Song : -1;
        box.SelectionChanged += (_, _) =>
        {
            if (box.SelectedIndex is var v and >= 0 && v != a.Song && _area is not null)
            {
                a.Song = (byte)v;
                _project.DirtyAreas.Add(_area.Id);
                Status($"{_area.Name}: music = {v} (saved with Ctrl+S)");
            }
        };
        var music = new Button { Content = "♪", Width = 36 };
        ToolTip.SetTip(music, "The songs: hear them, give the mod its own (.ogg)");
        music.Click += (_, _) => new MusicWindow(_project, _settings, Status).Show(this);
        var row = new DockPanel();
        DockPanel.SetDock(music, Dock.Right);
        row.Children.Add(music);
        row.Children.Add(box);
        PropsPanel.Children.Add(new TextBlock { Text = "Music", Opacity = 0.8 });
        PropsPanel.Children.Add(row);
    }

    private void MapByte(string label, byte value, Action<byte> set)
    {
        var box = new NumericUpDown { Minimum = 0, Maximum = 255, Value = value, FormatString = "0", Increment = 1, HorizontalAlignment = HorizontalAlignment.Stretch };
        box.ValueChanged += (_, e) =>
        {
            if (e.NewValue is { } v && (byte)v != value && _project is not null && _area is not null)
            {
                set((byte)v);
                value = (byte)v;
                _project.DirtyAreas.Add(_area.Id);
                Status($"{_area.Name}: {label} = {value} (saved with Ctrl+S; built with the ROM)");
            }
        };
        PropsPanel.Children.Add(new TextBlock { Text = label, Opacity = 0.8 });
        PropsPanel.Children.Add(box);
    }

    /// <summary>Apagar = limpar (decision of the user): layers to 0, collision walkable, no events; the id stays.</summary>
    private void ClearMap()
    {
        if (_project is null || _area is null)
        {
            return;
        }

        Begin();
        foreach (var name in _area.Tilemaps.Where(n => n is not null).Distinct())
        {
            var blob = _project.Areas.GfxData[name!];
            Array.Clear(blob, MapLayer.HeaderBytes, blob.Length - MapLayer.HeaderBytes);
            _project.DirtyLayers.Add(name!);
        }

        foreach (var kind in new[] { AreaDataKind.Collision, AreaDataKind.Warps, AreaDataKind.Npcs, AreaDataKind.Exits })
        {
            MapEditing.TakeOwnership(_project.Areas, _area, kind);
        }

        if (_area.Collision is { } col)
        {
            Array.Clear(col);
        }

        _area.Warps?.Clear();
        _area.Npcs?.Clear();
        _area.Exits?.Clear();
        _project.DirtyAreas.Add(_area.Id);
        Commit();
        _selectedEvent = null;
        SyncEventSelection();
        var shared = _area.Tilemaps.Where(n => n is not null && _allAreas.Count(o => o.Tilemaps.Contains(n)) > 1).ToList();
        Status($"{_area.Name} cleared (Ctrl+Z undoes)." + (shared.Count > 0 ? " Its layers were shared with other maps, which are now empty too." : ""));
    }

    // ---- add / delete ----

    private void AddEvent(EventKind kind)
    {
        if (_project is null || _area is null)
        {
            return;
        }

        Begin();
        MapEditing.TakeOwnership(_project.Areas, _area, DataKind(kind));
        var (x, y) = ((byte)_lastEventCell.X, (byte)_lastEventCell.Y);
        int index;
        switch (kind)
        {
            case EventKind.Warp:
                (_area.Warps ??= []).Add(new Warp(x, y, (byte)_area.Id, 0, 0, 0, x, y));
                index = _area.Warps.Count - 1;
                break;
            case EventKind.Npc:
                (_area.Npcs ??= []).Add(new Npc(x, y, 0, 0, 0, 8, 0xFFFF));
                index = _area.Npcs.Count - 1;
                break;
            default:
                (_area.Exits ??= []).Add(new AreaExit(x, y, 15, 0));
                index = _area.Exits.Count - 1;
                break;
        }

        _project.DirtyAreas.Add(_area.Id);
        Commit();
        _selectedEvent = (kind, index);
        SetMode(Mode.Events);
        SyncEventSelection();
        Status($"{kind} added at ({x},{y}). Edit it on the right.");
    }

    private void OnAddWarp(object? sender, RoutedEventArgs e) => AddEvent(EventKind.Warp);

    private void OnAddNpc(object? sender, RoutedEventArgs e) => AddEvent(EventKind.Npc);

    private void OnAddSign(object? sender, RoutedEventArgs e) => AddEvent(EventKind.Sign);

    private void OnDeleteEvent(object? sender, RoutedEventArgs e)
    {
        if (_project is null || _area is null || _selectedEvent is not { } s)
        {
            return;
        }

        Begin();
        MapEditing.TakeOwnership(_project.Areas, _area, DataKind(s.Kind));
        switch (s.Kind)
        {
            case EventKind.Warp: _area.Warps!.RemoveAt(s.Index); break;
            case EventKind.Npc: _area.Npcs!.RemoveAt(s.Index); break;
            default: _area.Exits!.RemoveAt(s.Index); break;
        }

        _project.DirtyAreas.Add(_area.Id);
        Commit();
        _selectedEvent = null;
        SyncEventSelection();
    }

    // ---- properties ----

    private void ShowProperties()
    {
        PropsPanel.Children.Clear();
        if (_area is null)
        {
            PropsTitle.Text = "Properties";
            return;
        }

        if (_selectedEvent is not { } s)
        {
            MapProperties();
            return;
        }

        var shared = _area.Owners.TryGetValue(DataKind(s.Kind), out var o) && o != _area.Id;
        PropsTitle.Text = s.Kind switch { EventKind.Warp => "Warp", EventKind.Npc => "NPC / trigger", _ => "Sign" };
        if (shared)
        {
            PropsPanel.Children.Add(new TextBlock
            {
                Text = $"This map borrows its {DataKind(s.Kind)} from {_allAreas[o].Name}; editing gives it its own copy.",
                TextWrapping = Avalonia.Media.TextWrapping.Wrap, Opacity = 0.75,
            });
        }

        switch (s.Kind)
        {
            case EventKind.Warp:
                var w = Warps[s.Index];
                Field(s, "x", "X (16 px)", w.X, 0, 255);
                Field(s, "y", "Y (16 px)", w.Y, 0, 255);
                MapField(s, w.Target);
                Field(s, "to_x", "Arrive at X", w.ToX, 0, 255);
                Field(s, "to_y", "Arrive at Y", w.ToY, 0, 255);
                Field(s, "dir", "Direction / flags", w.Dir, 0, 255);
                if (w.Target <= 255) // past 255 the two bytes are the target's (Warp.WithTarget)
                {
                    Field(s, "unused0", "Camera X (unused byte 1)", w.Unused0, 0, 255);
                    Field(s, "unused1", "Camera Y (unused byte 2)", w.Unused1, 0, 255);
                }
                break;
            case EventKind.Npc:
                var n = Npcs[s.Index];
                NpcHeader(n);
                SpriteFields(s, n);
                Field(s, "x", "X (16 px)", n.X, 0, 255);
                Field(s, "y", "Y (16 px)", n.Y, 0, 255);
                Field(s, "kind", "Kind (0 = NPC, 4/8 = trigger…)", n.Kind, 0, 15);
                Field(s, "event", "Event (script id)", n.Event, 0, 0xFFF);
                ScriptSummary(s.Index, n);
                Field(s, "load_order", "Load order", n.LoadOrder, 0, 255);
                Field(s, "phases", "Story phases (bit mask)", n.Phases, 0, 0xFFFF);
                break;
            default:
                var g = Signs[s.Index];
                Field(s, "x", "X (16 px)", g.X, 0, 255);
                Field(s, "y", "Y (16 px)", g.Y, 0, 255);
                Field(s, "mask", "Facing directions (bit mask)", g.Mask, 0, 255);
                Field(s, "message", "Message", g.Value, 0, 255);
                break;
        }
    }

    /// <summary>The first lines the NPC's event says, and the button that opens its script.</summary>
    private void ScriptSummary(int index, Npc n)
    {
        if (_project is null)
        {
            return;
        }

        if (_project.Mod is { } mod)
        {
            var file = Medabots.Data.Mods.ModEvents.FileOf(mod.Root, n.Event);
            PropsPanel.Children.Add(new TextBlock
            {
                Text = File.Exists(file) ? $"Script: events/{n.Event:D4}.evt of the mod."
                                         : $"Script {n.Event}: the base game's (the mod has no events/{n.Event:D4}.evt).",
                Opacity = 0.8, TextWrapping = Avalonia.Media.TextWrapping.Wrap,
            });
            var edit = new Button { Content = File.Exists(file) ? "Edit the mod's script…" : "Change it in the mod…", Margin = new Avalonia.Thickness(0, 6, 0, 0) };
            ToolTip.SetTip(edit, $"Opens script {n.Event} (the game's, or the mod's events/{n.Event:D4}.evt); Apply writes it to the mod.");
            edit.Click += (_, _) => OpenScript(index);
            PropsPanel.Children.Add(edit);
            return;
        }

        var story = _project.Story;
        if (n.Event >= story.Scripts.Scripts.Count)
        {
            PropsPanel.Children.Add(new TextBlock { Text = $"Event {n.Event} has no script.", Opacity = 0.8 });
            return;
        }

        var open = new Button { Content = "Edit event script…", Margin = new Avalonia.Thickness(0, 6, 0, 0) };
        open.Click += (_, _) => OpenScript(index);
        var fresh = new Button { Content = "New event for this NPC", Margin = new Avalonia.Thickness(0, 6, 0, 0) };
        ToolTip.SetTip(fresh, "A new script (the next free id) with a new message, set as this NPC's event. Other NPCs that used the old event keep it.");
        fresh.Click += (_, _) => NewScript(index);
        var buttons = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 6 };
        buttons.Children.Add(open);
        buttons.Children.Add(fresh);
        PropsPanel.Children.Add(buttons);
        var said = new List<string>();
        foreach (var line in story.ScriptSource(n.Event).Split((char)10))
        {
            var t = line.Trim();
            if (!t.StartsWith("message ", StringComparison.Ordinal))
            {
                continue;
            }

            var a = t[8..].Split(',', StringSplitOptions.TrimEntries);
            if (a.Length == 2 && int.TryParse(a[0], out var bank) && int.TryParse(a[1], out var id) && story.Message(bank, id) is { } msg)
            {
                said.Add(System.Text.RegularExpressions.Regex.Replace(msg, "<[^>]*>", "").Replace((char)10, ' ').Trim());
            }

            if (said.Count == 2)
            {
                break;
            }
        }

        foreach (var m in said)
        {
            PropsPanel.Children.Add(new TextBlock
            {
                Text = "“" + (m.Length > 140 ? m[..140] + "…" : m) + "”", TextWrapping = Avalonia.Media.TextWrapping.Wrap,
                FontStyle = Avalonia.Media.FontStyle.Italic, Opacity = 0.85,
            });
        }
    }

    /// <summary>A new event for the NPC: the next script id, with a new message in bank 0 that it says.</summary>
    private void NewScript(int index)
    {
        if (_project is null || _area is null || _selectedEvent is not { Kind: EventKind.Npc } s)
        {
            return;
        }

        var story = _project.Story;
        try
        {
            var msg = story.AddMessage(2, "...");
            var id = story.AddScript(string.Join((char)10, "self_face_player", $"message 2, {msg}", "end", ""));
            Begin();
            Edit(s, null, null, ("event", id));
            Commit();
            FillEventList();
            ShowProperties();
            Status($"New event {id} with message 2, {msg}: write what the NPC says. Save to keep it.");
            OpenScript(index);
        }
        catch (InvalidOperationException e)
        {
            Status(e.Message);
        }
    }

    private void OpenScript(int index)
    {
        if (_project is null || index >= Npcs.Count)
        {
            return;
        }

        var n = Npcs[index];
        if (n.Event >= _project.Story.Scripts.Scripts.Count)
        {
            Status($"Event {n.Event} has no script.");
            return;
        }

        var who = $"{NpcName(n)} on {_area?.Title ?? _area?.Name}";
        new ScriptEditorWindow(_project, n.Event, who, () => Status(_project.IsMod
            ? $"Script {n.Event} of the mod changed (events/{n.Event:D4}.evt): Play to try it."
            : $"Event {n.Event} changed: Save (Ctrl+S) to keep it, Build to try it.")).Show(this);
    }

    /// <summary>Who the NPC is: the sprite (facing and front) and the character's name.</summary>
    private void NpcHeader(Npc n)
    {
        if (NpcSprite(n) is not { } sp || _project?.Sprites is not { } sprites)
        {
            PropsPanel.Children.Add(new TextBlock
            {
                Text = n.Anim == 0xFF ? "No sprite: an invisible trigger (step on it to run the event)." : "Sprite slot outside the map's sheet list.",
                TextWrapping = Avalonia.Media.TextWrapping.Wrap, Opacity = 0.8,
            });
            return;
        }

        var row = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8 };
        foreach (var dir in new[] { sp.Dir, 1 })
        {
            if (sprites.Frame(sp.Sheet, dir) is { } px)
            {
                var image = new Image { Source = ToBitmapAlpha(new MapRenderer.Frame(16, 24, px)), Width = 48, Height = 72, Stretch = Avalonia.Media.Stretch.Fill };
                Avalonia.Media.RenderOptions.SetBitmapInterpolationMode(image, Avalonia.Media.Imaging.BitmapInterpolationMode.None);
                row.Children.Add(image);
            }
        }

        row.Children.Add(new TextBlock
        {
            Text = $"{sprites.Name(sp.Sheet) ?? (sprites.ModSheets.ContainsKey(sp.Sheet) ? "the mod's sheet" : "(no name)")}\nsheet {sp.Sheet}, facing {Directions[sp.Dir]}",
            VerticalAlignment = VerticalAlignment.Center, TextWrapping = Avalonia.Media.TextWrapping.Wrap,
        });
        PropsPanel.Children.Add(row);
    }

    /// <summary>Sheet (slot of the map's list, with the character's name) and direction instead of the raw byte.</summary>
    private void SpriteFields((EventKind Kind, int Index) s, Npc n)
    {
        var slots = SheetSlots();
        var sprites = _project?.Sprites;
        var items = slots.Select((id, i) => (Slot: i, Sheet: sprites?.ResolveSlot(id) ?? id % MapEditing.WideCode))
            .Select(c => new SpriteChoice(c.Sheet, $"slot {c.Slot}: {sprites?.Name(c.Sheet) ?? (sprites?.ModSheets.ContainsKey(c.Sheet) == true ? "the mod's" : "")} (sheet {c.Sheet})")).ToList();
        items.Add(new SpriteChoice(-1, "none (invisible trigger)"));
        var slotBox = new ComboBox
        {
            ItemsSource = items, SelectedIndex = n.Anim == 0xFF ? items.Count - 1 : Math.Min(n.Anim >> 4, items.Count - 1),
            HorizontalAlignment = HorizontalAlignment.Stretch,
            ItemTemplate = new Avalonia.Controls.Templates.FuncDataTemplate<SpriteChoice>((choice, _) => SpriteRow(choice.Sheet, 1, choice.Text)),
        };
        var dirBox = new ComboBox
        {
            ItemsSource = Directions, SelectedIndex = n.Anim == 0xFF ? 1 : n.Anim & 3,
            HorizontalAlignment = HorizontalAlignment.Stretch, IsEnabled = n.Anim != 0xFF,
        };

        void Changed()
        {
            var none = slotBox.SelectedIndex == items.Count - 1;
            var anim = none ? 0xFF : (slotBox.SelectedIndex << 4) | (n.Anim == 0xFF ? 0 : n.Anim & 0x0C) | Math.Max(0, dirBox.SelectedIndex);
            if (anim != n.Anim)
            {
                Begin();
                Edit(s, null, null, ("anim", anim));
                Commit();
                SyncEventSelection();
            }
        }

        slotBox.SelectionChanged += (_, _) => Changed();
        dirBox.SelectionChanged += (_, _) => Changed();
        PropsPanel.Children.Add(new TextBlock { Text = "Sprite (sheets of this map)", Opacity = 0.8 });
        PropsPanel.Children.Add(slotBox);
        PropsPanel.Children.Add(new TextBlock { Text = "Facing", Opacity = 0.8 });
        PropsPanel.Children.Add(dirBox);

        // any sheet by its number: the map's list gets a slot for it (a mod's new sheets, 336 and up, on Meda2 ReCore)
        var wide = _project?.IsMod == true;
        var number = new NumericUpDown
        {
            Minimum = wide ? 0 : 1, Maximum = wide ? 65534 : 191, Value = n.Anim == 0xFF ? 1 : NpcSprite(n)?.Sheet ?? 1,
            FormatString = "0", Increment = 1, HorizontalAlignment = HorizontalAlignment.Stretch,
        };
        var use = new Button { Content = "Use this sheet" };
        ToolTip.SetTip(use, wide
            ? "Any field sheet by its number, the game's or the mod's sheets/NNN.png (336 and up: new ones). The map's sheet list gets a slot for it (up to 14)."
            : "Any of the game's field sheets 1-191 by its number. The map's sheet list gets a slot for it (up to 14).");
        use.Click += (_, _) =>
        {
            if (_project is null || _area is null || number.Value is not { } v)
            {
                return;
            }

            var sheet = (int)v;
            if (sheet == 0xFF)
            {
                Status("Sheet 255 cannot be named: it ends the list.");
                return;
            }

            Begin();
            try
            {
                var slot = MapEditing.UseSheet(_project.Areas, _area, sheet, wide);
                Edit(s, null, null, ("anim", (slot << 4) | (n.Anim == 0xFF ? 1 : n.Anim & 0x0F)));
                Commit();
                Status($"Sheet {sheet} is slot {slot} of this map's list.");
            }
            catch (InvalidOperationException ex)
            {
                _pending = null;
                Status(ex.Message);
                return;
            }

            SyncEventSelection();
            RenderMap();
        };
        PropsPanel.Children.Add(new TextBlock { Text = "Another sheet (its number)", Opacity = 0.8 });
        var row = new DockPanel();
        DockPanel.SetDock(use, Dock.Right);
        row.Children.Add(use);
        row.Children.Add(number);
        PropsPanel.Children.Add(row);
    }

    internal static Avalonia.Media.Imaging.WriteableBitmap ToBitmapAlpha(MapRenderer.Frame frame)
    {
        var bmp = new Avalonia.Media.Imaging.WriteableBitmap(new Avalonia.PixelSize(frame.Width, frame.Height), new Avalonia.Vector(96, 96),
            Avalonia.Platform.PixelFormat.Bgra8888, Avalonia.Platform.AlphaFormat.Unpremul);
        using var fb = bmp.Lock();
        for (var y = 0; y < frame.Height; y++)
        {
            System.Runtime.InteropServices.Marshal.Copy(frame.Bgra, y * frame.Width * 4, fb.Address + y * fb.RowBytes, frame.Width * 4);
        }

        return bmp;
    }

    private void Field((EventKind Kind, int Index) s, string name, string label, int value, int min, int max)
    {
        var box = new NumericUpDown { Minimum = min, Maximum = max, Value = value, FormatString = "0", Increment = 1, HorizontalAlignment = HorizontalAlignment.Stretch };
        box.ValueChanged += (_, e) =>
        {
            if (e.NewValue is { } v && (int)v != value)
            {
                Begin();
                Edit(s, null, null, (name, (int)v));
                Commit();
                value = (int)v;
                _fillingList = true;
                FillEventList();
                _fillingList = false;
            }
        };
        PropsPanel.Children.Add(new TextBlock { Text = label, Opacity = 0.8 });
        PropsPanel.Children.Add(box);
    }

    private void MapField((EventKind Kind, int Index) s, int toArea)
    {
        var combo = new ComboBox { ItemsSource = _allAreas.Select(a => $"{a.Id:D3}  {a.Title ?? a.Name}").ToList(), SelectedIndex = toArea, HorizontalAlignment = HorizontalAlignment.Stretch, MaxDropDownHeight = 500 };
        combo.SelectionChanged += (_, _) =>
        {
            if (combo.SelectedIndex >= 0 && combo.SelectedIndex != toArea)
            {
                Begin();
                Edit(s, null, null, ("to_area", combo.SelectedIndex));
                Commit();
                toArea = combo.SelectedIndex;
                _fillingList = true;
                FillEventList();
                _fillingList = false;
            }
        };
        PropsPanel.Children.Add(new TextBlock { Text = "Goes to map", Opacity = 0.8 });
        PropsPanel.Children.Add(combo);
    }
}
