using Medabots.Data.Formats;
using Medabots.Data.Gba;

namespace Medabots.Data.Maps;

/// <summary>What a picture added to a tileset gives (nothing is written until the caller keeps it).</summary>
/// <param name="Tiles">The tileset with the new tiles at its end.</param>
/// <param name="Palette">The palette with the new colours in the free banks (longer when bank 13 is used).</param>
/// <param name="Width">The picture in cells of 8 px.</param>
/// <param name="Cells">The picture as map cells (tile, flips, bank), row by row; 0 where it is transparent.</param>
/// <param name="BanksFilled">The free banks that got colours.</param>
/// <param name="ColoursBefore">Colours of the picture (in the GBA's 15 bits).</param>
/// <param name="ColoursAfter">Colours after the reduction (the same when it fitted).</param>
/// <param name="ClosestTiles">Tiles drawn with the closest colours of a bank the maps use (their colours were not exactly there).</param>
public sealed record TilesetImportResult(
    byte[] Tiles, byte[] Palette, int Width, int Height, uint[] Cells,
    int NewTiles, int ReusedTiles, IReadOnlyList<int> BanksFilled, IReadOnlyList<int> BanksShared,
    int ColoursBefore, int ColoursAfter, int ClosestTiles = 0)
{
    public bool Reduced => ColoursAfter < ColoursBefore;

    /// <summary>The highest bank the picture uses (13 needs the area's "palette_banks" at 14).</summary>
    public int TopBank => Cells.Where(c => (c & 0x3FF) != 0).Select(c => (int)(c >> 12)).DefaultIfEmpty(0).Max();

    /// <summary>The picture as the game will draw it (BGRA, over the Studio's dark grey where nothing is drawn).</summary>
    public MapRenderer.Frame Render()
    {
        var (w, h) = (Width * 8, Height * 8);
        var frame = new MapRenderer.Frame(w, h, new byte[w * h * 4]);
        for (var i = 0; i < w * h; i++)
        {
            (frame.Bgra[i * 4], frame.Bgra[i * 4 + 1], frame.Bgra[i * 4 + 2], frame.Bgra[i * 4 + 3]) = (0x42, 0x3D, 0x3A, 255);
        }

        var palette = MapRenderer.Banks(Palette);
        for (var i = 0; i < Cells.Length; i++)
        {
            MapRenderer.DrawCell(Tiles, palette, Cells[i], frame.Bgra, w, i % Width * 8, i / Width * 8, false);
        }

        return frame;
    }
}

/// <summary>A piece of another map brought into a tileset (<see cref="TilesetImport.BringPiece"/>).</summary>
public sealed record PieceImport(
    byte[] Tiles, byte[] Palette, uint[]?[] Layers, int Width, int NewTiles, int ReusedTiles, int ClosestTiles,
    IReadOnlyList<int> BanksFilled, IReadOnlyList<int> BanksShared, int ColoursBefore, int ColoursAfter)
{
    public int Height => Layers.FirstOrDefault(l => l is not null) is { } c ? c.Length / Width : 0;

    /// <summary>The piece as the game will draw it (its layers back to front, over the Studio's dark grey).</summary>
    public MapRenderer.Frame Render()
    {
        var (w, h) = (Width * 8, Height * 8);
        var frame = new MapRenderer.Frame(w, h, new byte[w * h * 4]);
        for (var i = 0; i < w * h; i++)
        {
            (frame.Bgra[i * 4], frame.Bgra[i * 4 + 1], frame.Bgra[i * 4 + 2], frame.Bgra[i * 4 + 3]) = (0x42, 0x3D, 0x3A, 255);
        }

        var palette = MapRenderer.Banks(Palette);
        for (var l = Layers.Length - 1; l >= 0; l--)
        {
            for (var i = 0; Layers[l] is { } cells && i < cells.Length; i++)
            {
                MapRenderer.DrawCell(Tiles, palette, cells[i], frame.Bgra, w, i % Width * 8, i / Width * 8, false);
            }
        }

        return frame;
    }
}

