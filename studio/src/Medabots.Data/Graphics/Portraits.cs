using System.Buffers.Binary;
using Medabots.Data.Formats;
using Medabots.Data.Gba;
using Medabots.Data.Maps;

namespace Medabots.Data.Graphics;

/// <summary>
/// Message window portraits (src/engine/tilemap.c): gPortraitTiles[set][9] (compressed 64x64, 8x8 tiles in order) and
/// gPortraitPalettes[set]. The set is the character (the &lt;portrait side set face&gt; of a message). Entries a set
/// does not have point to one shared filler picture. Rokusho US addresses.
/// </summary>
public sealed class Portraits
{
    private const int Gba = 0x08000000, TilesAt = 0x3AFD08, PalettesAt = 0x3B15C8;
    public const int Faces = 9;
    private readonly byte[] _rom;
    private readonly int _filler;

    public int Count { get; }

    public Portraits(byte[] rom)
    {
        _rom = rom;
        Count = (PalettesAt - TilesAt) / (4 * Faces);
        // the picture most entries point to is the filler
        _filler = Enumerable.Range(0, Count * Faces).Select(i => Word(TilesAt + 4 * i)).GroupBy(p => p)
            .OrderByDescending(g => g.Count()).First().Key;
    }

    private int Word(int at) => BinaryPrimitives.ReadInt32LittleEndian(_rom.AsSpan(at));

    /// <summary>The faces a set really has (index 0-8).</summary>
    public IEnumerable<int> FacesOf(int set) =>
        Enumerable.Range(0, Faces).Where(i => Word(TilesAt + 4 * (set * Faces + i)) is var p && p != _filler && p >= Gba && p < Gba + _rom.Length);

    /// <summary>
    /// The game's portrait as the mod's portraits/NNN.png is written: its faces 64x64 side by side up to the last one
    /// it has (a face it lacks shows face 0, as the game does), indexed with the set's 16 colours. Null: no faces.
    /// </summary>
    public IndexedImage? SetImage(int set)
    {
        var faces = FacesOf(set).ToList();
        if (faces.Count == 0)
        {
            return null;
        }

        var count = faces.Max() + 1;
        var px = new byte[count * 64 * 64];
        for (var face = 0; face < count; face++)
        {
            var tiles = LeCompression.Any(_rom, Word(TilesAt + 4 * (set * Faces + (faces.Contains(face) ? face : faces[0]))) - Gba);
            for (var t = 0; t < Math.Min(64, tiles.Length / 32); t++)
            {
                for (var y = 0; y < 8; y++)
                {
                    for (var x = 0; x < 8; x++)
                    {
                        var b = tiles[t * 32 + y * 4 + x / 2];
                        px[((t / 8) * 8 + y) * count * 64 + face * 64 + (t % 8) * 8 + x] = (byte)((x & 1) == 1 ? b >> 4 : b & 15);
                    }
                }
            }
        }

        return new IndexedImage(count * 64, 64, px, GbaColor.ReadPalette(_rom.AsSpan(Word(PalettesAt + 4 * set) - Gba), 16));
    }

    public MapRenderer.Frame Render(int set, int face)
    {
        var tiles = LeCompression.Any(_rom, Word(TilesAt + 4 * (set * Faces + face)) - Gba);
        var pal = GbaColor.ReadPalette(_rom.AsSpan(Word(PalettesAt + 4 * set) - Gba), 16);
        var px = new byte[64 * 64 * 4];
        for (var t = 0; t < Math.Min(64, tiles.Length / 32); t++)
        {
            for (var y = 0; y < 8; y++)
            {
                for (var x = 0; x < 8; x++)
                {
                    var b = tiles[t * 32 + y * 4 + x / 2];
                    var v = (x & 1) == 1 ? b >> 4 : b & 15;
                    var c = pal[v];
                    var o = (((t / 8) * 8 + y) * 64 + (t % 8) * 8 + x) * 4;
                    (px[o], px[o + 1], px[o + 2], px[o + 3]) = (c.B, c.G, c.R, (byte)(v == 0 ? 0 : 255));
                }
            }
        }

        return new MapRenderer.Frame(64, 64, px);
    }
}
