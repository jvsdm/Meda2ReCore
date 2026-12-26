using Medabots.Data.Rom;

namespace Medabots.Data.Maps;

/// <summary>A warp: stepping on (X, Y) takes the player to (ToX, ToY) of area ToArea. 8 bytes.</summary>
public sealed record Warp(byte X, byte Y, byte ToArea, byte Dir, byte Unused0, byte Unused1, byte ToX, byte ToY)
{
    public byte[] ToBytes() => [X, Y, ToArea, Dir, Unused0, Unused1, ToX, ToY];

    /// <summary>Unused0 of a warp to an area past 255 (Meda2 ReCore only): Unused1 is then the id's high byte.</summary>
    public const byte FarMark = 0xFE;

    /// <summary>The target area: ToArea, plus the high byte of a far warp (the game's bytes there never reach 0xFE).</summary>
    public int Target => ToArea | (Unused0 == FarMark ? Unused1 << 8 : 0);

    /// <summary>The same warp to <paramref name="area"/> (0-65534): past 255 the two unused bytes hold the high byte.</summary>
    public Warp WithTarget(int area) => area > 255
        ? this with { ToArea = (byte)area, Unused0 = FarMark, Unused1 = (byte)(area >> 8) }
        : Unused0 == FarMark ? this with { ToArea = (byte)area, Unused0 = 0, Unused1 = 0 } : this with { ToArea = (byte)area };

    public static Warp From(ReadOnlySpan<byte> r) => new(r[0], r[1], r[2], r[3], r[4], r[5], r[6], r[7]);
}

/// <summary>A sign / door message: facing (X, Y) in the directions of Mask shows message Value. 4 bytes.</summary>
public sealed record AreaExit(byte X, byte Y, byte Mask, ushort Value)
{
    public byte[] ToBytes() => [X, Y, Mask, (byte)Value];

    public static AreaExit From(ReadOnlySpan<byte> r) => new(r[0], r[1], r[2], r[3]);
}

/// <summary>An NPC or trigger at (X, Y): Kind (4 bits) and Event (12 bits), animation, load order, story phases (bit per phase). 8 bytes.</summary>
public sealed record Npc(byte X, byte Y, int Kind, int Event, byte Anim, byte LoadOrder, ushort Phases)
{
    public byte[] ToBytes()
    {
        var word = (ushort)((Kind << 12) | (Event & 0xFFF));
        return [X, Y, (byte)word, (byte)(word >> 8), Anim, LoadOrder, (byte)Phases, (byte)(Phases >> 8)];
    }

    public static Npc From(ReadOnlySpan<byte> r)
    {
        var word = r[2] | r[3] << 8;
        return new Npc(r[0], r[1], word >> 12, word & 0xFFF, r[4], r[5], (ushort)(r[6] | r[7] << 8));
    }
}

/// <summary>
/// One field area. Graphics are named blobs (shared between areas by name). The record data (collision, warps...) is
/// stored on the area that owns it; other areas that point at the same data name the owner (Owners[kind]).
/// Tail = the bytes after the terminator up to the next record block, kept so a rebuild gives the same bytes.
/// </summary>
public sealed class Area
{
    public int Id { get; init; }
    public string Name => $"MAP_AREA_{Id:D3}";

    /// <summary>The name shown in the Studio (map.json "name"); renameable. Null until a project names it.</summary>
    public string? Title { get; set; }
    public int Width { get; set; }           // 8 px cells (a free tileset's map: up to 512)
    public int Height { get; set; }
    public byte Song { get; set; }
    public byte Type { get; set; }
    public byte TownMapPlace { get; set; }
    public byte[] BattleSettings { get; set; } = new byte[8];
    public byte[] EncounterGroups { get; set; } = new byte[4];

    /// <summary>Meda2 ReCore mods: the random Robattles as a list, each with its own chance (null: the 4 groups).</summary>
    public List<RandomBattle>? RandomBattles { get; set; }

    public string? Tiles { get; set; }
    public string? AnimTiles { get; set; }
    public string?[] Tilemaps { get; set; } = new string?[3];
    public string? Palette { get; set; }

    /// <summary>BG palette banks the area loads in a mod of Meda2 ReCore ("palette_banks"; null: the game's 13).</summary>
    public int? PaletteBanks { get; set; }

    /// <summary>
    /// A free tileset (Meda2 ReCore, area.json "tileset_png"): the name of its tiles in the set (<see cref="FreeTiles"/>);
    /// the three <see cref="Tilemaps"/> are then .tm32 layers and <see cref="Tiles"/>, <see cref="Palette"/> are null.
    /// </summary>
    public string? FreeTileset { get; set; }

    /// <summary>What a free area shows under its ground's empty cells (0xRRGGBB; area.json "backdrop").</summary>
    public int Backdrop { get; set; }

    public bool IsFree => FreeTileset is not null;

    /// <summary>
    /// Animated tiles of a free area (area.json "animations"): each list the tile of each frame of the area's tile
    /// animation; the layers use its first.
    /// </summary>
    public List<int[]> FreeAnimations { get; set; } = [];

    public Dictionary<AreaDataKind, int> Owners { get; } = [];

    public byte[]? Collision { get; set; }
    public byte[] CollisionTail { get; set; } = [];
    public List<Warp>? Warps { get; set; }
    public byte[] WarpsTail { get; set; } = [];
    public List<AreaExit>? Exits { get; set; }
    public byte[] ExitsTail { get; set; } = [];
    public List<Npc>? Npcs { get; set; }
    public byte[] NpcsTail { get; set; } = [];
    public byte[]? TileAnim { get; set; }      // format not decoded yet: raw bytes
    public byte[]? SpriteSheets { get; set; }  // sheet ids up to 0xFF: raw bytes

    /// <summary>
    /// Meda2 ReCore: the sheet of each slot written {"sheet": N} in sprites.json (any sheet, 0-65534, a mod's new ones
    /// included), -1 where the byte decides; null when no slot has one. Its byte is then 1.
    /// </summary>
    public int[]? WideSheets { get; set; }

    public bool Owns(AreaDataKind kind) => Owners.TryGetValue(kind, out var o) && o == Id;
}

/// <summary>A graphics blob of the area tables: kind tiles | animtiles | tilemap | palette.</summary>
public sealed record GfxBlob(string Name, string Kind, int At, int Length);

/// <summary>Where a record segment sits in the base ROM (so the rebuild keeps the order).</summary>
public sealed record AreaSegment(AreaDataKind Kind, int At, int Length, int Owner);

/// <summary>All areas of a base game plus the original placement of every piece.</summary>
public sealed class AreaSet
{
    public required string BaseGameId { get; init; }
    public List<Area> Areas { get; } = [];
    public List<GfxBlob> Gfx { get; } = [];
    public List<AreaSegment> Segments { get; } = [];

    /// <summary>Decompressed contents of the graphics blobs (tiles, animtiles, tilemap) and raw palettes.</summary>
    public Dictionary<string, byte[]> GfxData { get; } = [];

    /// <summary>Tiles a row in the PNG of each free tileset (<see cref="FreeTiles"/>), by its name.</summary>
    public Dictionary<string, int> FreeColumns { get; } = [];
}
