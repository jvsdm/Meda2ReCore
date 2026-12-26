using Avalonia.Controls;
using Avalonia.Controls.Primitives;
using Avalonia.Input;
using Avalonia.Interactivity;
using Avalonia.Media;
using Avalonia.VisualTree;
using Medabots.Data.Maps;
using Medabots.Data.Rom;

namespace Medabots.Studio;

/// <summary>
/// Modes (layers, collision, events), tools (select, pencil, eraser, rectangle, bucket, picker), the brush (a tile, a
/// block of the tileset, an object or a copied selection), the object palette and undo/redo.
/// </summary>
public partial class MainWindow
{
    private enum Mode { Layers, Collision, Events }

    private enum Tool { Select, Pencil, Eraser, Rect, Bucket, Picker }

    /// <summary>What the pencil stamps: per layer a block of cells (null = that layer is not touched).</summary>
    /// <summary>
    /// A brush. <paramref name="GridX"/>/<paramref name="GridY"/>: the parity of the cell it was taken from (1 = half a
    /// 16 px block off): the 16 px brush lays it on that footing, so a wall picked on the 13th row is painted on odd rows.
    /// </summary>
    /// <paramref name="FromSet"/>/<paramref name="FromArea"/>: a piece of a map with another tileset, still in that tileset's
    /// cells; it is brought into this map's tileset before it paints (<see cref="BringForeignPiece"/>).
    private sealed record Stamp(int Width, int Height, uint[]?[] Layers, bool SkipEmpty, string What, int GridX = 0, int GridY = 0,
        AreaSet? FromSet = null, Area? FromArea = null);

    private Mode _mode = Mode.Layers;
    private Tool _tool = Tool.Pencil;
    private Stamp _stamp = new(1, 1, [null, [1], null], false, "tile 1");
    private byte _collisionValue = 1;
    private (int X, int Y)? _dragStart;
    private (int X, int Y)? _dragNow;
    private bool _dragging;
    private (int X0, int Y0, int X1, int Y1)? _selection;
    private List<MapObject> _objects = [];
    private List<(MapObject Obj, int X, int Y)> _objectPlaces = [];
    private MapObject? _selectedObject;
    private (int X, int Y)? _tilesetDragStart;

    /// <summary>
    /// The palette of 16 px blocks (BlockSheet) of the map shown, built when the map, the layer or the view changes; not
    /// after painting, so the blocks do not move under the pointer.
    /// </summary>
    private BlockSheet? _sheet;
    private (int X0, int Y0, int X1, int Y1)? _sheetSel;

    private bool InBlocks => BlockView.IsChecked == true;

    /// <summary>The block palette's layers: the ground alone on layer 3, else front and middle together (furniture).</summary>
    private int[] SheetLayers => EditLayer == 2 ? [2] : [0, 1];

    private readonly Stack<(int Area, AreaSnapshot Before, AreaSnapshot After)> _history = new();
    private readonly Stack<(int Area, AreaSnapshot Before, AreaSnapshot After)> _future = new();
    private AreaSnapshot? _pending;
    private readonly HashSet<(int X, int Y)> _strokeGround = [];
    private readonly Dictionary<string, MapEditing.GroundRules> _groundRules = [];

    // ---- modes and tools ----

    private void OnMode(object? sender, RoutedEventArgs e)
    {
        SetMode(sender == ModeCollision ? Mode.Collision : sender == ModeEvents ? Mode.Events : Mode.Layers);
    }

    private void SetMode(Mode mode)
    {
        _mode = mode;
        ModeLayers.IsChecked = mode == Mode.Layers;
        ModeCollision.IsChecked = mode == Mode.Collision;
        ModeEvents.IsChecked = mode == Mode.Events;
        LeftTabs.IsVisible = mode != Mode.Events;            // the tileset, except in events mode
        EventsPanel.IsVisible = mode == Mode.Events;
        if (mode == Mode.Collision)
        {
            LeftTabs.SelectedIndex = 2;
        }
        else if (mode == Mode.Events)
        {
            SetTool(Tool.Select);
        }
        else if (LeftTabs.SelectedIndex == 2)
        {
            LeftTabs.SelectedIndex = 0;
        }

        _selection = null;
        RenderMap();
    }

    private void OnTool(object? sender, RoutedEventArgs e) =>
        SetTool(sender == ToolSelect ? Tool.Select : sender == ToolEraser ? Tool.Eraser : sender == ToolRect ? Tool.Rect
            : sender == ToolBucket ? Tool.Bucket : sender == ToolPicker ? Tool.Picker : Tool.Pencil);

    private void SetTool(Tool tool)
    {
        _tool = tool;
        ToolSelect.IsChecked = tool == Tool.Select;
        ToolPencil.IsChecked = tool == Tool.Pencil;
        ToolEraser.IsChecked = tool == Tool.Eraser;
        ToolRect.IsChecked = tool == Tool.Rect;
        ToolBucket.IsChecked = tool == Tool.Bucket;
        ToolPicker.IsChecked = tool == Tool.Picker;
        if (tool != Tool.Select)
        {
            _selection = null;
        }

        RenderMap();
    }

    private static string CollisionLabel(int v) => v switch
    {
        0 => "0 · walk",
        1 => "1 · wall",
        2 => "2 · warp / door",
        _ => $"{v} · action {v}",
    };

    private static (byte R, byte G, byte B) CollisionColour(int v) => v switch
    {
        1 => (230, 40, 40),
        2 => (250, 210, 40),
        _ => ((byte)(60 + v * 37 % 190), (byte)(90 + v * 71 % 160), (byte)(200 - v * 23 % 120)),
    };

    private void OnCollisionValue(object? sender, SelectionChangedEventArgs e)
    {
        _collisionValue = (byte)Math.Max(0, CollisionList.SelectedIndex);
        RenderBrushPreview();
    }