/// <summary>
/// A picture (PNG, any colours) added to a map's tileset, for a mod of Meda2 ReCore. The game draws a map with 8 px
/// tiles of 15 colours each (+ transparent), each tile in one of the palette's banks; the area's tiles go from VRAM
/// 0x06009000 to the end of the BG memory, <see cref="MaxTiles"/> tiles. The picture is cut in tiles; a tile the
/// tileset has already (flipped or not) is reused; a tile whose colours are all in a bank the maps use already takes
/// that bank (art drawn with the game's colours keeps them); the rest goes into the banks no map of the palette uses.
/// When that does not fit, the two nearest colours are merged (weighted by how many pixels have them) until it does.
/// </summary>
public static class TilesetImport
{
    /// <summary>Tiles a map's tileset can have: (0x10000 − 0x9000) / 32.</summary>
    public const int MaxTiles = 896;

    /// <summary>Banks a mod's area can load: 13 as the game, 14 with "palette_banks" (14 and 15 are the game's windows').</summary>
    public const int ModBanks = 14;

    /// <summary>
    /// A tileset of its own made of <paramref name="image"/> (a map drawn only with the mod's art): tile 0 empty, as the
    /// game's; every bank free (0..13; the game's 13 banks, the 14th with "palette_banks").
    /// </summary>
    public static TilesetImportResult NewTileset(RgbaImage image) =>
        Import(image, new byte[32], new byte[13 * 32], Enumerable.Range(0, ModBanks).ToList(), []);

    /// <summary>Map cells (<paramref name="width"/> wide) drawn with a tileset and palette, transparent where nothing is drawn.</summary>
    public static RgbaImage RenderCells(byte[] tiles, byte[] palette, uint[] cells, int width)
    {
        var height = cells.Length / width;
        var colours = MapRenderer.Banks(palette);
        var px = new uint[width * 8 * height * 8];
        for (var i = 0; i < cells.Length; i++)
        {
            var c = new MapCell(cells[i]);
            if (c.Tile == 0 || (c.Tile + 1) * 32 > tiles.Length)
            {
                continue;
            }

            for (var p = 0; p < 64; p++)
            {
                var (lx, ly) = (p % 8, p / 8);
                var (sx, sy) = (c.HFlip ? 7 - lx : lx, c.VFlip ? 7 - ly : ly);
                var b = tiles[c.Tile * 32 + sy * 4 + sx / 2];
                var index = (sx & 1) == 0 ? b & 0xF : b >> 4;
                if (index != 0)
                {
                    var col = colours[Math.Min(colours.Length - 1, c.Bank * 16 + index)];
                    px[(i / width * 8 + ly) * width * 8 + i % width * 8 + lx] = 0xFF000000u | (uint)col.R << 16 | (uint)col.G << 8 | col.B;
                }
            }
        }

        return new RgbaImage(width * 8, height * 8, px);
    }

