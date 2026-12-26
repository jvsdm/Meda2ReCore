using System.Buffers.Binary;
using Medabots.Data.Gba;

namespace Medabots.Data.Maps;

/// <summary>
/// One background layer of a field area, as the engine stores it (decompressed): a 16-byte header (u32 width and height
/// in 8 px cells, u32 tile count of the tileset, u32 0) and then a u16 per cell: tile (10 bits), h-flip, v-flip,
/// palette bank (4 bits). The engine adds 0x80 to the tile when it copies the layer to VRAM.
/// In a project it is the pret-style layerN.bin (the cells only) plus the header fields in layout.json.
/// </summary>
public sealed record MapLayer(int Width, int Height, int TileCount, uint Reserved, uint[] Cells)
{
    public const int HeaderBytes = 16;

    public static MapLayer Parse(ReadOnlySpan<byte> data)
    {
        var width = (int)BinaryPrimitives.ReadUInt32LittleEndian(data);
        var height = (int)BinaryPrimitives.ReadUInt32LittleEndian(data[4..]);
        var tileCount = (int)BinaryPrimitives.ReadUInt32LittleEndian(data[8..]);
        var reserved = BinaryPrimitives.ReadUInt32LittleEndian(data[12..]);
        var cells = new uint[width * height];
        for (var i = 0; i < cells.Length; i++)
        {
            cells[i] = BinaryPrimitives.ReadUInt16LittleEndian(data[(HeaderBytes + i * 2)..]);
        }

        return new MapLayer(width, height, tileCount, reserved, cells);
    }

    public byte[] Serialize()
    {
        var data = new byte[HeaderBytes + Cells.Length * 2];
        BinaryPrimitives.WriteUInt32LittleEndian(data, (uint)Width);
        BinaryPrimitives.WriteUInt32LittleEndian(data.AsSpan(4), (uint)Height);
        BinaryPrimitives.WriteUInt32LittleEndian(data.AsSpan(8), (uint)TileCount);
        BinaryPrimitives.WriteUInt32LittleEndian(data.AsSpan(12), Reserved);
        for (var i = 0; i < Cells.Length; i++)
        {
            BinaryPrimitives.WriteUInt16LittleEndian(data.AsSpan(HeaderBytes + i * 2), (ushort)Cells[i]);
        }

        return data;
    }

    /// <summary>The pret-style layerN.bin: the cells, u16 little endian, row by row.</summary>
    public byte[] CellsBin() => Serialize()[HeaderBytes..];

    public static MapLayer FromCellsBin(int width, int height, int tileCount, uint reserved, ReadOnlySpan<byte> bin)
    {
        var cells = new uint[width * height];
        for (var i = 0; i < cells.Length; i++)
        {
            cells[i] = BinaryPrimitives.ReadUInt16LittleEndian(bin[(i * 2)..]);
        }

        return new MapLayer(width, height, tileCount, reserved, cells);
    }

    public static MapLayer FromRom(ReadOnlySpan<byte> rom, int offset) => Parse(Lz77.Decompress(rom, offset));
}

/// <summary>
/// A layer of a free tileset (Meda2 ReCore's .tm32): "TM32", u32 width and height in 8 px cells, then a u32 a cell: 0
/// nothing, else the tile + 1 (bits 0-23), bit 30 mirrored left-right, bit 31 upside down. The layers lie as the game's.
/// </summary>
public static class FreeLayer
{
    public const int HeaderBytes = 12;
    public const uint HFlip = 0x40000000, VFlip = 0x80000000, TileMask = 0xFFFFFF;

    public static bool Is(byte[] blob) => blob.Length >= HeaderBytes && blob[0] == 'T' && blob[1] == 'M' && blob[2] == '3' && blob[3] == '2';

    public static byte[] New(int width, int height, uint[]? cells = null)
    {
        var data = new byte[HeaderBytes + width * height * 4];
        "TM32"u8.CopyTo(data);
        BinaryPrimitives.WriteInt32LittleEndian(data.AsSpan(4), width);
        BinaryPrimitives.WriteInt32LittleEndian(data.AsSpan(8), height);
        for (var i = 0; cells is not null && i < cells.Length; i++)
        {
            BinaryPrimitives.WriteUInt32LittleEndian(data.AsSpan(HeaderBytes + i * 4), cells[i]);
        }

        return data;
    }

    public static (int Width, int Height, uint[] Cells) Parse(byte[] blob)
    {
        var (w, h) = (BinaryPrimitives.ReadInt32LittleEndian(blob.AsSpan(4)), BinaryPrimitives.ReadInt32LittleEndian(blob.AsSpan(8)));
        var cells = new uint[w * h];
        for (var i = 0; i < cells.Length; i++)
        {
            cells[i] = BinaryPrimitives.ReadUInt32LittleEndian(blob.AsSpan(HeaderBytes + i * 4));
        }

        return (w, h, cells);
    }

    /// <summary>A cell for tile <paramref name="tile"/> (0-based) with the flips.</summary>
    public static uint Cell(int tile, bool hflip = false, bool vflip = false) =>
        (uint)(tile + 1) | (hflip ? HFlip : 0) | (vflip ? VFlip : 0);

    /// <summary>The tile of a cell (0-based), -1 for nothing.</summary>
    public static int Tile(uint cell) => (int)(cell & TileMask) - 1;
}

/// <summary>What a cell value means, on a GBA layer (tile, flips, bank in 16 bits) or a free one (<see cref="FreeLayer"/>).</summary>
public static class CellBits
{
    public static bool Used(uint c, bool free) => free ? c != 0 : (c & 0x3FF) != 0;

    public static bool HFlip(uint c, bool free) => (c & (free ? FreeLayer.HFlip : 0x400u)) != 0;

    public static bool VFlip(uint c, bool free) => (c & (free ? FreeLayer.VFlip : 0x800u)) != 0;

    /// <summary>The cell mirrored (left-right and/or upside down).</summary>
    public static uint Flip(uint c, bool free, bool h, bool v) =>
        c ^ (h ? (free ? FreeLayer.HFlip : 0x400u) : 0) ^ (v ? (free ? FreeLayer.VFlip : 0x800u) : 0);

    public static string Describe(uint c, bool free) => free
        ? (c == 0 ? "nothing" : $"tile {FreeLayer.Tile(c)}")
        : $"tile {c & 0x3FF}, bank {c >> 12}";
}

/// <summary>A cell value of a layer.</summary>
public readonly record struct MapCell(uint Raw)
{
    public int Tile => (int)(Raw & 0x3FF);
    public bool HFlip => (Raw & 0x400) != 0;
    public bool VFlip => (Raw & 0x800) != 0;
    public int Bank => (int)(Raw >> 12 & 0xF);
}