    // ---- cells ----

    /// <summary>The cell under the pointer: 8 px in layer mode, 16 px in collision and event modes.</summary>
    private (int X, int Y)? Cell(PointerEventArgs e)
    {
        if (_area is null)
        {
            return null;
        }

        var p = e.GetPosition(MapImage);
        var size = _mode == Mode.Layers ? 8 : 16;
        var (x, y) = ((int)Math.Floor(p.X / size), (int)Math.Floor(p.Y / size));
        var (w, h) = _mode == Mode.Layers ? (_area.Width, _area.Height) : (_area.Width / 2, _area.Height / 2);
        return x >= 0 && y >= 0 && x < w && y < h ? (x, y) : null;
    }

    private void OnMapPressed(object? sender, PointerPressedEventArgs e)
    {
        if (!e.GetCurrentPoint(MapImage).Properties.IsLeftButtonPressed || Cell(e) is not { } c || _project is null)
        {
            return;
        }

        _lastTile = _mode == Mode.Layers ? (c.X / 2, c.Y / 2) : c;
        if (_mode == Mode.Events)
        {
            EventsPressed(c, e);
            return;
        }

        switch (_tool)
        {
            case Tool.Picker:
                Pick(c.X, c.Y);
                return;
            case Tool.Bucket:
                Begin();
                Fill(c.X, c.Y);
                Commit();
                return;
        }

        _dragStart = _dragNow = c;
        _dragging = true;
        e.Pointer.Capture(MapImage);
        if (_tool is Tool.Pencil or Tool.Eraser)
        {
            Begin();
            Apply([c], c);
        }

        RenderMap();
    }

    private void OnMapMoved(object? sender, PointerEventArgs e)
    {
        if (Cell(e) is not { } c || _area is null || _project is null)
        {
            return;
        }

        HoverStatus(Describe(c));
        if (_mode == Mode.Events)
        {
            EventsMoved(c);
            return;
        }

        if (!_dragging || _dragNow == c)
        {
            return;
        }

        var last = _dragNow ?? c;
        _dragNow = c;
        if (_tool is Tool.Pencil or Tool.Eraser)
        {
            Apply(Line(last, c), _dragStart ?? c);
        }
        else
        {
            RenderMap();
        }
    }

    private void OnMapReleased(object? sender, PointerReleasedEventArgs e)
    {
        e.Pointer.Capture(null);
        if (_mode == Mode.Events)
        {
            EventsReleased();
            return;
        }

        if (!_dragging || _dragStart is not { } a || _dragNow is not { } b)
        {
            _dragging = false;
            return;
        }

        _dragging = false;
        var (x0, y0, x1, y1) = (Math.Min(a.X, b.X), Math.Min(a.Y, b.Y), Math.Max(a.X, b.X), Math.Max(a.Y, b.Y));
        if (_tool == Tool.Rect)
        {
            Begin();
            if (_mode == Mode.Layers && NineSlice.IsChecked == true && _stamp.Width >= 3 && _stamp.Height >= 3)
            {
                if (Snapped)
                {
                    (x0, y0) = (Lo(x0, _stamp.GridX), Lo(y0, _stamp.GridY));
                    (x1, y1) = (Math.Min(Lo(x1, _stamp.GridX) + 1, _area!.Width - 1), Math.Min(Lo(y1, _stamp.GridY) + 1, _area.Height - 1));
                }

                NineSliceFill(x0, y0, x1, y1);
            }
            else
            {
                var cells = new List<(int, int)>();
                for (var y = y0; y <= y1; y++)
                {
                    for (var x = x0; x <= x1; x++)
                    {
                        cells.Add((x, y));
                    }
                }

                Apply(cells, a);
            }
        }
        else if (_tool == Tool.Select)
        {
            _selection = (x0, y0, x1, y1);
            Status($"Selection {x1 - x0 + 1}×{y1 - y0 + 1}: Ctrl+C copy, Ctrl+X cut, Del clear.");
        }

        Commit();
        _dragStart = _dragNow = null;
        RenderMap();
    }

    private string Describe((int X, int Y) c)
    {
        var a = _area!;
        if (_mode == Mode.Layers)
        {
            var layer = a.Tilemaps[EditLayer];
            var cell = layer is null ? 0u : MapRenderer.GetMapCell(_area!, _project!.Areas.GfxData[layer], c.X, c.Y);
            return $"{a.Name}  cell ({c.X},{c.Y})  16 px ({c.X / 2},{c.Y / 2})  |  layer {EditLayer + 1}: {CellBits.Describe(cell, a.IsFree)}" +
                   $"{(CellBits.HFlip(cell, a.IsFree) ? ", H" : "")}{(CellBits.VFlip(cell, a.IsFree) ? ", V" : "")}  |  brush: {_stamp.What}";
        }

        var col = CollisionAt(c.X, c.Y);
        return $"{a.Name}  16 px ({c.X},{c.Y})  |  collision {CollisionLabel(col)}" + (_mode == Mode.Events ? "  |  " + EventsAt(c) : "");
    }

    private static IEnumerable<(int X, int Y)> Line((int X, int Y) a, (int X, int Y) b)
    {
        int dx = Math.Abs(b.X - a.X), dy = -Math.Abs(b.Y - a.Y), sx = a.X < b.X ? 1 : -1, sy = a.Y < b.Y ? 1 : -1, err = dx + dy;
        var (x, y) = a;
        while (true)
        {
            yield return (x, y);
            if (x == b.X && y == b.Y)
            {
                yield break;
            }

            var e2 = 2 * err;
            if (e2 >= dy)
            {
                err += dy;
                x += sx;
            }

            if (e2 <= dx)
            {
                err += dx;
                y += sy;
            }
        }
    }

    // ---- writing ----