    /// <summary>
    /// A piece of another map (its cells per layer, null = a layer it does not paint, <paramref name="width"/> wide)
    /// brought into the tileset of <paramref name="area"/>: each layer drawn with the source's tiles and colours, then
    /// imported (<see cref="ForArea"/>, the closest colours of this map first: option A of mixing). The result's
    /// <see cref="PieceImport.Layers"/> are the same cells in this tileset; tiles and palette are those to keep.
    /// </summary>
    public static PieceImport BringPiece(AreaSet from, Area source, uint[]?[] layers, int width, AreaSet set, Area area)
    {
        if (source.Tiles is null || source.Palette is null || area.Tiles is null || area.Palette is null)
        {
            throw new InvalidOperationException("Both maps need a tileset of their own.");
        }

        var (tiles, palette) = (set.GfxData[area.Tiles], set.GfxData[area.Palette]);
        if (SameArt(from.GfxData[source.Tiles], from.GfxData[source.Palette], tiles, palette, layers))
        {
            // the map's tileset holds the source's as it is (a new map with its tileset, pieces of it since): the cells
            // mean the same tiles and colours here
            var same = layers.Select(l => (uint[]?)l?.Clone()).ToArray();
            var count = same.Where(l => l is not null).SelectMany(l => l!).Count();
            return new PieceImport(tiles, palette, same, width, 0, count, 0, [], [], 0, 0);
        }

        var used = UsedBanks(set, area.Palette);
        var outLayers = new uint[]?[layers.Length];
        int added = 0, reused = 0, closest = 0, before = 0, after = 0;
        var filled = new SortedSet<int>();
        var shared = new SortedSet<int>();
        for (var l = 0; l < layers.Length; l++)
        {
            if (layers[l] is not { } cells)
            {
                continue;
            }

            var picture = RenderCells(from.GfxData[source.Tiles], from.GfxData[source.Palette], cells, width);
            var taken = used.Concat(filled).ToHashSet();
            var free = Enumerable.Range(0, ModBanks).Where(b => !taken.Contains(b)).ToList();
            var banks = palette.Length / 32;
            var lend = taken.Where(b => b < Math.Min(ModBanks, banks)).OrderBy(b => b).ToList();
            var r = Import(picture, tiles, palette, free, lend, Close);
            (tiles, palette, outLayers[l]) = (r.Tiles, r.Palette, r.Cells);
            added += r.NewTiles;
            reused += r.ReusedTiles;
            closest += r.ClosestTiles;
            before += r.ColoursBefore;
            after += r.ColoursAfter;
            filled.UnionWith(r.BanksFilled);
            shared.UnionWith(r.BanksShared);
        }

        return new PieceImport(tiles, palette, outLayers, width, added, reused, closest, filled.ToList(), shared.ToList(), before, after);
    }

    /// <summary>
    /// The tiles the cells use are the same bytes at the same numbers in both tilesets, and the banks they use the same
    /// colours: the cells can be copied as they are.
    /// </summary>
    private static bool SameArt(byte[] srcTiles, byte[] srcPalette, byte[] tiles, byte[] palette, uint[]?[] layers)
    {
        foreach (var c in layers.Where(l => l is not null).SelectMany(l => l!))
        {
            var (t, bank) = ((int)(c & 0x3FF), (int)(c >> 12));
            if ((t + 1) * 32 > srcTiles.Length || (t + 1) * 32 > tiles.Length ||
                !srcTiles.AsSpan(t * 32, 32).SequenceEqual(tiles.AsSpan(t * 32, 32)) ||
                (bank + 1) * 32 > srcPalette.Length || (bank + 1) * 32 > palette.Length ||
                !srcPalette.AsSpan(bank * 32, 32).SequenceEqual(palette.AsSpan(bank * 32, 32)))
            {
                return false;
            }
        }

        return true;
    }

    /// <summary>
    /// <paramref name="image"/> added to the tileset of <paramref name="area"/> (a mod's): the free banks are those no
    /// map of its palette uses (13 at most, the game's windows have 14 and 15); the used ones lend their colours.
    /// </summary>
    public static TilesetImportResult ForArea(AreaSet set, Area area, RgbaImage image)
    {
        if (area.Tiles is null || area.Palette is null)
        {
            throw new InvalidOperationException("This map has no tileset of its own to add to.");
        }

        var used = UsedBanks(set, area.Palette);
        var free = Enumerable.Range(0, ModBanks).Where(b => !used.Contains(b)).ToList();
        var paletteBanks = set.GfxData[area.Palette].Length / 32;
        var shared = used.Where(b => b < Math.Min(13, paletteBanks)).OrderBy(b => b).ToList();
        return Import(image, set.GfxData[area.Tiles], set.GfxData[area.Palette], free, shared);
    }

