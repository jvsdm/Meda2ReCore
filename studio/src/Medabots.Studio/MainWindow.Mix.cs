using Avalonia.Interactivity;
using Medabots.Data.Maps;

namespace Medabots.Studio;

/// <summary>
/// Mixing tilesets (Tiles tab): "Pieces from" any map, of the mod or of the 2 Core (the library of the original ROM);
/// a piece of another tileset is brought into this map's when picked (tiles added, the closest colours of this map:
/// option A), the tileset's budget is shown, and its unused tiles can be taken out.
/// </summary>
public partial class MainWindow
{
    private const string ThisMap = "This map's tileset";
    private const string LibraryPrefix = "2 Core · ";

    /// <summary>Where the palette's pieces come from: null = this map (and the maps sharing its tileset).</summary>
    private (AreaSet Set, Area Area)? _source;

    private readonly Dictionary<string, (AreaSet Set, Area Area)> _sources = [];

    private (AreaSet Set, Area Area) PieceSource() => _source ?? (_project!.Areas, _area!);

    /// <summary>The list of "Pieces from": this map, the mod's maps, then the game's (when the original ROM is set).</summary>
    private void FillPieceSources()
    {
        _sources.Clear();
        var items = new List<string> { ThisMap };
        if (_project is null)
        {
            PiecesFrom.Items = items;
            return;
        }

        foreach (var a in _pickable.Where(HasArt))
        {
            var label = Label(a);
            _sources[label] = (_project.Areas, a);
            items.Add(label);
        }

        if (_project.Library is { } lib)
        {
            foreach (var a in lib.Areas.Where(a => HasArt(a) && a.Tilemaps[0] is not null))
            {
                var label = LibraryPrefix + $"{a.Id:D3}  {a.Title ?? a.Name}";
                _sources[label] = (lib, a);
                items.Add(label);
            }
        }

        PiecesFrom.Items = items;
        PiecesFrom.Selected = ThisMap;
        PiecesHint.IsVisible = _project.IsMod && _project.Library is null;
    }

    private void OnPieceSourcePicked(object? sender, string label)
    {
        _source = _sources.TryGetValue(label, out var s) && !(s.Set == _project!.Areas && s.Area == _area) ? s : null;
        _sheet = null;
        _sheetSel = null;
        RenderTileset();
    }

    /// <summary>The open map's tileset: tiles used of the game's room, banks no map of its palette uses.</summary>
    private string Budget()
    {
        if (_project is not null && _area is { IsFree: true })
        {
            return $"This tileset: {FreeTiles.Count(_project.Areas.GfxData[_area.FreeTileset!])} tiles in free colours (no limit, no banks)";
        }

        if (_project is null || _area?.Tiles is null || _area.Palette is null)
        {
            return "";
        }

        var tiles = _project.Areas.GfxData[_area.Tiles].Length / 32;
        var used = TilesetImport.UsedBanks(_project.Areas, _area.Palette);
        var free = Enumerable.Range(0, TilesetImport.ModBanks).Where(b => !used.Contains(b)).ToList();
        return $"This tileset: {tiles} of {TilesetImport.MaxTiles} tiles · free colour banks: {(free.Count == 0 ? "none" : string.Join(", ", free))}";
    }