    /// <summary>Writes the brush (pattern anchored at <paramref name="anchor"/>) or the eraser into the cells.</summary>
    private void Apply(IEnumerable<(int X, int Y)> cells, (int X, int Y) anchor)
    {
        if (_project is null || _area is null)
        {
            return;
        }

        var changed = false;
        if (_mode == Mode.Collision)
        {
            MapEditing.TakeOwnership(_project.Areas, _area, AreaDataKind.Collision);
            var value = _tool == Tool.Eraser ? (byte)0 : _collisionValue;
            foreach (var (x, y) in cells)
            {
                var i = y * (_area.Width / 2) + x;
                if (_area.Collision is { } col && i >= 0 && i < col.Length && col[i] != value)
                {
                    col[i] = value;
                    changed = true;
                }
            }

            if (changed)
            {
                _project.DirtyAreas.Add(_area.Id);
            }

            RenderMap();
            return;
        }

        if (_tool != Tool.Eraser && _stamp.FromArea is not null)
        {
            Status("The piece is still being brought into this tileset.");
            return;
        }

        var stamp = _tool == Tool.Eraser
            ? new Stamp(1, 1, Enumerable.Range(0, 3).Select(l => l == EditLayer ? new uint[] { 0 } : null).ToArray(), false, "eraser", _stamp.GridX, _stamp.GridY)
            : _stamp;
        if (Snapped)
        {
            // whole 16 px tiles: each cell hit paints its 2×2 block, the pattern starts on a tile's corner; the tiles are
            // on the brush's footing (half a block off when it was picked half a block off)
            var (gx, gy) = (stamp.GridX, stamp.GridY);
            cells = cells.Select(c => (X: Lo(c.X, gx), Y: Lo(c.Y, gy)))
                .SelectMany(c => new[] { (c.X, c.Y), (c.X + 1, c.Y), (c.X, c.Y + 1), (c.X + 1, c.Y + 1) })
                .Where(c => c.Item1 >= 0 && c.Item2 >= 0 && c.Item1 < _area.Width && c.Item2 < _area.Height).Distinct().ToList();
            anchor = (Lo(anchor.X, gx), Lo(anchor.Y, gy));
        }

        foreach (var (x, y) in cells)
        {
            var (sx, sy) = (Mod(x - anchor.X, stamp.Width), Mod(y - anchor.Y, stamp.Height));
            for (var l = 0; l < 3; l++)
            {
                if (stamp.Layers[l] is not { } src || _area.Tilemaps[l] is not { } name)
                {
                    continue;
                }

                var v = src[sy * stamp.Width + sx];
                if (stamp.SkipEmpty && !CellBits.Used(v, _area.IsFree))
                {
                    continue;
                }

                if (MapRenderer.SetMapCell(_area!, _project.Areas.GfxData[name], x, y, v))
                {
                    _project.DirtyLayers.Add(name);
                    changed = true;
                }

                if (l == 2)
                {
                    _strokeGround.Add((x, y));
                }
            }
        }

        if (changed)
        {
            RenderMap();
        }
    }

    private static int Mod(int a, int b) => ((a % b) + b) % b;

    /// <summary>The corner of the 16 px tile holding cell <paramref name="v"/> on a grid of parity <paramref name="parity"/> (0 even, 1 half a tile off).</summary>
    private static int Lo(int v, int parity) => ((v - parity) & ~1) + parity;

    /// <summary>The 16 px brush (the "16 px brush" box): pick and paint whole tiles of 2×2 cells, in layer mode.</summary>
    private bool Snapped => _mode == Mode.Layers && Snap16.IsChecked == true;

    /// <summary>
    /// The brush stretched over the rectangle: its corners at the corners, its edges repeated along the sides, its middle
    /// repeated inside (how a road, a plaza or a lake keeps its borders at any size).
    /// </summary>
    private void NineSliceFill(int x0, int y0, int x1, int y1)
    {
        if (_project is null || _area is null)
        {
            return;
        }

        var st = _stamp;
        int Src(int v, int lo, int hi, int size) =>
            v == lo ? 0 : v == hi ? size - 1 : 1 + Mod(v - lo - 1, size - 2);
        var changed = false;
        for (var y = y0; y <= y1; y++)
        {
            for (var x = x0; x <= x1; x++)
            {
                var (sx, sy) = (Src(x, x0, x1, st.Width), Src(y, y0, y1, st.Height));
                for (var l = 0; l < 3; l++)
                {
                    if (st.Layers[l] is not { } src || _area.Tilemaps[l] is not { } name)
                    {
                        continue;
                    }

                    var v = src[sy * st.Width + sx];
                    if (st.SkipEmpty && !CellBits.Used(v, _area.IsFree))
                    {
                        continue;
                    }

                    if (MapRenderer.SetMapCell(_area!, _project.Areas.GfxData[name], x, y, v))
                    {
                        _project.DirtyLayers.Add(name);
                        changed = true;
                    }
                }
            }
        }

        if (changed)
        {
            RenderMap();
        }
    }

    private byte CollisionAt(int x, int y)
    {
        var owner = _area!.Owners.TryGetValue(AreaDataKind.Collision, out var o) ? _allAreas[o] : _area;
        var i = y * (_area.Width / 2) + x;
        return owner.Collision is { } col && i >= 0 && i < col.Length ? col[i] : (byte)0;
    }

