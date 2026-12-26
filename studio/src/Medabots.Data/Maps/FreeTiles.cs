using Medabots.Data.Rom;
using Medabots.Data.Formats;
using Medabots.Data.Gba;

namespace Medabots.Data.Maps;

/// <summary>
/// Free tilesets of Meda2 ReCore (docs/MODS.md "Free tilesets"): 8x8 tiles in any colour, as many as needed, no palette
/// banks. In the set a free tileset is a blob of tiles one after another, 64 ARGB words (0xAARRGGBB) each; its PNG lays
/// them <see cref="AreaSet.FreeColumns"/> to a row. The colours are kept at 5 bits a channel (what the game shows) and
/// a pixel with alpha under 128 is see-through (0).
/// </summary>
public static class FreeTiles
{
    public const int TileBytes = 256;

    public static int Count(byte[] tiles) => tiles.Length / TileBytes;

    private static uint Norm(uint argb) => argb >> 24 < 128 ? 0 : MapRenderer.Game5(argb | 0xFF000000);

    /// <summary>The tiles of a PNG (its sides multiples of 8), left to right, top to bottom.</summary>
    public static byte[] FromPng(RgbaImage img)
    {
        if (img.Width % 8 != 0 || img.Height % 8 != 0)
        {
            throw new InvalidDataException($"A free tileset is 8x8 tiles: the picture is {img.Width}x{img.Height}.");
        }

        var cols = img.Width / 8;
        var count = cols * (img.Height / 8);
        var data = new byte[count * TileBytes];
        for (var t = 0; t < count; t++)
        {
            for (var y = 0; y < 8; y++)
            {
                for (var x = 0; x < 8; x++)
                {
                    var c = Norm(img.Pixels[(t / cols * 8 + y) * img.Width + t % cols * 8 + x]);
                    BitConverter.TryWriteBytes(data.AsSpan((t * 64 + y * 8 + x) * 4), c);
                }
            }
        }

        return data;
    }

    public static RgbaImage ToPng(byte[] tiles, int columns)
    {
        var count = Count(tiles);
        var rows = Math.Max(1, (count + columns - 1) / columns);
        var px = new uint[columns * 8 * rows * 8];
        for (var t = 0; t < count; t++)
        {
            for (var y = 0; y < 8; y++)
            {
                for (var x = 0; x < 8; x++)
                {
                    px[(t / columns * 8 + y) * columns * 8 + t % columns * 8 + x] = MapRenderer.FreePixel(tiles, t, x, y);
                }
            }
        }

        return new RgbaImage(columns * 8, rows * 8, px);
    }

    private static uint[] TilePixels(byte[] tiles, int t)
    {
        var p = new uint[64];
        for (var i = 0; i < 64; i++)
        {
            p[i] = BitConverter.ToUInt32(tiles, t * TileBytes + i * 4);
        }

        return p;
    }

    private static uint[] Flip(uint[] p, bool h, bool v)
    {
        var o = new uint[64];
        for (var y = 0; y < 8; y++)
        {
            for (var x = 0; x < 8; x++)
            {
                o[y * 8 + x] = p[(v ? 7 - y : y) * 8 + (h ? 7 - x : x)];
            }
        }

        return o;
    }

    private static string Key(uint[] p) => System.Convert.ToBase64String(System.Runtime.InteropServices.MemoryMarshal.AsBytes(p.AsSpan()));

    /// <summary>Finds tiles again: a tileset's tiles by their pixels, mirrored ones included.</summary>
    public sealed class Index
    {
        private readonly Dictionary<string, uint> _cells = [];
        private readonly List<uint[]> _added = [];
        private int _count;

        public Index(byte[] tiles)
        {
            for (var t = 0; t < Count(tiles); t++)
            {
                Remember(TilePixels(tiles, t), t);
            }

            _count = Count(tiles);
        }

        public int Added => _added.Count;

        public int Reused { get; private set; }

        private void Remember(uint[] p, int t)
        {
            foreach (var (h, v) in new[] { (false, false), (true, false), (false, true), (true, true) })
            {
                _cells.TryAdd(Key(Flip(p, h, v)), FreeLayer.Cell(t, h, v));
            }
        }

        /// <summary>The cell that draws these 64 pixels: 0 when all are see-through, an old tile (maybe mirrored), else a new one.</summary>
        public uint CellFor(uint[] pixels)
        {
            var p = pixels.Select(Norm).ToArray();
            if (p.All(c => c == 0))
            {
                return 0;
            }

            if (_cells.TryGetValue(Key(p), out var cell))
            {
                Reused++;
                return cell;
            }

            _added.Add(p);
            Remember(p, _count);
            return FreeLayer.Cell(_count++);
        }