    /// <summary>
    /// The brush is a piece of another tileset: its tiles come into this map's tileset and its colours take this map's
    /// closest ones (a free bank only for a colour too far). When colours changed, the eye decides first.
    /// </summary>
    private async Task BringForeignPiece()
    {
        if (_project?.Mod is not { } mod || _area is null || _stamp is not { FromSet: { } from, FromArea: { } source } piece)
        {
            if (_project is { IsMod: false })
            {
                Status("Pieces of another tileset come in a mod of Meda2 ReCore for now.");
                _stamp = _stamp with { FromSet = null, FromArea = null, Layers = new uint[]?[3] };
            }

            return;
        }

        if (_area.IsFree)
        {
            BringIntoFree(from, source, piece);
            return;
        }

        if (source.IsFree)
        {
            Status("A piece of a free-colours map comes only into a free-colours map (Free colours converts this one).");
            _stamp = _stamp with { Layers = new uint[]?[3], FromSet = null, FromArea = null, What = "nothing" };
            RenderBrushPreview();
            return;
        }

        PieceImport r;
        try
        {
            r = TilesetImport.BringPiece(from, source, piece.Layers, piece.Width, _project.Areas, _area);
        }
        catch (InvalidOperationException ex)
        {
            Status($"{ex.Message} (Remove unused tiles may make room.)");
            _stamp = _stamp with { Layers = new uint[]?[3], FromSet = null, FromArea = null, What = "nothing (the piece did not fit)" };
            RenderBrushPreview();
            return;
        }

        if (r.ClosestTiles > 0 || r.BanksFilled.Count > 0)
        {
            var dialog = new CompareDialog(
                "Bring this piece into the map's tileset",
                PieceFrame(from, source, piece), r.Render(),
                $"{source.Title ?? source.Name}", "In this map",
                [
                    $"{r.NewTiles} new tiles, {r.ReusedTiles} the tileset has already. The tileset goes to {r.Tiles.Length / 32} of {TilesetImport.MaxTiles}.",
                    r.ClosestTiles > 0 ? $"{r.ClosestTiles} tiles take this map's closest colours (their own are not in its banks)." : "",
                    r.BanksFilled.Count > 0 ? $"Colours too far from the map's: into the free banks {string.Join(", ", r.BanksFilled)}." : "",
                ]);
            if (await dialog.ShowDialog<bool>(this) != true)
            {
                _stamp = _stamp with { Layers = new uint[]?[3], FromSet = null, FromArea = null, What = "nothing (cancelled)" };
                RenderBrushPreview();
                return;
            }
        }

        _project.DirtyLayers.UnionWith(mod.AddPicture(_area, r.Tiles, r.Palette));
        _project.DirtyAreas.Add(_area.Id);
        _stamp = piece with { Layers = r.Layers, FromSet = null, FromArea = null };
        RenderBrushPreview();
        Status($"Brought: {r.NewTiles} new tiles ({r.Tiles.Length / 32} of {TilesetImport.MaxTiles})" +
               (r.ClosestTiles > 0 ? $", {r.ClosestTiles} in this map's closest colours" : "") +
               (r.BanksFilled.Count > 0 ? $", banks {string.Join(", ", r.BanksFilled)} filled" : "") + ". Paint it.");
        var keep = _sheet;
        RenderTileset();                                        // the budget line
        _sheet = keep;
    }

    /// <summary>A piece into a free tileset: its tiles in their own colours, the ones the tileset has reused; nothing to decide.</summary>
    private void BringIntoFree(AreaSet from, Area source, Stamp piece)
    {
        var (layers, added) = source.IsFree
            ? FreeTiles.FromFree(from, source, piece.Layers, _project!.Areas, _area!.FreeTileset!)
            : FreeTiles.FromGba(from, source, piece.Layers, _project!.Areas, _area!.FreeTileset!);
        _project.DirtyLayers.Add(_area.FreeTileset!);
        _project.DirtyAreas.Add(_area.Id);
        _stamp = piece with { Layers = layers, FromSet = null, FromArea = null };
        RenderBrushPreview();
        Status($"Brought: {added} new tiles ({FreeTiles.Count(_project.Areas.GfxData[_area.FreeTileset!])} in the tileset). Paint it.");
        var keep = _sheet;
        RenderTileset();
        _sheet = keep;
    }

    /// <summary>A brush still in its source's cells, drawn with the source's tileset (the "before" of the comparison).</summary>
    private static MapRenderer.Frame PieceFrame(AreaSet from, Area source, Stamp piece)
    {
        var (w, h) = (piece.Width * 8, piece.Height * 8);
        var frame = new MapRenderer.Frame(w, h, new byte[w * h * 4]);
        for (var i = 0; i < w * h; i++)
        {
            (frame.Bgra[i * 4], frame.Bgra[i * 4 + 1], frame.Bgra[i * 4 + 2], frame.Bgra[i * 4 + 3]) = (0x42, 0x3D, 0x3A, 255);
        }

        var paint = MapRenderer.Painter(from, source);
        for (var l = 2; l >= 0; l--)
        {
            for (var i = 0; piece.Layers[l] is { } cells && i < cells.Length; i++)
            {
                paint(cells[i], frame.Bgra, w, i % piece.Width * 8, i / piece.Width * 8, false);
            }
        }

        return frame;
    }