    /// <summary>The banks (of 0..<paramref name="banks"/>−1) that no layer of the maps drawn with <paramref name="palette"/> uses.</summary>
    public static List<int> FreeBanks(AreaSet set, string palette, int banks = ModBanks)
    {
        var used = UsedBanks(set, palette);
        return Enumerable.Range(0, banks).Where(b => !used.Contains(b)).ToList();
    }

    public static HashSet<int> UsedBanks(AreaSet set, string palette)
    {
        var used = new HashSet<int>();
        // the game's palette and the mod's copy of it are the same colours for the maps on either
        var key = StampBook.TilesetKey(palette);
        foreach (var area in set.Areas.Where(a => a.Palette is { } p && StampBook.TilesetKey(p) == key))
        {
            foreach (var name in area.Tilemaps)
            {
                if (name is null || !set.GfxData.TryGetValue(name, out var blob) || blob.Length < MapLayer.HeaderBytes)
                {
                    continue;
                }

                for (var o = MapLayer.HeaderBytes; o + 1 < blob.Length; o += 2)
                {
                    var cell = blob[o] | blob[o + 1] << 8;
                    if ((cell & 0x3FF) != 0)
                    {
                        used.Add(cell >> 12);
                    }
                }
            }
        }

        return used;
    }

    /// <summary>
    /// Adds <paramref name="image"/> to <paramref name="tiles"/>. <paramref name="free"/>: banks it may fill;
    /// <paramref name="shared"/>: banks whose colours it may use as they are.
    /// </summary>
    /// <exception cref="InvalidOperationException">No free bank, or more tiles than the game has room for: the message says what to do.</exception>
    /// <param name="closest">
    /// When set, a tile whose colours are not all in a shared bank takes the shared bank of the closest colours, if
    /// no colour is farther than this (<see cref="Distance"/>; <see cref="Close"/> is a good value): pieces brought from
    /// another map then match this map's colours and spend no free bank. Off, the tile goes to the free banks.
    /// </param>
    public static TilesetImportResult Import(RgbaImage image, byte[] tiles, byte[] palette, IReadOnlyList<int> free, IReadOnlyList<int> shared, double? closest = null)
    {
        var (w, h) = ((image.Width + 7) / 8, (image.Height + 7) / 8);
        var oldPalette = MapRenderer.Banks(palette);

        // the picture in the GBA's colours: -1 transparent
        var px = new int[w * 8 * h * 8];
        for (var y = 0; y < h * 8; y++)
        {
            for (var x = 0; x < w * 8; x++)
            {
                var p = x < image.Width && y < image.Height ? image.Pixels[y * image.Width + x] : 0;
                px[y * w * 8 + x] = p >> 24 < 128 ? -1 : GbaColor.FromRgb((int)(p >> 16 & 0xFF), (int)(p >> 8 & 0xFF), (int)(p & 0xFF)).Raw;
            }
        }

        var weight = new Dictionary<int, int>();
        foreach (var c in px.Where(c => c >= 0))
        {
            weight[c] = weight.GetValueOrDefault(c) + 1;
        }

        var before = weight.Count;
        var rep = weight.Keys.ToDictionary(c => c, c => c);   // colour → the colour it became
        var tileColours = new List<int>[w * h];
        for (var t = 0; t < tileColours.Length; t++)
        {
            var (tx, ty) = (t % w * 8, t / w * 8);
            tileColours[t] = Enumerable.Range(0, 64).Select(i => px[(ty + i / 8) * w * 8 + tx + i % 8]).Where(c => c >= 0).Distinct().ToList();
        }

        var bankColours = shared.ToDictionary(b => b, b => Enumerable.Range(1, 15).Select(i => (int)(oldPalette[b * 16 + i].Raw & 0x7FFF)).ToList());

        // the closest colours of a shared bank (option A of mixing maps): those tiles leave the packing
        var near = new Dictionary<int, (int Bank, Dictionary<int, int> To)>();
        void Nearest(double limit)
        {
            for (var t = 0; t < tileColours.Length; t++)
            {
                var cs = tileColours[t];
                if (cs.Count == 0 || bankColours.Values.Any(b => cs.All(b.Contains)))
                {
                    continue;                                   // nothing, or exact in a bank: the packing does it
                }

                var best = (Bank: -1, Error: double.MaxValue, To: (Dictionary<int, int>?)null);
                foreach (var (bank, list) in bankColours)
                {
                    var to = cs.ToDictionary(c => c, c => list.MinBy(b => Distance(c, b)));
                    var error = cs.Max(c => Distance(c, to[c]));
                    if (error < best.Error)
                    {
                        best = (bank, error, to);
                    }
                }

                if (best.To is not null && best.Error <= limit)
                {
                    near[t] = (best.Bank, best.To);
                }
            }
        }

        if (closest is { } limit0)
        {
            Nearest(limit0);
        }

        var packed = Enumerable.Range(0, tileColours.Length).Select(t => near.ContainsKey(t) ? [] : tileColours[t]).ToArray();
        var live = new HashSet<int>(packed.SelectMany(c => c));
        Plan? plan;
        while ((plan = Pack(packed, rep, bankColours, free)) is null)
        {
            if (closest is not null && bankColours.Count > 0 && (free.Count == 0 || live.Count <= 1))
            {
                // no room for colours of its own: the map's closest ones, however far (option A)
                Nearest(double.MaxValue);
                packed = Enumerable.Range(0, tileColours.Length).Select(t => near.ContainsKey(t) ? [] : tileColours[t]).ToArray();
                continue;
            }

            if (free.Count == 0)
            {
                throw new InvalidOperationException("No free colour bank: every bank of this map's palette is used by its maps.");
            }

            if (live.Count <= 1)
            {
                throw new InvalidOperationException("The picture does not fit the free banks.");
            }

            if (live.Count <= 256 || !Coarsen(live, weight, rep))
            {
                MergeNearest(live, weight, rep);
            }
        }

        // the palette: the new banks' colours
        var newPalette = new byte[Math.Max(palette.Length, (free.Where((_, i) => i < plan.NewBanks.Count).DefaultIfEmpty(-1).Max() + 1) * 32)];
        palette.CopyTo(newPalette, 0);
        var filled = new List<int>();
        for (var i = 0; i < plan.NewBanks.Count; i++)
        {
            var bank = free[i];
            filled.Add(bank);
            for (var k = 0; k < 16; k++)
            {
                var c = k >= 1 && k - 1 < plan.NewBanks[i].Count ? plan.NewBanks[i][k - 1] : 0;   // 0: transparent
                newPalette[(bank * 16 + k) * 2] = (byte)c;
                newPalette[(bank * 16 + k) * 2 + 1] = (byte)(c >> 8);
            }
        }

        // the tiles: reused when the tileset has them (flips too), else added
        var outTiles = new List<byte>(tiles);
        var known = new Dictionary<string, (int Tile, int Flips)>();
        void Know(byte[] data, int tile)
        {
            for (var f = 0; f < 4; f++)
            {
                known.TryAdd(Convert.ToHexString(Flip(data, f)), (tile, f));
            }
        }

        for (var t = 1; t * 32 + 32 <= tiles.Length; t++)
        {
            Know(tiles[(t * 32)..(t * 32 + 32)], t);
        }

        int added = 0, reused = 0;
        var cells = new uint[w * h];
        var usedShared = new SortedSet<int>();
        for (var t = 0; t < cells.Length; t++)
        {
            if (tileColours[t].Count == 0)
            {
                continue;
            }

            var (isNew, index) = near.TryGetValue(t, out var n) ? (false, n.Bank) : plan.Bank[t];
            var bank = isNew ? free[index] : index;
            var colours = isNew ? plan.NewBanks[index] : bankColours[index];
            Func<int, int> colourOf = n.To is { } to ? c => to[c] : c => rep[c];
            if (!isNew)
            {
                usedShared.Add(bank);
            }

            var data = new byte[32];
            var (tx, ty) = (t % w * 8, t / w * 8);
            for (var i = 0; i < 64; i++)
            {
                var c = px[(ty + i / 8) * w * 8 + tx + i % 8];
                var v = c < 0 ? 0 : colours.IndexOf(colourOf(c)) + 1;
                data[i / 2] |= (byte)((i & 1) == 0 ? v : v << 4);
            }

            var key = Convert.ToHexString(data);
            if (known.TryGetValue(key, out var hit))
            {
                reused++;
            }
            else
            {
                var tile = outTiles.Count / 32;
                if (tile >= MaxTiles)
                {
                    throw new InvalidOperationException(
                        $"Too many tiles: the tileset has {tiles.Length / 32}, the game has room for {MaxTiles}. Make the picture smaller, or repeat more of it (identical and mirrored 8 px tiles are stored once).");
                }

                outTiles.AddRange(data);
                Know(data, tile);
                hit = (tile, 0);
                added++;
            }

            cells[t] = (uint)(hit.Tile | (hit.Flips & 1) << 10 | (hit.Flips >> 1) << 11 | bank << 12);
        }

        var after = packed.SelectMany(c => c).Select(c => rep[c]).Concat(near.SelectMany(x => x.Value.To.Values)).Distinct().Count();
        return new TilesetImportResult(outTiles.ToArray(), newPalette, w, h, cells, added, reused, filled, usedShared.ToList(), before,
            Math.Min(before, after), near.Count);
    }