        /// <summary>A tile added as it is, never found again (a frame of an animation: no other cell may draw it).</summary>
        public int Append(uint[] pixels)
        {
            _added.Add(pixels.Select(Norm).ToArray());
            return _count++;
        }

        /// <summary>The tileset with the tiles added.</summary>
        public byte[] Tiles(byte[] old)
        {
            var data = new byte[old.Length + _added.Count * TileBytes];
            old.CopyTo(data, 0);
            for (var i = 0; i < _added.Count; i++)
            {
                for (var k = 0; k < 64; k++)
                {
                    BitConverter.TryWriteBytes(data.AsSpan(old.Length + i * TileBytes + k * 4), _added[i][k]);
                }
            }

            return data;
        }
    }

    /// <summary>A picture cut into cells of the tileset <paramref name="tilesName"/> (tiles added as needed, none twice).</summary>
    public sealed record Piece(int Width, int Height, uint[] Cells, int NewTiles, int ReusedTiles);

    public static Piece AddPicture(AreaSet set, string tilesName, RgbaImage img)
    {
        var (w, h) = ((img.Width + 7) / 8, (img.Height + 7) / 8);
        var index = new Index(set.GfxData[tilesName]);
        var cells = new uint[w * h];
        for (var cy = 0; cy < h; cy++)
        {
            for (var cx = 0; cx < w; cx++)
            {
                var p = new uint[64];
                for (var y = 0; y < 8; y++)
                {
                    for (var x = 0; x < 8; x++)
                    {
                        var (px, py) = (cx * 8 + x, cy * 8 + y);
                        p[y * 8 + x] = px < img.Width && py < img.Height ? img.Pixels[py * img.Width + px] : 0;
                    }
                }

                cells[cy * w + cx] = index.CellFor(p);
            }
        }

        set.GfxData[tilesName] = index.Tiles(set.GfxData[tilesName]);
        return new Piece(w, h, cells, index.Added, index.Reused);
    }

    /// <summary>The 64 pixels a GBA cell draws (tile 0 of the area: nothing, as the editor shows it).</summary>
    private static uint[] GbaPixels(byte[] tiles, GbaColor[] palette, uint cell) => GbaPixels(tiles, palette, cell, new MapCell(cell).Tile);

    /// <summary>The same, the tile's 32 bytes at tile <paramref name="at"/> of <paramref name="tiles"/>.</summary>
    private static uint[] GbaPixels(byte[] tiles, GbaColor[] palette, uint cell, int at)
    {
        var c = new MapCell(cell);
        var p = new uint[64];
        if (c.Tile == 0 || at < 0 || (at + 1) * Gba4bpp.TileBytes > tiles.Length)
        {
            return p;
        }

        for (var y = 0; y < 8; y++)
        {
            for (var x = 0; x < 8; x++)
            {
                var (sx, sy) = (c.HFlip ? 7 - x : x, c.VFlip ? 7 - y : y);
                var b = tiles[at * Gba4bpp.TileBytes + sy * 4 + sx / 2];
                var i = (sx & 1) == 0 ? b & 0x0F : b >> 4;
                if (i != 0)
                {
                    var k = palette[Math.Min(palette.Length - 1, c.Bank * 16 + i)];
                    p[y * 8 + x] = 0xFF000000 | (uint)k.R << 16 | (uint)k.G << 8 | k.B;
                }
            }
        }

        return p;
    }

    /// <summary>
    /// Cells of the GBA tileset of <paramref name="from"/> as cells of the free tileset <paramref name="tilesName"/> of
    /// <paramref name="set"/> (tiles added as needed): a piece brought from a GBA map into a free one.
    /// </summary>
    public static (uint[]?[] Layers, int NewTiles) FromGba(AreaSet from, Area source, uint[]?[] layers, AreaSet set, string tilesName)
    {
        var tiles = from.GfxData[source.Tiles!];
        var palette = MapRenderer.Banks(from.GfxData[source.Palette!]);
        var index = new Index(set.GfxData[tilesName]);
        var outLayers = layers.Select(l => l?.Select(c => index.CellFor(GbaPixels(tiles, palette, c))).ToArray()).ToArray();
        set.GfxData[tilesName] = index.Tiles(set.GfxData[tilesName]);
        return (outLayers, index.Added);
    }

    /// <summary>Cells of another free tileset as cells of <paramref name="tilesName"/> (tiles added as needed).</summary>
    public static (uint[]?[] Layers, int NewTiles) FromFree(AreaSet from, Area source, uint[]?[] layers, AreaSet set, string tilesName)
    {
        var tiles = from.GfxData[source.FreeTileset!];
        var index = new Index(set.GfxData[tilesName]);
        var outLayers = layers.Select(l => l?.Select(c => index.CellFor(FreeCellPixels(tiles, c))).ToArray()).ToArray();
        set.GfxData[tilesName] = index.Tiles(set.GfxData[tilesName]);
        return (outLayers, index.Added);
    }