    private void Fill(int x, int y)
    {
        if (_project is null || _area is null)
        {
            return;
        }

        int w, h;
        Func<int, int, int> read;
        if (_mode == Mode.Collision)
        {
            (w, h) = (_area.Width / 2, _area.Height / 2);
            read = (cx, cy) => CollisionAt(cx, cy);
        }
        else
        {
            if (_area.Tilemaps[EditLayer] is not { } name)
            {
                return;
            }

            var blob = _project.Areas.GfxData[name];
            (w, h) = (_area.Width, _area.Height);
            read = (cx, cy) => (int)MapRenderer.GetMapCell(_area!, blob, cx, cy);
        }

        var target = read(x, y);
        var seen = new bool[w * h];
        var region = new List<(int, int)>();
        var queue = new Queue<(int X, int Y)>();
        queue.Enqueue((x, y));
        seen[y * w + x] = true;
        while (queue.Count > 0)
        {
            var (cx, cy) = queue.Dequeue();
            region.Add((cx, cy));
            foreach (var (nx, ny) in new[] { (cx + 1, cy), (cx - 1, cy), (cx, cy + 1), (cx, cy - 1) })
            {
                if (nx >= 0 && ny >= 0 && nx < w && ny < h && !seen[ny * w + nx] && read(nx, ny) == target)
                {
                    seen[ny * w + nx] = true;
                    queue.Enqueue((nx, ny));
                }
            }
        }

        Apply(region, (x, y));
    }

    private void Pick(int x, int y)
    {
        if (_project is null || _area is null)
        {
            return;
        }

        if (_mode == Mode.Collision)
        {
            CollisionList.SelectedIndex = CollisionAt(x, y);
            SetTool(Tool.Pencil);
            return;
        }

        if (_area.Tilemaps[EditLayer] is not { } name)
        {
            return;
        }

        var cell = MapRenderer.GetMapCell(_area!, _project.Areas.GfxData[name], x, y);
        SetBrush(cell);
        FlipH.IsChecked = CellBits.HFlip(cell, _area.IsFree);
        FlipV.IsChecked = CellBits.VFlip(cell, _area.IsFree);
        if (!_area.IsFree)
        {
            BankBox.Value = cell >> 12;
        }
        SetTool(Tool.Pencil);
    }

    private void SetBrush(uint cell)
    {
        _selectedObject = null;
        _stamp = new Stamp(1, 1, Enumerable.Range(0, 3).Select(l => l == EditLayer ? new[] { cell } : null).ToArray(), false,
            CellBits.Describe(cell, _area?.IsFree == true));
        RenderTileset();
        RenderObjects();
        TileInfo.Text = $"Brush: {_stamp.What}";
    }

    // ---- selection clipboard ----

    private void Copy(bool cut)
    {
        if (_project is null || _area is null || _selection is not { } s || _mode != Mode.Layers || _area.Tilemaps[EditLayer] is not { } name)
        {
            return;
        }

        var (w, h) = (s.X1 - s.X0 + 1, s.Y1 - s.Y0 + 1);
        var blob = _project.Areas.GfxData[name];
        var cells = new uint[w * h];
        for (var y = 0; y < h; y++)
        {
            for (var x = 0; x < w; x++)
            {
                cells[y * w + x] = MapRenderer.GetMapCell(_area!, blob, s.X0 + x, s.Y0 + y);
            }
        }

        _clipboard = new Stamp(w, h, Enumerable.Range(0, 3).Select(l => l == EditLayer ? cells : null).ToArray(), false, $"copy {w}×{h}", s.X0 & 1, s.Y0 & 1);
        if (cut)
        {
            ClearSelection();
        }

        Status($"Copied {w}×{h} cells of layer {EditLayer + 1}. Ctrl+V to paint with them.");
    }

    private Stamp? _clipboard;

    private void ClearSelection()
    {
        if (_selection is not { } s || _mode == Mode.Events)
        {
            return;
        }

        Begin();
        var cells = new List<(int, int)>();
        for (var y = s.Y0; y <= s.Y1; y++)
        {
            for (var x = s.X0; x <= s.X1; x++)
            {
                cells.Add((x, y));
            }
        }

        var tool = _tool;
        _tool = Tool.Eraser;
        Apply(cells, (s.X0, s.Y0));
        _tool = tool;
        Commit();
    }

    private void Paste()
    {
        if (_clipboard is null)
        {
            return;
        }

        _stamp = _clipboard;
        _selectedObject = null;
        SetTool(Tool.Pencil);
        RenderBrushPreview();
        Status($"Brush: {_stamp.What}.");
    }

    // ---- undo / redo ----

    private void Begin()
    {
        if (_project is not null && _area is not null)
        {
            _pending = MapEditing.Snapshot(_project.Areas, _area);
        }
    }

    private void Commit()
    {
        if (_pending is null || _project is null || _area is null)
        {
            _strokeGround.Clear();
            return;
        }

        if (_mode == Mode.Layers && AutoBorders.IsChecked == true && _strokeGround.Count > 0 && _area.Tilemaps[2] is { } ground && !_area.IsFree)
        {
            var key = $"{_area.Tiles}|{_area.Palette}";
            if (!_groundRules.TryGetValue(key, out var rules))
            {
                _groundRules[key] = rules = MapEditing.Ground(_project.Areas, _area);
            }

            var blob = _project.Areas.GfxData[ground];
            var (ox, oy) = MapRenderer.Origin(_area, BitConverter.ToInt32(blob, 0), BitConverter.ToInt32(blob, 4));
            var fixedCells = MapEditing.FixBorders(blob, _strokeGround.Select(c => (c.X + ox, c.Y + oy)).ToList(), rules);
            if (fixedCells > 0)
            {
                _project.DirtyLayers.Add(ground);
                Status($"Auto borders: {fixedCells} cell(s) around the painted ground adjusted.");
                RenderMap();
            }
        }

        _strokeGround.Clear();

        var after = MapEditing.Snapshot(_project.Areas, _area);
        if (!MapEditing.Same(_pending, after))
        {
            _history.Push((_area.Id, _pending, after));
            _future.Clear();
        }

        _pending = null;
    }

    private void OnUndo(object? sender, RoutedEventArgs e) => Step(_history, _future, undo: true);

    private void OnCut(object? sender, RoutedEventArgs e) => Copy(cut: true);