    /// <summary>Flips a tile's data: bit 0 horizontal, bit 1 vertical (as a map cell's bits 10 and 11).</summary>
    private static byte[] Flip(byte[] tile, int flips)
    {
        var o = new byte[32];
        for (var i = 0; i < 64; i++)
        {
            var (x, y) = (i % 8, i / 8);
            var v = (i & 1) == 0 ? tile[i / 2] & 0xF : tile[i / 2] >> 4;
            var (fx, fy) = ((flips & 1) != 0 ? 7 - x : x, (flips & 2) != 0 ? 7 - y : y);
            var j = fy * 8 + fx;
            o[j / 2] |= (byte)((j & 1) == 0 ? v : v << 4);
        }

        return o;
    }

    private sealed record Plan(List<List<int>> NewBanks, (bool IsNew, int Index)[] Bank);

    /// <summary>Each tile's bank: a shared bank holding all its colours, or a new one (greedy, biggest tiles first); null when it does not fit.</summary>
    private static Plan? Pack(List<int>[] tileColours, Dictionary<int, int> rep, Dictionary<int, List<int>> shared, IReadOnlyList<int> free)
    {
        var banks = new List<HashSet<int>>();
        var assign = new (bool, int)[tileColours.Length];
        var order = Enumerable.Range(0, tileColours.Length)
            .Select(t => (t, set: tileColours[t].Select(c => rep[c]).ToHashSet()))
            .Where(x => x.set.Count > 0)
            .OrderByDescending(x => x.set.Count).ToList();
        foreach (var (t, set) in order)
        {
            if (set.Count > 15)
            {
                return null;
            }

            var sharedBank = shared.FirstOrDefault(b => set.All(b.Value.Contains));
            if (sharedBank.Value is not null)
            {
                assign[t] = (false, sharedBank.Key);
                continue;
            }

            var best = -1;
            var bestGrowth = int.MaxValue;
            for (var b = 0; b < banks.Count; b++)
            {
                var growth = set.Count(c => !banks[b].Contains(c));
                if (banks[b].Count + growth <= 15 && growth < bestGrowth)
                {
                    (best, bestGrowth) = (b, growth);
                }
            }

            if (best < 0)
            {
                if (banks.Count >= free.Count)
                {
                    return null;
                }

                banks.Add([]);
                best = banks.Count - 1;
            }

            banks[best].UnionWith(set);
            assign[t] = (true, best);
        }

        // colours in a fixed order (by value) so the same picture gives the same palette
        return new Plan(banks.Select(b => b.OrderBy(c => c).ToList()).ToList(), assign);
    }

