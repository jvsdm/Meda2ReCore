namespace Medabots.Data.Rom;

/// <summary>
/// Where the field-area tables live in a base game (ROM offsets, not GBA addresses). Rokusho US comes from the decomp's
/// symbols (Medabots/motor/medabots_rokusho.map); the other versions are added when the engine matches them (F6).
/// </summary>
public sealed record AreaTables(
    int AreaCount,
    int MapSizes,          // u8 width, u8 height in 8 px cells (gAreaMapSizes)
    int BgTiles,           // pointer: LZ77 tileset (gAreaBgTiles)
    int AnimBgTiles,       // pointer: LZ77 animated tiles or null (gAreaAnimBgTiles)
    int BgTilemaps,        // 3 pointers (12 bytes): LZ77 layers front, middle, ground (gAreaBgTilemaps)
    int BgPalettes,        // pointer: 0xD0 colours = 13 banks (gAreaBgPalettes)
    int CollisionMaps,     // pointer: one byte per 16 px cell (gAreaCollisionMaps)
    int TileAnims,         // pointer (gAreaTileAnims)
    int Exits,             // pointer: 4-byte records (gAreaExits)
    int Warps,             // pointer: 8-byte records (gAreaWarps)
    int SpriteSheetIds,    // pointer (gAreaSpriteSheetIds)
    int NpcRecords,        // pointer: 8-byte records (gAreaNpcRecords)
    int Songs,             // u8 (gAreaSongs)
    int BattleSettings,    // 8 bytes (gAreaBattleSettings)
    int RandomEncounters,  // 4 bytes (gAreaRandomEncounters)
    int Types,             // u8 (gAreaTypes)
    int TownMapPlace,      // u8 (gAreaTownMapPlace)
    int SpriteSheetsEnd)   // the sprite-sheet lists sit AFTER their table; their block ends here
{
    public const int GbaRomBase = 0x08000000;
    public const int PaletteColours = 0xD0;

    public static AreaTables? For(BaseGame game) => game.Id switch
    {
        "rokusho-us" => new AreaTables(192,
            MapSizes: 0x3F8B74, BgTiles: 0x3F8CF4, AnimBgTiles: 0x3F8FF4, BgTilemaps: 0x3F92F4, BgPalettes: 0x3F9BF4,
            CollisionMaps: 0x4045A8, TileAnims: 0x4096F4, Exits: 0x40FAF4, Warps: 0x413114, SpriteSheetIds: 0x413514,
            NpcRecords: 0x4837A0, Songs: 0x47EB80, BattleSettings: 0x3BEA90, RandomEncounters: 0x3BF090,
            Types: 0x3D29EB, TownMapPlace: 0x483CE0, SpriteSheetsEnd: 0x414394),
        _ => null,
    };

    /// <summary>
    /// The tables of a built ROM, from the linker map next to it (medabots_rokusho.map): after an edit the regions can
    /// grow and everything after them moves; the game finds its tables by symbol, so the reader must too.
    /// </summary>
    public static AreaTables FromLinkerMap(string mapFile, AreaTables original)
    {
        var symbols = new Dictionary<string, int>();
        foreach (var line in File.ReadLines(mapFile))
        {
            var parts = line.Split(' ', StringSplitOptions.RemoveEmptyEntries);
            if (parts.Length == 2 && parts[0].StartsWith("0x08", StringComparison.Ordinal) && parts[1].StartsWith("gArea", StringComparison.Ordinal))
            {
                symbols[parts[1]] = (int)(Convert.ToInt64(parts[0], 16) - GbaRomBase);
            }
        }

        int S(string name, int fallback) => symbols.GetValueOrDefault(name, fallback);
        return original with
        {
            MapSizes = S("gAreaMapSizes", original.MapSizes), BgTiles = S("gAreaBgTiles", original.BgTiles),
            AnimBgTiles = S("gAreaAnimBgTiles", original.AnimBgTiles), BgTilemaps = S("gAreaBgTilemaps", original.BgTilemaps),
            BgPalettes = S("gAreaBgPalettes", original.BgPalettes), CollisionMaps = S("gAreaCollisionMaps", original.CollisionMaps),
            TileAnims = S("gAreaTileAnims", original.TileAnims), Exits = S("gAreaExits", original.Exits),
            Warps = S("gAreaWarps", original.Warps), SpriteSheetIds = S("gAreaSpriteSheetIds", original.SpriteSheetIds),
            NpcRecords = S("gAreaNpcRecords", original.NpcRecords), Songs = S("gAreaSongs", original.Songs),
            BattleSettings = S("gAreaBattleSettings", original.BattleSettings),
            RandomEncounters = S("gAreaRandomEncounters", original.RandomEncounters), Types = S("gAreaTypes", original.Types),
            TownMapPlace = S("gAreaTownMapPlace", original.TownMapPlace),
        };
    }

    /// <summary>Reads a ROM pointer; -1 for null or outside the ROM.</summary>
    public static int Pointer(ReadOnlySpan<byte> rom, int offset)
    {
        var value = BitConverter.ToUInt32(rom.Slice(offset, 4));
        var target = (long)value - GbaRomBase;
        return value == 0 || target < 0 || target >= rom.Length ? -1 : (int)target;
    }

    /// <summary>
    /// The per-area data tables and where the block of their records ends: right before the table, except the sprite
    /// sheet lists, which come after it (found by the round trip: maps_lift.py cut that last segment to 0 bytes).
    /// </summary>
    public IReadOnlyList<(AreaDataKind Kind, int Table, int BlockEnd)> DataTables =>
    [
        (AreaDataKind.Collision, CollisionMaps, CollisionMaps), (AreaDataKind.TileAnim, TileAnims, TileAnims),
        (AreaDataKind.Exits, Exits, Exits), (AreaDataKind.Warps, Warps, Warps),
        (AreaDataKind.SpriteSheets, SpriteSheetIds, SpriteSheetsEnd), (AreaDataKind.Npcs, NpcRecords, NpcRecords),
    ];
}

public enum AreaDataKind { Collision, TileAnim, Exits, Warps, SpriteSheets, Npcs }