    private void OnCopy(object? sender, RoutedEventArgs e) => Copy(cut: false);

    private void OnPaste(object? sender, RoutedEventArgs e) => Paste();

    private void OnDelete(object? sender, RoutedEventArgs e)
    {
        if (_mode == Mode.Events)
        {
            OnDeleteEvent(sender, e);
        }
        else
        {
            ClearSelection();
        }
    }

    private void OnModeLayers(object? sender, RoutedEventArgs e) => SetMode(Mode.Layers);

    private void OnModeCollision(object? sender, RoutedEventArgs e) => SetMode(Mode.Collision);

    private void OnModeEvents(object? sender, RoutedEventArgs e) => SetMode(Mode.Events);

    private void OnRedo(object? sender, RoutedEventArgs e) => Step(_future, _history, undo: false);

    private void Step(Stack<(int Area, AreaSnapshot Before, AreaSnapshot After)> from, Stack<(int Area, AreaSnapshot Before, AreaSnapshot After)> to, bool undo)
    {
        if (_project is null || from.Count == 0)
        {
            return;
        }

        var entry = from.Pop();
        to.Push(entry);
        var snap = undo ? entry.Before : entry.After;
        MapEditing.Restore(_project.Areas, snap);
        foreach (var l in snap.Layers.Keys)
        {
            _project.DirtyLayers.Add(l);
        }

        foreach (var id in snap.Records.Keys)
        {
            _project.DirtyAreas.Add(id);
        }

        if (_area?.Id != entry.Area)
        {
            SelectArea(_allAreas[entry.Area]);
        }

        FillEventList();
        ShowProperties();
        RenderMap();
        Status(undo ? "Undone." : "Redone.");
    }

    // ---- keyboard ----

    private void OnKey(object? sender, KeyEventArgs e)
    {
        if (e.Source is TextBox || (e.Source as Control)?.FindAncestorOfType<NumericUpDown>() is not null)
        {
            return;
        }

        var ctrl = (e.KeyModifiers & KeyModifiers.Control) != 0;
        var handled = true;
        switch (e.Key)
        {
            case Key.S when ctrl: OnSave(this, new RoutedEventArgs()); break;
            case Key.N when ctrl: OnNew(this, new RoutedEventArgs()); break;
            case Key.O when ctrl: OnOpen(this, new RoutedEventArgs()); break;
            case Key.M when ctrl: OnNewMap(this, new RoutedEventArgs()); break;
            case Key.P when ctrl: MapPicker.Open(); break;
            case Key.F5: OnBuild(this, new RoutedEventArgs()); break;
            case Key.F6: OnPlay(this, new RoutedEventArgs()); break;
            case Key.Z when ctrl: OnUndo(this, new RoutedEventArgs()); break;
            case Key.Y when ctrl: OnRedo(this, new RoutedEventArgs()); break;
            case Key.C when ctrl: Copy(cut: false); break;
            case Key.X when ctrl: Copy(cut: true); break;
            case Key.V when ctrl: Paste(); break;
            case Key.Delete when _mode == Mode.Events: OnDeleteEvent(this, new RoutedEventArgs()); break;
            case Key.Delete: ClearSelection(); break;
            case Key.M: SetTool(Tool.Select); break;
            case Key.B: SetTool(Tool.Pencil); break;
            case Key.E: SetTool(Tool.Eraser); break;
            case Key.R: SetTool(Tool.Rect); break;
            case Key.G: SetTool(Tool.Bucket); break;
            case Key.I: SetTool(Tool.Picker); break;
            case Key.D1 or Key.NumPad1 when ctrl: SetMode(Mode.Layers); break;
            case Key.D2 or Key.NumPad2 when ctrl: SetMode(Mode.Collision); break;
            case Key.D3 or Key.NumPad3 when ctrl: SetMode(Mode.Events); break;
            case Key.Escape: _selection = null; RenderMap(); break;
            default: handled = false; break;
        }

        e.Handled = handled;
    }

    // ---- overlays ----

    private void DrawCollision(MapRenderer.Frame f)
    {
        for (var y = 0; y < _area!.Height / 2; y++)
        {
            for (var x = 0; x < _area.Width / 2; x++)
            {
                var v = CollisionAt(x, y);
                if (v != 0)
                {
                    var (r, g, b) = CollisionColour(v);
                    FillRect(f, x * 16, y * 16, 16, 16, r, g, b, 0.45);
                    Box(f, x * 16, y * 16, 16, 16, r, g, b);
                }
            }
        }
    }

    private void DrawToolOverlay(MapRenderer.Frame f)
    {
        var size = _mode == Mode.Layers ? 8 : 16;
        if (_selection is { } s && _mode != Mode.Events)
        {
            Box(f, s.X0 * size, s.Y0 * size, (s.X1 - s.X0 + 1) * size, (s.Y1 - s.Y0 + 1) * size, 255, 255, 255, dashed: true);
        }

        if (_dragging && _tool is Tool.Rect or Tool.Select && _dragStart is { } a && _dragNow is { } b)
        {
            var (x0, y0) = (Math.Min(a.X, b.X), Math.Min(a.Y, b.Y));
            Box(f, x0 * size, y0 * size, (Math.Abs(a.X - b.X) + 1) * size, (Math.Abs(a.Y - b.Y) + 1) * size, 255, 255, 255, dashed: _tool == Tool.Select);
        }
    }

    // ---- brush preview ----