    /// <summary>Merges the two nearest colours still in the picture (cost: distance × the smaller count).</summary>
    private static void MergeNearest(HashSet<int> live, Dictionary<int, int> weight, Dictionary<int, int> rep)
    {
        var list = live.ToList();
        var (ba, bb, best) = (-1, -1, double.MaxValue);
        for (var i = 0; i < list.Count; i++)
        {
            for (var j = i + 1; j < list.Count; j++)
            {
                var (wa, wb) = (weight[list[i]], weight[list[j]]);
                var cost = Distance(list[i], list[j]) * wa * wb / (wa + wb);
                if (cost < best)
                {
                    (ba, bb, best) = (list[i], list[j], cost);
                }
            }
        }

        // the merged colour: the weighted mean, on the GBA's 5 bits per channel
        var (w1, w2) = (weight[ba], weight[bb]);
        int Mix(int shift) => (((ba >> shift) & 31) * w1 + ((bb >> shift) & 31) * w2 + (w1 + w2) / 2) / (w1 + w2);
        var merged = Mix(0) | Mix(5) << 5 | Mix(10) << 10;
        live.Remove(ba);
        live.Remove(bb);
        var total = w1 + w2;
        if (live.Contains(merged))
        {
            total += weight[merged];
        }

        live.Add(merged);
        weight[merged] = total;
        foreach (var k in rep.Keys.ToList())
        {
            if (rep[k] == ba || rep[k] == bb)
            {
                rep[k] = merged;
            }
        }

        rep.TryAdd(merged, merged);
    }

