namespace Medabots.Data.Maps;

/// <summary>
/// Room in a tileset: the tiles no map drawn with it uses are taken out and the rest close up (how the mixed city made
/// room for the Select Corps HQ: the lab, the museum and the depot left, their tiles with them). Kept: tile 0, the tiles
/// the tile animation of a map writes over (1 to its count: the game copies the frames there), and the tiles of the
/// pieces saved for this tileset (imported pictures, stamps), which are renumbered with the maps.
/// </summary>
public static class TilesetCleanup
{
    /// <summary>What a cleanup changed: the tiles it took out, the layers it renumbered, the new tile count.</summary>
    public sealed record Result(int Removed, int Tiles, IReadOnlyList<string> Layers, IReadOnlyList<SavedStamp> Stamps, Func<uint, uint> Renumber);

    /// <summary>
    /// Takes out of <paramref name="tilesName"/> the tiles unused by the maps of <paramref name="set"/> drawn with it and
    /// by <paramref name="stamps"/> (those of this tileset are rewritten) and by <paramref name="alsoKeep"/> (cells in use
    /// elsewhere, as the brush: Result.Renumber gives their new numbers). Returns null when nothing is unused.
    /// </summary>
    public static Result? RemoveUnused(AreaSet set, string tilesName, IReadOnlyList<SavedStamp> stamps, IEnumerable<uint[]?>? alsoKeep = null)
    {
        var tiles = set.GfxData[tilesName];
        var count = tiles.Length / 32;
        var users = set.Areas.Where(a => a.Tiles == tilesName).ToList();
        var layerNames = users.SelectMany(a => a.Tilemaps).Where(n => n is not null).Select(n => n!).Distinct().ToList();
        var key = StampBook.TilesetKey(tilesName);
        var ownStamps = stamps.Where(s => s.Tileset == key).ToList();

        var keep = new bool[count];
        keep[0] = true;
        foreach (var a in users)
        {
            // the animation copies its frames over tiles 1..n (VRAM 0x06009020): they stay where they are
            if (a.TileAnim is { Length: > 2 } anim && anim[0] != 0xFF && anim[2] != 0)
            {
                for (var t = 1; t <= anim[0] && t < count; t++)
                {
                    keep[t] = true;
                }
            }
        }

        void Mark(uint cell)
        {
            var t = cell & 0x3FF;
            if (t < count)
            {
                keep[t] = true;
            }
        }

        foreach (var name in layerNames)
        {
            var blob = set.GfxData[name];
            for (var o = MapLayer.HeaderBytes; o + 1 < blob.Length; o += 2)
            {
                Mark((uint)(blob[o] | blob[o + 1] << 8));
            }
        }

        foreach (var cells in ownStamps.SelectMany(s => s.Layers).Concat(alsoKeep ?? []).Where(l => l is not null))
        {
            foreach (var c in cells!)
            {
                Mark(c);
            }
        }

        var removed = keep.Count(k => !k);
        if (removed == 0)
        {
            return null;
        }

        var newIndex = new int[count];
        var outTiles = new List<byte>();
        for (var t = 0; t < count; t++)
        {
            if (keep[t])
            {
                newIndex[t] = outTiles.Count / 32;
                outTiles.AddRange(tiles.AsSpan(t * 32, 32).ToArray());
            }
        }

        uint Renumber(uint cell) => (cell & 0x3FF) < count ? (uint)((cell & 0xFC00) | newIndex[cell & 0x3FF]) : cell;

        set.GfxData[tilesName] = outTiles.ToArray();
        foreach (var name in layerNames)
        {
            var blob = set.GfxData[name];
            for (var o = MapLayer.HeaderBytes; o + 1 < blob.Length; o += 2)
            {
                var v = Renumber((uint)(blob[o] | blob[o + 1] << 8));
                (blob[o], blob[o + 1]) = ((byte)v, (byte)(v >> 8));
            }
        }

        var newStamps = ownStamps.Select(s => s with
        {
            Layers = s.Layers.Select(l => l?.Select(Renumber).ToArray()).ToArray(),
        }).ToList();
        return new Result(removed, outTiles.Count / 32, layerNames, newStamps, Renumber);
    }
}