    /// <summary>The 64 pixels a free cell draws, its flips applied.</summary>
    private static uint[] FreeCellPixels(byte[] tiles, uint cell)
    {
        var p = new uint[64];
        if (cell == 0)
        {
            return p;
        }

        var t = FreeLayer.Tile(cell);
        var (h, v) = ((cell & FreeLayer.HFlip) != 0, (cell & FreeLayer.VFlip) != 0);
        for (var y = 0; y < 8; y++)
        {
            for (var x = 0; x < 8; x++)
            {
                p[y * 8 + x] = MapRenderer.FreePixel(tiles, t, h ? 7 - x : x, v ? 7 - y : y);
            }
        }

        return p;
    }

    /// <summary>
    /// The area's GBA graphics as a free tileset named <paramref name="tilesName"/> and three .tm32 layers named
    /// <paramref name="layerNames"/> (it draws the same): every tile and colour bank its layers use becomes a tile in its
    /// own colours; the tiles its tile animation swaps (1 to n, from its animtiles) an animation, a tile a frame. Returns
    /// the graphics to mark changed.
    /// </summary>
    public static IReadOnlyList<string> Convert(AreaSet set, Area a, string tilesName, string[] layerNames)
    {
        if (a.IsFree)
        {
            return [];
        }

        var tiles = a.Tiles is null ? [] : set.GfxData[a.Tiles];
        var palette = a.Palette is null ? new GbaColor[256] : MapRenderer.Banks(set.GfxData[a.Palette]);
        var index = new Index([]);
        // the tile animation: tiles 1-n of the area take frame k of animtiles (animate_area_bg_tiles)
        var anim = a.Owners.TryGetValue(AreaDataKind.TileAnim, out var ao) ? set.Areas[ao].TileAnim : null;
        var animN = anim is { Length: > 3 } && anim[2] != 0 && a.AnimTiles is { } at0 && set.GfxData.ContainsKey(at0) ? anim[0] : 0;
        var frames = animN == 0 ? 0 : anim!.Skip(3).TakeWhile(b => b != 0xFF).DefaultIfEmpty((byte)0).Max() + 1;
        var animTiles = animN == 0 ? [] : set.GfxData[a.AnimTiles!];
        var animated = new Dictionary<(int Tile, int Bank), int>();
        var animations = new List<int[]>();
        uint CellOf(uint c)
        {
            var mc = new MapCell(c);
            if (mc.Tile < 1 || mc.Tile > animN)
            {
                return index.CellFor(GbaPixels(tiles, palette, c));
            }

            if (!animated.TryGetValue((mc.Tile, mc.Bank), out var first))
            {
                var plain = (uint)(mc.Tile | mc.Bank << 12);   // the frames unflipped: the cell keeps its flips
                var list = Enumerable.Range(0, frames).Select(f => index.Append(GbaPixels(animTiles, palette, plain, f * animN + mc.Tile - 1))).ToArray();
                animations.Add(list);
                animated[(mc.Tile, mc.Bank)] = first = list[0];
            }

            return FreeLayer.Cell(first, mc.HFlip, mc.VFlip);
        }

        var first = a.Tilemaps[0] is { } t0 ? MapLayer.Parse(set.GfxData[t0]) : null;
        for (var l = 0; l < 3; l++)
        {
            var layer = a.Tilemaps[l] is { } n ? MapLayer.Parse(set.GfxData[n]) : null;
            var (w, h) = layer is null ? (first?.Width ?? a.Width, first?.Height ?? a.Height) : (layer.Width, layer.Height);
            var cells = layer?.Cells.Select(CellOf).ToArray();
            set.GfxData[layerNames[l]] = FreeLayer.New(w, h, cells);
            if (!set.Gfx.Any(g => g.Name == layerNames[l]))
            {
                set.Gfx.Add(new GfxBlob(layerNames[l], "tm32", -1, 0));
            }

            a.Tilemaps[l] = layerNames[l];
        }

        set.GfxData[tilesName] = index.Tiles([]);
        if (!set.Gfx.Any(g => g.Name == tilesName))
        {
            set.Gfx.Add(new GfxBlob(tilesName, "freetiles", -1, 0));
        }

        set.FreeColumns.TryAdd(tilesName, 16);
        var bd = palette[0];
        a.Backdrop = bd.R << 16 | bd.G << 8 | bd.B;
        a.FreeTileset = tilesName;
        a.FreeAnimations = animations;
        a.Tiles = a.AnimTiles = a.Palette = null;
        a.PaletteBanks = null;
        return [tilesName, .. layerNames];
    }
}
