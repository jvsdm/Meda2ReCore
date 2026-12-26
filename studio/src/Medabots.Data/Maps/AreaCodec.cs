using Medabots.Data.Gba;
using Medabots.Data.Rom;

namespace Medabots.Data.Maps;

/// <summary>
/// ROM ⇄ <see cref="AreaSet"/>. Extraction follows the segmenting of Medabots/tools/maps_lift.py (ours): every pointed
/// record block runs from its address to the next pointed address (or to its table); the first area that points at it
/// owns it. <see cref="Serialize"/> gives back the bytes of a segment or a graphics blob.
/// </summary>
public static class AreaCodec
{
    public static AreaSet Extract(ReadOnlySpan<byte> rom, BaseGame game)
    {
        var t = AreaTables.For(game) ?? throw new NotSupportedException($"No area tables for {game.Id} yet.");
        var set = new AreaSet { BaseGameId = game.Id };
        for (var i = 0; i < t.AreaCount; i++)
        {
            set.Areas.Add(new Area
            {
                Id = i,
                Width = rom[t.MapSizes + i * 2],
                Height = rom[t.MapSizes + i * 2 + 1],
                Song = rom[t.Songs + i],
                Type = rom[t.Types + i],
                TownMapPlace = rom[t.TownMapPlace + i],
                BattleSettings = rom.Slice(t.BattleSettings + i * 8, 8).ToArray(),
                EncounterGroups = rom.Slice(t.RandomEncounters + i * 4, 4).ToArray(),
            });
        }

        foreach (var (kind, table, blockEnd) in t.DataTables)
        {
            var pointers = new int[t.AreaCount];
            for (var i = 0; i < t.AreaCount; i++)
            {
                pointers[i] = AreaTables.Pointer(rom, table + i * 4);
            }

            var targets = pointers.Where(p => p >= 0).Distinct().Order().ToArray();
            for (var k = 0; k < targets.Length; k++)
            {
                var at = targets[k];
                var end = k + 1 < targets.Length ? targets[k + 1] : blockEnd;
                var owner = Array.IndexOf(pointers, at);
                set.Segments.Add(new AreaSegment(kind, at, end - at, owner));
                Decode(set.Areas[owner], kind, rom[at..end]);
            }

            for (var i = 0; i < t.AreaCount; i++)
            {
                if (pointers[i] >= 0)
                {
                    set.Areas[i].Owners[kind] = Array.IndexOf(pointers, pointers[i]);
                }
            }
        }

        for (var i = 0; i < t.AreaCount; i++)
        {
            var area = set.Areas[i];
            area.Tiles = Blob(rom, set, "tiles", AreaTables.Pointer(rom, t.BgTiles + i * 4));
            area.AnimTiles = Blob(rom, set, "animtiles", AreaTables.Pointer(rom, t.AnimBgTiles + i * 4));
            for (var l = 0; l < 3; l++)
            {
                area.Tilemaps[l] = Blob(rom, set, "tilemap", AreaTables.Pointer(rom, t.BgTilemaps + i * 12 + l * 4));
            }

            area.Palette = Blob(rom, set, "palette", AreaTables.Pointer(rom, t.BgPalettes + i * 4));
        }

        return set;
    }

    /// <summary>
    /// Reads an edited ROM (data may have moved to the end of its region): each area's records are read from its
    /// pointer up to the terminator, the collision by the map size. For comparing (mbtool diff-areas), not for projects.
    /// </summary>
    public static AreaSet ExtractLoose(ReadOnlySpan<byte> rom, BaseGame game, AreaTables? tables = null)
    {
        var t = tables ?? AreaTables.For(game) ?? throw new NotSupportedException($"No area tables for {game.Id} yet.");
        var set = new AreaSet { BaseGameId = game.Id };
        for (var i = 0; i < t.AreaCount; i++)
        {
            var area = new Area
            {
                Id = i, Width = rom[t.MapSizes + i * 2], Height = rom[t.MapSizes + i * 2 + 1], Song = rom[t.Songs + i],
                Type = rom[t.Types + i], TownMapPlace = rom[t.TownMapPlace + i],
            };
            set.Areas.Add(area);
            foreach (var (kind, table, _) in t.DataTables)
            {
                var at = AreaTables.Pointer(rom, table + i * 4);
                if (at < 0)
                {
                    continue;
                }

                area.Owners[kind] = i;
                var seg = rom[at..Math.Min(rom.Length, at + 0x1000)];
                switch (kind)
                {
                    case AreaDataKind.Collision:
                        area.Collision = seg[..(area.Width / 2 * (area.Height / 2))].ToArray();
                        break;
                    case AreaDataKind.Warps:
                        area.Warps = Records(seg, 8, Warp.From, out _);
                        break;
                    case AreaDataKind.Exits:
                        area.Exits = Records(seg, 4, AreaExit.From, out _);
                        break;
                    case AreaDataKind.Npcs:
                        area.Npcs = Records(seg, 8, Npc.From, out _);
                        break;
                }
            }

            area.Tiles = Blob(rom, set, "tiles", AreaTables.Pointer(rom, t.BgTiles + i * 4));
            area.AnimTiles = Blob(rom, set, "animtiles", AreaTables.Pointer(rom, t.AnimBgTiles + i * 4));
            for (var l = 0; l < 3; l++)
            {
                area.Tilemaps[l] = Blob(rom, set, "tilemap", AreaTables.Pointer(rom, t.BgTilemaps + i * 12 + l * 4));
            }

            area.Palette = Blob(rom, set, "palette", AreaTables.Pointer(rom, t.BgPalettes + i * 4));
        }

        return set;
    }