    private void RenderBrushPreview()
    {
        if (_project is null || !HasArt(_area))
        {
            return;
        }

        if (_mode == Mode.Collision)
        {
            var v = _tool == Tool.Eraser ? 0 : _collisionValue;
            var (r, g, b) = CollisionColour(v);
            var f = new MapRenderer.Frame(16, 16, new byte[16 * 16 * 4]);
            FillRect(f, 0, 0, 16, 16, r, g, b, 1);
            BrushImage.Source = ToBitmap(f);
            BrushText.Text = $"Collision {CollisionLabel(v)}";
            return;
        }

        if (_mode == Mode.Events)
        {
            BrushImage.Source = null;
            BrushText.Text = "Events: select, drag, or add with the buttons below.";
            return;
        }

        if (_tool == Tool.Eraser)
        {
            BrushImage.Source = null;
            BrushText.Text = $"Eraser on layer {EditLayer + 1}";
            return;
        }

        var stamp = _stamp;
        var frame = new MapRenderer.Frame(stamp.Width * 8, stamp.Height * 8, new byte[stamp.Width * stamp.Height * 64 * 4]);
        FillRect(frame, 0, 0, frame.Width, frame.Height, 0x30, 0x30, 0x30, 1);
        var paint = MapRenderer.Painter(_project.Areas, _area!);
        for (var l = 2; l >= 0; l--)
        {
            if (stamp.Layers[l] is not { } cells)
            {
                continue;
            }

            for (var y = 0; y < stamp.Height; y++)
            {
                for (var x = 0; x < stamp.Width; x++)
                {
                    paint(cells[y * stamp.Width + x], frame.Bgra, frame.Width, x * 8, y * 8, false);
                }
            }
        }

        BrushImage.Source = ToBitmap(frame);
        var layers = string.Join(" + ", Enumerable.Range(0, 3).Where(l => stamp.Layers[l] is not null).Select(l => (l + 1).ToString()));
        BrushText.Text = $"{stamp.What}{Environment.NewLine}{stamp.Width}×{stamp.Height} cells, layer {layers}  |  {_tool}";
    }

    // ---- tile palette ----

    /// <summary>The map has something to paint with: a GBA tileset or a free one.</summary>
    private static bool HasArt(Area? a) => a is not null && (a.Tiles is not null || a.IsFree);

    /// <summary>Tiles a row in the tile palette: 16, or the free tileset's PNG.</summary>
    private int TilesetColumns => _area?.FreeTileset is { } f && _project is not null ? _project.Areas.FreeColumns.GetValueOrDefault(f, 16) : 16;

    private void RenderTileset()
    {
        if (_project is null || !HasArt(_area))
        {
            TilesetImage.Source = null;
            return;
        }

        BankRow.IsVisible = !InBlocks && !_area!.IsFree;
        if (InBlocks)
        {
            RenderBlockSheet();
            return;
        }

        var cols = TilesetColumns;
        var frame = _area!.IsFree
            ? MapRenderer.RenderFreeTileset(_project.Areas.GfxData[_area.FreeTileset!], cols)
            : MapRenderer.RenderTileset(_project.Areas.GfxData[_area.Tiles!], Palette(_project, _area), (int)(BankBox.Value ?? 0));
        if (_stamp.Layers[EditLayer] is { } cells && _selectedObject is null && _stamp.What.StartsWith("tile"))
        {
            var t = _area.IsFree ? FreeLayer.Tile(cells[0]) : (int)(cells[0] & 0x3FF);
            Box(frame, t % cols * 8 - 1, t / cols * 8 - 1, _stamp.Width * 8 + 2, _stamp.Height * 8 + 2, 255, 255, 255);
        }

        if (_area.IsFree)
        {
            TileInfo.Text = $"Free tileset: {FreeTiles.Count(_project.Areas.GfxData[_area.FreeTileset!])} tiles in their own colours (no 896 limit, no banks).";
        }

        TilesetImage.Source = ToBitmap(frame);
        TilesetImage.Width = frame.Width;
        TilesetImage.Height = frame.Height;
        TilesetZoom.LayoutTransform = new ScaleTransform(2, 2);
        RenderBrushPreview();
    }

    private void OnBankChanged(object? sender, NumericUpDownValueChangedEventArgs e)
    {
        if (_stamp.What.StartsWith("tile") && _stamp.Layers[EditLayer] is { } cells && _area?.IsFree != true)
        {
            var bank = (int)(BankBox.Value ?? 0);
            _stamp = _stamp with { Layers = Enumerable.Range(0, 3).Select(l => l == EditLayer ? cells.Select(c => (uint)((c & 0x0FFF) | bank << 12)).ToArray() : null).ToArray() };
        }

        RenderTileset();
    }

    private (int X, int Y) TilesetCell(PointerEventArgs e)
    {
        var p = e.GetPosition(TilesetImage);
        if (InBlocks && _sheet is { } sh)
        {
            return (Math.Clamp((int)(p.X / 8), 0, sh.Width - 1), Math.Clamp((int)(p.Y / 8), 0, Math.Max(0, sh.Height - 1)));
        }

        return (Math.Clamp((int)(p.X / 8), 0, TilesetColumns - 1), Math.Max(0, (int)(p.Y / 8)));
    }

    private void OnBlockViewChanged(object? sender, RoutedEventArgs e)
    {
        _sheet = null;
        RenderTileset();
    }

    private void OnLayerChanged(object? sender, SelectionChangedEventArgs e)
    {
        _sheet = null;
        _sheetSel = null;
        if (_project is not null && _area is not null)
        {
            RenderTileset();
        }

        RenderMap();
    }

