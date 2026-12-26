namespace Medabots.Data.Maps;

/// <summary>
/// The brush palette of some layers, RPG Maker style, built from the maps themselves (the game's tilesets are a heap of
/// 8 px tiles in VRAM order, each tile with its own palette bank: picked raw, a TV comes out in pieces and in the wrong
/// colours). Each map comes whole, as it is drawn (front and middle together for furniture, a TV is split between
/// them; or the ground alone): the art is laid in 8 px cells and a third of the pieces sit half a 16 px block off the
/// grid (a wall starting on the 13th cell row), so cutting the maps in 16 px blocks and dropping the repeated ones broke
/// them. The sheet keeps each cell where its map has it, from an even corner, so a cell's parity in the sheet is its
/// parity in the map: a piece picked half a block off is painted half a block off. The map shown comes first, then the
/// other maps drawn with the same tileset that add a 16 px block not seen yet, one band each. Pictures imported into
/// the tileset (<see cref="TilesetImport"/>, kept as stamps) come right after the map shown: they are in no map yet.
/// </summary>
public sealed class BlockSheet
{
    /// <summary>Width and height in cells of 8 px (even).</summary>
    public int Width { get; }

    public int Height { get; }

    /// <summary>The layers of the sheet (0 front, 1 middle, 2 ground).</summary>
    public int[] Layers { get; }

    /// <summary>The cells of each layer of <see cref="Layers"/>, row by row.</summary>
    public uint[][] Grid { get; }

    /// <summary>The cells that come from a map (the rest is the gap between maps).</summary>
    public bool[] Used { get; }

    /// <summary>Where each band starts (row of cells, even) and the map it comes from (−1 − n: the n-th imported picture).</summary>
    public IReadOnlyList<(int Row, int Area)> Bands { get; }

    private BlockSheet(int width, int height, int[] layers, uint[][] grid, bool[] used, List<(int, int)> bands)
    {
        (Width, Height, Layers, Grid, Used, Bands) = (width, height, layers, grid, used, bands);
    }

    /// <summary>The cell at (x, y) of the sheet's layer <paramref name="index"/> (an index into <see cref="Layers"/>).</summary>
    public uint At(int index, int x, int y) =>
        x >= 0 && y >= 0 && x < Width && y < Height ? Grid[index][y * Width + x] : 0u;