    private static string? Blob(ReadOnlySpan<byte> rom, AreaSet set, string kind, int at)
    {
        if (at < 0)
        {
            return null;
        }

        var name = $"{kind}_{at:X6}";
        if (set.GfxData.ContainsKey(name))
        {
            return name;
        }

        if (kind == "palette")
        {
            set.GfxData[name] = rom.Slice(at, AreaTables.PaletteColours * 2).ToArray();
            set.Gfx.Add(new GfxBlob(name, kind, at, AreaTables.PaletteColours * 2));
        }
        else
        {
            set.GfxData[name] = Lz77.Decompress(rom, at, out var consumed);
            set.Gfx.Add(new GfxBlob(name, kind, at, consumed));
        }

        return name;
    }

    private static void Decode(Area area, AreaDataKind kind, ReadOnlySpan<byte> seg)
    {
        switch (kind)
        {
            case AreaDataKind.Collision:
                var cells = area.Width / 2 * (area.Height / 2);
                area.Collision = seg[..Math.Min(cells, seg.Length)].ToArray();
                area.CollisionTail = seg[Math.Min(cells, seg.Length)..].ToArray();
                break;
            case AreaDataKind.Warps:
                area.Warps = Records(seg, 8, Warp.From, out var wt);
                area.WarpsTail = wt;
                break;
            case AreaDataKind.Exits:
                area.Exits = Records(seg, 4, AreaExit.From, out var et);
                area.ExitsTail = et;
                break;
            case AreaDataKind.Npcs:
                area.Npcs = Records(seg, 8, Npc.From, out var nt);
                area.NpcsTail = nt;
                break;
            case AreaDataKind.TileAnim:
                area.TileAnim = seg.ToArray();
                break;
            case AreaDataKind.SpriteSheets:
                area.SpriteSheets = seg.ToArray();
                break;
        }
    }

    private delegate T RecordReader<out T>(ReadOnlySpan<byte> r);

    /// <summary>Records of <paramref name="size"/> bytes up to the first that starts with 0xFF; the rest is the tail.</summary>
    private static List<T> Records<T>(ReadOnlySpan<byte> seg, int size, RecordReader<T> read, out byte[] tail)
    {
        var list = new List<T>();
        var i = 0;
        while (i + size <= seg.Length && seg[i] != 0xFF)
        {
            list.Add(read(seg.Slice(i, size)));
            i += size;
        }

        tail = seg[i..].ToArray();
        return list;
    }

    /// <summary>The bytes of a record segment, rebuilt from its owner area.</summary>
    public static byte[] Serialize(Area owner, AreaDataKind kind) => kind switch
    {
        AreaDataKind.Collision => [.. owner.Collision ?? [], .. owner.CollisionTail],
        AreaDataKind.Warps => [.. (owner.Warps ?? []).SelectMany(w => w.ToBytes()), .. owner.WarpsTail],
        AreaDataKind.Exits => [.. (owner.Exits ?? []).SelectMany(e => e.ToBytes()), .. owner.ExitsTail],
        AreaDataKind.Npcs => [.. (owner.Npcs ?? []).SelectMany(n => n.ToBytes()), .. owner.NpcsTail],
        AreaDataKind.TileAnim => owner.TileAnim ?? [],
        AreaDataKind.SpriteSheets => owner.SpriteSheets ?? [],
        _ => throw new ArgumentOutOfRangeException(nameof(kind)),
    };

    /// <summary>The bytes of a graphics blob as it goes into the ROM (compressed, or the raw palette).</summary>
    public static byte[] SerializeGfx(GfxBlob blob, byte[] data) =>
        blob.Kind == "palette" ? data : Lz77.Compress(data, pad: false);
}