    /// <summary>The block palette: the maps as they are drawn, the furniture's layers middle then front over a dark ground.</summary>
    private void RenderBlockSheet()
    {
        var (srcSet, srcArea) = PieceSource();
        var sh = _sheet ??= BlockSheet.Build(srcSet, srcArea, SheetLayers, _source is null ? ImportedPictures() : null);
        var (w, h) = (sh.Width * 8, Math.Max(2, sh.Height) * 8);
        var frame = new MapRenderer.Frame(w, h, new byte[w * h * 4]);
        FillRect(frame, 0, 0, w, h, 0x26, 0x28, 0x2B, 1);
        var paint = MapRenderer.Painter(srcSet, srcArea);
        for (var y = 0; y < sh.Height; y++)
        {
            for (var x = 0; x < sh.Width; x++)
            {
                if (!sh.Used[y * sh.Width + x])
                {
                    continue;
                }

                FillRect(frame, x * 8, y * 8, 8, 8, 0x3A, 0x3D, 0x42, 1);
                for (var l = sh.Layers.Length - 1; l >= 0; l--)
                {
                    paint(sh.At(l, x, y), frame.Bgra, w, x * 8, y * 8, false);
                }
            }
        }

        foreach (var (row, _) in sh.Bands.Skip(1))
        {
            FillRect(frame, 0, row * 8 - 9, w, 2, 0x80, 0x80, 0x80, 0.6);   // the gap before another map
        }

        if (_sheetSel is { } sel && _stamp.What.StartsWith("piece", StringComparison.Ordinal))
        {
            Box(frame, sel.X0 * 8, sel.Y0 * 8, (sel.X1 - sel.X0 + 1) * 8, (sel.Y1 - sel.Y0 + 1) * 8, 255, 255, 255);
        }

        TilesetImage.Source = ToBitmap(frame);
        TilesetImage.Width = frame.Width;
        TilesetImage.Height = frame.Height;
        TilesetZoom.LayoutTransform = new ScaleTransform(2, 2);
        TileInfo.Text = Budget() + "\n" + (sh.Height == 0
            ? "Nothing yet: these maps draw nothing on this layer."
            : $"{(EditLayer == 2 ? "The ground (layer 3)" : "Furniture (layers 1 + 2)")} of {sh.Bands.Count(b => b.Area >= 0)} map(s), as they are drawn." +
              (sh.Bands.Any(b => b.Area < 0) ? $" Your pictures: {sh.Bands.Count(b => b.Area < 0)}, after this map." : "") +
              " Click a piece, or drag for a bigger one: it is painted on the same footing it has here." +
              (_source is null ? "" : " From another tileset: it is brought into this map's (tiles and the closest colours) when you let go."));
        RenderBrushPreview();
    }

    /// <summary>
    /// A rectangle of the palette becomes the brush: every layer of the sheet, empty cells included (they clear). With
    /// the 16 px brush it is whole tiles of 2×2 cells, on the footing of its first cell (a cell's parity in the sheet is
    /// its parity in its map).
    /// </summary>
    private void SheetBlock((int X, int Y) a, (int X, int Y) b)
    {
        if (_sheet is not { } sh || sh.Height == 0)
        {
            return;
        }

        var (x0, y0, x1, y1) = (Math.Min(a.X, b.X), Math.Min(a.Y, b.Y), Math.Max(a.X, b.X), Math.Max(a.Y, b.Y));
        if (Snapped)
        {
            (x0, x1) = EvenSpan(a.X, b.X, sh.Width);
            (y0, y1) = EvenSpan(a.Y, b.Y, sh.Height);
        }

        _sheetSel = (x0, y0, x1, y1);
        var (w, h) = (x1 - x0 + 1, y1 - y0 + 1);
        _selectedObject = null;
        var (srcSet, srcArea) = PieceSource();
        var foreign = srcArea.Tiles != _area!.Tiles || srcArea.FreeTileset != _area.FreeTileset || srcSet != _project!.Areas;
        _stamp = new Stamp(w, h, sh.Cells(x0, y0, x1, y1), false,
            $"piece {w}×{h} cells ({(sh.Layers.Length == 1 ? "ground" : "layers 1 + 2")})" + (foreign ? $" of {srcArea.Title ?? srcArea.Name}" : ""),
            x0 & 1, y0 & 1, foreign ? srcSet : null, foreign ? srcArea : null);
        if (_tool is not (Tool.Pencil or Tool.Rect or Tool.Bucket))
        {
            SetTool(Tool.Pencil);
        }

        RenderTileset();
    }

    /// <summary>From the pressed cell <paramref name="a"/> (a 16 px tile's corner) to <paramref name="b"/>: whole tiles, inside 0..<paramref name="size"/>.</summary>
    private static (int Lo, int Hi) EvenSpan(int a, int b, int size)
    {
        var (lo, hi) = b >= a ? (a, Math.Max(a + 1, b)) : (b, a + 1);
        if ((hi - lo) % 2 == 0)
        {
            if (b >= a)
            {
                hi++;
            }
            else
            {
                lo--;
            }
        }

        if (hi > size - 1)
        {
            (lo, hi) = (lo - (hi - (size - 1)), size - 1);
        }

        if (lo < 0)
        {
            (lo, hi) = (0, Math.Min(size - 1, hi - lo));
        }

        return (lo, hi);
    }

    private void OnTilesetPressed(object? sender, PointerPressedEventArgs e)
    {
        _tilesetDragStart = TilesetCell(e);
        if (InBlocks && Snapped && _sheet is { } sh)
        {
            // the 16 px tile around the click: its corner is the cell boundary nearest the click, up and left
            var p = e.GetPosition(TilesetImage);
            _tilesetDragStart = (Math.Clamp((int)Math.Round(p.X / 8) - 1, 0, Math.Max(0, sh.Width - 2)),
                Math.Clamp((int)Math.Round(p.Y / 8) - 1, 0, Math.Max(0, sh.Height - 2)));
        }

        e.Pointer.Capture(TilesetImage);
        PickFromPalette(_tilesetDragStart.Value, _tilesetDragStart.Value);
    }

    private void OnTilesetMoved(object? sender, PointerEventArgs e)
    {
        if (_tilesetDragStart is { } a)
        {
            PickFromPalette(a, TilesetCell(e));
        }
    }

