using Avalonia.Interactivity;
using Avalonia.Platform.Storage;
using Medabots.Data.Formats;
using Medabots.Data.Maps;
using Medabots.Data.Mods;

namespace Medabots.Studio;

/// <summary>Import PNG (Tiles tab): a picture joins the open map's tileset, shows in the palette and in Stamps.</summary>
public partial class MainWindow
{
    private async void OnImportPng(object? sender, RoutedEventArgs e)
    {
        if (_project is null || _area is null)
        {
            return;
        }

        if (!_project.IsMod || _project.Mod is not { } mod)
        {
            Status("Importing a picture is for mods of Meda2 ReCore for now (File > New mod / Open mod).");
            return;
        }

        if (!_area.IsFree && (_area.Tiles is null || _area.Palette is null))
        {
            Status("This map has no tileset of its own to add to.");
            return;
        }

        var files = await StorageProvider.OpenFilePickerAsync(new FilePickerOpenOptions
        {
            Title = "A picture to add to this map's tileset (PNG)",
            FileTypeFilter = [new FilePickerFileType("PNG") { Patterns = ["*.png"] }],
        });
        if (files.Count == 0 || files[0].TryGetLocalPath() is not { } file)
        {
            return;
        }

        if (_area.IsFree)
        {
            ImportIntoFree(mod, file);
            return;
        }

        RgbaImage picture;
        TilesetImportResult result;
        try
        {
            picture = RgbaPng.Read(File.ReadAllBytes(file));
            result = TilesetImport.ForArea(_project.Areas, _area, picture);
        }
        catch (Exception ex) when (ex is InvalidDataException or InvalidOperationException or IOException)
        {
            Status($"Import PNG: {ex.Message}");
            return;
        }

        var tilesBefore = _project.Areas.GfxData[_area.Tiles].Length / 32;
        var dialog = new ImportPngDialog(file, picture, result, tilesBefore);
        if (await dialog.ShowDialog<bool>(this) != true)
        {
            return;
        }

        // the tileset and the palette become the mod's (an area of the game joins the mod), then take the picture
        _project.DirtyLayers.UnionWith(mod.AddPicture(_area, result));
        _project.DirtyAreas.Add(_area.Id);

        var piece = new SavedStamp(dialog.PieceName, StampBook.TilesetKey(_area.Tiles!), result.Width, result.Height,
            [null, result.Cells, null], Imported: true);
        _project.Stamps.Add(piece);

        // the brush is the picture, transparent parts leave the map as it is
        _selectedObject = null;
        _stamp = new Stamp(result.Width, result.Height, [null, (uint[])result.Cells.Clone(), null], true, $"picture {piece.Name}");
        if (_mode != Mode.Layers)
        {
            SetMode(Mode.Layers);
        }

        SetTool(Tool.Pencil);
        _sheet = null;
        _sheetSel = null;
        FillStamps();
        RenderTileset();
        RenderMap();
        Status($"Imported \"{piece.Name}\": {result.NewTiles} new tiles, banks {(result.BanksFilled.Count == 0 ? "of the game" : string.Join(", ", result.BanksFilled))}. " +
               "It is the brush now (layer 2), and in the palette after this map. Save (Ctrl+S) writes it.");
    }

    /// <summary>
    /// A picture into a free tileset: cut into 8x8 tiles in their own colours, the ones the tileset has already (mirrored
    /// too) reused; no banks, no colour reduction, no 896 limit. It becomes the brush and a stamp.
    /// </summary>
    private void ImportIntoFree(NativeMod mod, string file)
    {
        FreeTiles.Piece piece;
        try
        {
            piece = FreeTiles.AddPicture(_project!.Areas, _area!.FreeTileset!, RgbaPng.Read(File.ReadAllBytes(file)));
        }
        catch (Exception ex) when (ex is InvalidDataException or IOException)
        {
            Status($"Import PNG: {ex.Message}");
            return;
        }

        _project.DirtyLayers.Add(_area.FreeTileset!);
        _project.DirtyAreas.Add(_area.Id);
        var name = Path.GetFileNameWithoutExtension(file);
        _project.Stamps!.Add(new SavedStamp(name, StampBook.TilesetKey(_area.FreeTileset!), piece.Width, piece.Height,
            [null, piece.Cells, null], Imported: true));
        _selectedObject = null;
        _stamp = new Stamp(piece.Width, piece.Height, [null, (uint[])piece.Cells.Clone(), null], true, $"picture {name}");
        if (_mode != Mode.Layers)
        {
            SetMode(Mode.Layers);
        }

        SetTool(Tool.Pencil);
        _sheet = null;
        _sheetSel = null;
        FillStamps();
        RenderTileset();
        RenderMap();
        Status($"Imported \"{name}\": {piece.NewTiles} new tiles, {piece.ReusedTiles} the tileset had (the tileset has " +
               $"{FreeTiles.Count(_project.Areas.GfxData[_area.FreeTileset!])}). Its own colours, no banks. It is the brush now (layer 2); Save (Ctrl+S) writes it.");
    }

    /// <summary>New map with its own tileset: the picture it is made of, seen and named in the import window.</summary>
    private async Task<(TilesetImportResult Result, string Name)?> PictureForNewTileset()
    {
        var files = await StorageProvider.OpenFilePickerAsync(new FilePickerOpenOptions
        {
            Title = "The picture of the new map's tileset (PNG)",
            FileTypeFilter = [new FilePickerFileType("PNG") { Patterns = ["*.png"] }],
        });
        if (files.Count == 0 || files[0].TryGetLocalPath() is not { } file)
        {
            return null;
        }

        try
        {
            var picture = RgbaPng.Read(File.ReadAllBytes(file));
            var result = TilesetImport.NewTileset(picture);
            var dialog = new ImportPngDialog(file, picture, result, 1) { Title = "The new map's own tileset" };
            return await dialog.ShowDialog<bool>(this) ? (result, dialog.PieceName) : null;
        }
        catch (Exception ex) when (ex is InvalidDataException or InvalidOperationException or IOException)
        {
            Status($"New map: {ex.Message}");
            return null;
        }
    }

    /// <summary>The imported pictures of the open map's tileset (the palette shows them after the map).</summary>
    private List<SavedStamp> ImportedPictures() =>
        _project?.Stamps is { } book && _area?.Tiles is { } t ? book.For(t).Where(s => s.Imported).ToList() : [];
}