    private void OnRemoveUnusedTiles(object? sender, RoutedEventArgs e)
    {
        if (_area is { IsFree: true })
        {
            Status("A free-colours tileset has no limit; its unused tiles stay (nothing to make room for).");
            return;
        }

        if (_project?.Mod is not { } mod || _area?.Tiles is null)
        {
            Status("Removing unused tiles is for mods of Meda2 ReCore.");
            return;
        }

        var owned = mod.TakeGraphics(_area);
        var stamps = _project.Stamps.Stamps.ToList();
        var brush = _stamp.FromSet is null ? _stamp.Layers : null;
        var r = TilesetCleanup.RemoveUnused(_project.Areas, _area.Tiles, stamps, brush);
        if (r is null)
        {
            Status("Every tile of this tileset is used: nothing to take out.");
            return;
        }

        _project.DirtyLayers.UnionWith(owned);
        _project.DirtyLayers.Add(_area.Tiles);
        _project.DirtyLayers.UnionWith(r.Layers);
        _project.DirtyAreas.Add(_area.Id);
        var key = StampBook.TilesetKey(_area.Tiles);
        _project.Stamps.Replace(stamps.Where(s => s.Tileset == key).ToList(), r.Stamps);
        if (brush is not null)
        {
            _stamp = _stamp with { Layers = brush.Select(l => l?.Select(r.Renumber).ToArray()).ToArray() };
        }

        // the undo steps hold the layers with the old numbers
        _history.Clear();
        _future.Clear();
        _sheet = null;
        _sheetSel = null;
        FillStamps();
        RenderTileset();
        RenderBrushPreview();
        RenderMap();
        Status($"Took out {r.Removed} unused tiles: the tileset has {r.Tiles} of {TilesetImport.MaxTiles}. The maps look the same (the steps before can't be undone); Save (Ctrl+S) writes it.");
    }

    /// <summary>The open map in a free tileset of its own (FreeTiles.Convert): it looks the same, its cells are new.</summary>
    private void OnFreeColours(object? sender, RoutedEventArgs e)
    {
        if (_project?.Mod is null || _area is null)
        {
            Status("Free colours are for mods of Meda2 ReCore.");
            return;
        }

        if (_area.IsFree)
        {
            Status("This map is in free colours already.");
            return;
        }

        if (_area.Tiles is null || _area.Palette is null)
        {
            Status("This map has no tileset to turn into free colours.");
            return;
        }

        var p = Medabots.Data.Mods.NativeMod.GfxPrefix;
        var name = $"{p}free_{_area.Id:D3}";
        IReadOnlyList<string> changed;
        try
        {
            changed = FreeTiles.Convert(_project.Areas, _area, name, [.. Enumerable.Range(0, 3).Select(k => $"{name}_{k}")]);
        }
        catch (Exception ex) when (ex is InvalidOperationException or InvalidDataException)
        {
            Status($"Free colours: {ex.Message}");
            return;
        }

        _project.DirtyLayers.UnionWith(changed);
        _project.DirtyAreas.Add(_area.Id);

        // the undo steps and the brush hold cells of the old tileset
        _history.Clear();
        _future.Clear();
        _stamp = new Stamp(1, 1, new uint[]?[3], false, "nothing");
        _sheet = null;
        _sheetSel = null;
        FillStamps();
        RenderTileset();
        RenderBrushPreview();
        RenderMap();
        Status($"Free colours: {FreeTiles.Count(_project.Areas.GfxData[name])} tiles in their own colours, no banks, no limit. " +
               "It looks the same; the steps before can't be undone. Save (Ctrl+S) writes it.");
    }
}