    private void PickFromPalette((int X, int Y) a, (int X, int Y) b)
    {
        if (InBlocks)
        {
            SheetBlock(a, b);
        }
        else
        {
            TilesetBlock(a, b);
        }
    }

    private async void OnTilesetReleased(object? sender, PointerReleasedEventArgs e)
    {
        _tilesetDragStart = null;
        e.Pointer.Capture(null);
        if (_stamp.FromArea is not null)
        {
            await BringForeignPiece();
        }
    }

    /// <summary>A block of the tileset (as laid out in the palette) becomes the brush, with the bank and flips chosen.</summary>
    private void TilesetBlock((int X, int Y) a, (int X, int Y) b)
    {
        var (x0, y0, x1, y1) = (Math.Min(a.X, b.X), Math.Min(a.Y, b.Y), Math.Max(a.X, b.X), Math.Max(a.Y, b.Y));
        var cols = TilesetColumns;
        if (Snap16.IsChecked == true)
        {
            (x0, y0, x1, y1) = (x0 & ~1, y0 & ~1, Math.Min(x1 | 1, cols - 1), y1 | 1);
        }

        var (w, h) = (x1 - x0 + 1, y1 - y0 + 1);
        var bank = (int)(BankBox.Value ?? 0);
        var (fh, fv) = (FlipH.IsChecked == true, FlipV.IsChecked == true);
        var free = _area!.IsFree;
        var count = free ? FreeTiles.Count(_project!.Areas.GfxData[_area.FreeTileset!]) : int.MaxValue;
        var cells = new uint[w * h];
        for (var y = 0; y < h; y++)
        {
            for (var x = 0; x < w; x++)
            {
                var sx = fh ? x1 - x : x0 + x;
                var sy = fv ? y1 - y : y0 + y;
                var t = sy * cols + sx;
                cells[y * w + x] = free
                    ? (t < count ? FreeLayer.Cell(t, fh, fv) : 0u)
                    : (uint)(t | (fh ? 0x400 : 0) | (fv ? 0x800 : 0) | bank << 12);
            }
        }

        _selectedObject = null;
        _stamp = new Stamp(w, h, Enumerable.Range(0, 3).Select(l => l == EditLayer ? cells : null).ToArray(), false,
            free ? (w * h == 1 ? CellBits.Describe(cells[0], true) : $"tiles {w}×{h}")
                 : w * h == 1 ? $"tile {cells[0] & 0x3FF} bank {bank}" : $"tiles {w}×{h} bank {bank}");
        if (_tool is not (Tool.Pencil or Tool.Rect or Tool.Bucket))
        {
            SetTool(Tool.Pencil);
        }

        RenderTileset();
        TileInfo.Text = $"Brush: {_stamp.What}";
    }

    // ---- object palette ----

    private void RenderObjects()
    {
        if (_project is null || !HasArt(_area))
        {
            ObjectsImage.Source = null;
            return;
        }

        const int width = 140, gap = 4;
        var paint = MapRenderer.Painter(_project.Areas, _area!);
        var items = _objects.Where(o => o.Width * o.Height > 2).OrderByDescending(o => o.Height).ThenByDescending(o => o.Width).ToList();
        _objectPlaces = [];
        int x = gap, y = gap, row = 0;
        foreach (var o in items)
        {
            var (w, h) = (o.Width * 8, o.Height * 8);
            if (x + w + gap > Math.Max(width, w + 2 * gap) && x > gap)
            {
                x = gap;
                y += row + gap;
                row = 0;
            }

            _objectPlaces.Add((o, x, y));
            x += w + gap;
            row = Math.Max(row, h);
        }

        var sheetW = Math.Max(width, items.Count == 0 ? width : items.Max(o => o.Width * 8) + 2 * gap);
        var frame = new MapRenderer.Frame(sheetW, Math.Max(16, y + row + gap), new byte[sheetW * Math.Max(16, y + row + gap) * 4]);
        FillRect(frame, 0, 0, frame.Width, frame.Height, 0x24, 0x26, 0x2A, 1);
        foreach (var (o, ox, oy) in _objectPlaces)
        {
            FillRect(frame, ox, oy, o.Width * 8, o.Height * 8, 0x33, 0x36, 0x3A, 1);
            foreach (var layer in new[] { o.Middle, o.Front })
            {
                for (var cy = 0; cy < o.Height; cy++)
                {
                    for (var cx = 0; cx < o.Width; cx++)
                    {
                        paint(layer[cy * o.Width + cx], frame.Bgra, frame.Width, ox + cx * 8, oy + cy * 8, false);
                    }
                }
            }

            if (ReferenceEquals(o, _selectedObject))
            {
                Box(frame, ox - 2, oy - 2, o.Width * 8 + 4, o.Height * 8 + 4, 255, 255, 255);
            }
        }

        ObjectsImage.Source = ToBitmap(frame);
        ObjectsImage.Width = frame.Width;
        ObjectsImage.Height = frame.Height;
        ObjectsZoom.LayoutTransform = new ScaleTransform(2, 2);
        RenderBrushPreview();
    }

    private void OnObjectPressed(object? sender, PointerPressedEventArgs e)
    {
        var p = e.GetPosition(ObjectsImage);
        foreach (var (o, x, y) in _objectPlaces)
        {
            if (p.X >= x && p.Y >= y && p.X < x + o.Width * 8 && p.Y < y + o.Height * 8)
            {
                _selectedObject = o;
                _stamp = new Stamp(o.Width, o.Height, [o.Front, o.Middle, null], true, $"object {o.Width}×{o.Height} (from {o.SourceMap}, used {o.Uses}×)");
                SetMode(Mode.Layers);
                SetTool(Tool.Pencil);
                RenderObjects();
                ObjectInfo.Text = $"Brush: {_stamp.What}. It paints layers 1 and 2 together; the ground stays.";
                return;
            }
        }
    }
}