    /// <summary>A picture of many colours (a painting, a photo) first loses the lowest bits of each channel, all at once: merging pair by pair would take long.</summary>
    private static bool Coarsen(HashSet<int> live, Dictionary<int, int> weight, Dictionary<int, int> rep)
    {
        // the fewest low bits that merge something (1 bit, then 2, 3, 4 of each channel)
        var mask = new[] { 0x0421, 0x0C63, 0x1CE7, 0x3DEF }.Select(m => ~m & 0x7FFF)
            .First(m => live.Select(c => c & m).Distinct().Count() < live.Count || m == (~0x3DEF & 0x7FFF));
        var map = live.ToDictionary(c => c, c => c & mask);
        if (map.Values.Distinct().Count() == live.Count)
        {
            return false;
        }

        live.Clear();
        var sums = new Dictionary<int, int>();
        foreach (var (c, to) in map)
        {
            sums[to] = sums.GetValueOrDefault(to) + weight[c];
            live.Add(to);
        }

        foreach (var (c, w) in sums)
        {
            weight[c] = w;
        }

        foreach (var k in rep.Keys.ToList())
        {
            rep[k] = map[rep[k]];
        }

        foreach (var c in live)
        {
            rep.TryAdd(c, c);
        }

        return true;
    }

    /// <summary>How far a colour may move to take a bank's closest one: about two steps of the GBA's 32 per channel.</summary>
    public const double Close = 48;

    /// <summary>A colour distance close to the eye's (in the GBA's 5 bits a channel): green weighs most, blue least.</summary>
    public static double Distance(int a, int b)
    {
        int dr = (a & 31) - (b & 31), dg = (a >> 5 & 31) - (b >> 5 & 31), db = (a >> 10 & 31) - (b >> 10 & 31);
        return 3 * dr * dr + 4 * dg * dg + 2 * db * db;
    }
}