    /// <summary>The sheet of <paramref name="layers"/> (0 front, 1 middle, 2 ground) for maps drawn with <paramref name="current"/>'s tileset.</summary>
    public static BlockSheet Build(AreaSet set, Area current, int[] layers, IReadOnlyList<SavedStamp>? imports = null, int maxWidth = 80)
    {
        maxWidth = Math.Max(2, maxWidth & ~1);
        var seen = new HashSet<string>();
        var rows = new List<(uint[][] Cells, bool[] Used)>();
        var bands = new List<(int, int)>();
        var sources = new[] { current }.Concat(set.Areas.Where(a => a != current && a.Tiles is not null && a.Tiles == current.Tiles));
        var first = true;
        foreach (var area in sources)
        {
            if (!first || area != current)
            {
                AddImports();
            }

            first = false;
            var blobs = layers.Select(l => area.Tilemaps[l] is { } n && set.GfxData.TryGetValue(n, out var b) ? b : null).ToArray();
            if (blobs.All(b => b is null))
            {
                continue;
            }

            var (w, h) = (area.Width, area.Height);
            var cells = blobs.Select(b => new uint[w * h]).ToArray();
            int x0 = w, y0 = h, x1 = -1, y1 = -1;
            for (var y = 0; y < h; y++)
            {
                for (var x = 0; x < w; x++)
                {
                    for (var l = 0; l < blobs.Length; l++)
                    {
                        if (blobs[l] is { } blob && (cells[l][y * w + x] = MapRenderer.GetMapCell(area, blob, x, y)) is var v && CellBits.Used(v, area.IsFree))
                        {
                            (x0, y0, x1, y1) = (Math.Min(x0, x), Math.Min(y0, y), Math.Max(x1, x), Math.Max(y1, y));
                        }
                    }
                }
            }

            if (x1 < 0)
            {
                continue;
            }

            // from an even corner to an odd one: the cells keep their parity
            (x0, y0, x1, y1) = (x0 & ~1, y0 & ~1, x1 | 1, y1 | 1);
            uint Cell(int l, int x, int y) => x < w && y < h ? cells[l][y * w + x] : 0u;

            // a map that adds nothing (every 16 px block of it already in the sheet) stays out
            var added = false;
            for (var by = y0; by <= y1; by += 2)
            {
                for (var bx = x0; bx <= x1; bx += 2)
                {
                    var key = string.Join(',', Enumerable.Range(0, blobs.Length).SelectMany(l =>
                        new[] { Cell(l, bx, by), Cell(l, bx + 1, by), Cell(l, bx, by + 1), Cell(l, bx + 1, by + 1) }));
                    added |= seen.Add(key);
                }
            }

            if (!added)
            {
                continue;
            }

            if (rows.Count > 0)
            {
                rows.Add((blobs.Select(_ => Array.Empty<uint>()).ToArray(), []));   // a gap between maps,
                rows.Add((blobs.Select(_ => Array.Empty<uint>()).ToArray(), []));   // two cells: rows stay even
            }

            bands.Add((rows.Count, area.Id));

            // a map wider than the sheet wraps: its right part goes in rows of its own below
            for (var start = x0; start <= x1; start += maxWidth)
            {
                var end = Math.Min(x1, start + maxWidth - 1);
                for (var y = y0; y <= y1; y++)
                {
                    var row = Enumerable.Range(0, blobs.Length)
                        .Select(l => Enumerable.Range(start, end - start + 1).Select(x => Cell(l, x, y)).ToArray()).ToArray();
                    rows.Add((row, Enumerable.Repeat(true, end - start + 1).ToArray()));
                }
            }
        }

        AddImports();
        var width = Math.Max(2, rows.Count == 0 ? 2 : rows.Max(r => r.Used.Length));
        var grid = layers.Select(_ => new uint[width * rows.Count]).ToArray();
        var used = new bool[width * rows.Count];
        for (var y = 0; y < rows.Count; y++)
        {
            for (var l = 0; l < layers.Length; l++)
            {
                rows[y].Cells[l].CopyTo(grid[l], y * width);
            }

            rows[y].Used.CopyTo(used, y * width);
        }

        return new BlockSheet(width, rows.Count, layers, grid, used, bands);

        // the imported pictures, once: painted into the sheet's last layer (the middle for furniture, or the ground)
        void AddImports()
        {
            if (imports is null)
            {
                return;
            }

            for (var n = 0; n < imports.Count; n++)
            {
                var s = imports[n];
                var cells = s.Layers.FirstOrDefault(l => l is not null);
                if (cells is null)
                {
                    continue;
                }

                if (rows.Count > 0)
                {
                    rows.Add((layers.Select(_ => Array.Empty<uint>()).ToArray(), []));
                    rows.Add((layers.Select(_ => Array.Empty<uint>()).ToArray(), []));
                }

                bands.Add((rows.Count, -1 - n));
                var (w, h) = ((s.Width + 1) & ~1, (s.Height + 1) & ~1);
                for (var y = 0; y < h; y++)
                {
                    var row = layers.Select((_, l) => Enumerable.Range(0, w)
                        .Select(x => l == layers.Length - 1 && x < s.Width && y < s.Height ? cells[y * s.Width + x] : 0u).ToArray()).ToArray();
                    rows.Add((row, Enumerable.Repeat(true, w).ToArray()));
                }
            }

            imports = null;
        }
    }

    /// <summary>
    /// The cells (8 px) in the rectangle for each of the 3 layers (null: a layer the sheet does not have), row by row
    /// ((x1 − x0 + 1) × (y1 − y0 + 1)).
    /// </summary>
    public uint[]?[] Cells(int x0, int y0, int x1, int y1)
    {
        var w = x1 - x0 + 1;
        var result = new uint[]?[3];
        for (var l = 0; l < Layers.Length; l++)
        {
            var cells = result[Layers[l]] = new uint[w * (y1 - y0 + 1)];
            for (var y = y0; y <= y1; y++)
            {
                for (var x = x0; x <= x1; x++)
                {
                    cells[(y - y0) * w + x - x0] = At(l, x, y);
                }
            }
        }

        return result;
    }
}
