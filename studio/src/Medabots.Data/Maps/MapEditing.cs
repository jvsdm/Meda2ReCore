using Medabots.Data.Rom;

namespace Medabots.Data.Maps;

/// <summary>An object as the maps draw it: front (layer 1) and middle (layer 2) cells, 0 = not part of it.</summary>
public sealed record MapObject(int Width, int Height, uint[] Front, uint[] Middle, string SourceMap, int Uses);

/// <summary>A copy of everything an edit can touch in one area, for undo.</summary>
public sealed record AreaSnapshot(
    Dictionary<string, byte[]> Layers, Dictionary<int, Dictionary<AreaDataKind, int>> Owners,
    Dictionary<int, (byte[]? Collision, List<Warp>? Warps, List<AreaExit>? Exits, List<Npc>? Npcs, byte[]? Sheets, int[]? Wide)> Records);

public static class MapEditing
{
    /// <summary>
    /// The objects of every map drawn with this tileset and palette: groups of 4-connected cells with a tile on layer 1
    /// or 2 (house, tree, bench…), duplicates once, most used first.
    /// </summary>
    public static List<MapObject> Objects(AreaSet set, Area like)
    {
        var found = new Dictionary<string, MapObject>();
        if (like.IsFree)
        {
            return [];   // the object palette reads GBA layers
        }

        foreach (var area in set.Areas.Where(a => !a.IsFree && a.Tiles == like.Tiles && a.Palette == like.Palette))
        {
            if (area.Tilemaps[0] is not { } f || area.Tilemaps[1] is not { } m)
            {
                continue;
            }

            var front = MapLayer.Parse(set.GfxData[f]);
            var middle = MapLayer.Parse(set.GfxData[m]);
            foreach (var o in Cut(front, middle, area.Name))
            {
                var key = $"{o.Width}x{o.Height}:{string.Join(',', o.Front)}|{string.Join(',', o.Middle)}";
                found[key] = found.TryGetValue(key, out var seen) ? seen with { Uses = seen.Uses + 1 } : o;
            }
        }

        return found.Values.OrderByDescending(o => o.Uses).ThenByDescending(o => o.Width * o.Height).ToList();
    }

    private static bool Used(uint cell) => (cell & 0x3FF) != 0;

    private static IEnumerable<MapObject> Cut(MapLayer front, MapLayer middle, string source)
    {
        int w = Math.Min(front.Width, middle.Width), h = Math.Min(front.Height, middle.Height);
        var seen = new bool[w * h];
        bool Cell(int x, int y) => Used(front.Cells[y * front.Width + x]) || Used(middle.Cells[y * middle.Width + x]);
        for (var start = 0; start < w * h; start++)
        {
            if (seen[start] || !Cell(start % w, start / w))
            {
                continue;
            }

            var cells = new List<(int X, int Y)>();
            var queue = new Queue<(int X, int Y)>();
            queue.Enqueue((start % w, start / w));
            seen[start] = true;
            while (queue.Count > 0)
            {
                var (x, y) = queue.Dequeue();
                cells.Add((x, y));
                foreach (var (nx, ny) in new[] { (x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1) })
                {
                    if (nx >= 0 && ny >= 0 && nx < w && ny < h && !seen[ny * w + nx] && Cell(nx, ny))
                    {
                        seen[ny * w + nx] = true;
                        queue.Enqueue((nx, ny));
                    }
                }
            }

            int x0 = cells.Min(c => c.X), y0 = cells.Min(c => c.Y);
            int ow = cells.Max(c => c.X) - x0 + 1, oh = cells.Max(c => c.Y) - y0 + 1;
            var fo = new uint[ow * oh];
            var mo = new uint[ow * oh];
            foreach (var (x, y) in cells)
            {
                var fc = front.Cells[y * front.Width + x];
                var mc = middle.Cells[y * middle.Width + x];
                fo[(y - y0) * ow + x - x0] = Used(fc) ? fc : 0u;
                mo[(y - y0) * ow + x - x0] = Used(mc) ? mc : 0u;
            }

            yield return new MapObject(ow, oh, fo, mo, source, 1);
        }
    }

    /// <summary>
    /// The area stops borrowing <paramref name="kind"/> from another map: it gets its own copy (the generator puts data
    /// the game did not have at the end of its region). No-op when it already owns it.
    /// </summary>
    public static void TakeOwnership(AreaSet set, Area area, AreaDataKind kind)
    {
        if (!area.Owners.TryGetValue(kind, out var owner) || owner == area.Id)
        {
            area.Owners[kind] = area.Id;
            return;
        }

        var o = set.Areas[owner];
        switch (kind)
        {
            case AreaDataKind.Collision:
                area.Collision = (byte[])o.Collision!.Clone();
                area.CollisionTail = [];
                break;
            case AreaDataKind.Warps:
                area.Warps = [.. o.Warps!];
                area.WarpsTail = [0xFF];
                break;
            case AreaDataKind.Exits:
                area.Exits = [.. o.Exits!];
                area.ExitsTail = [0xFF, 0, 0, 0];
                break;
            case AreaDataKind.Npcs:
                area.Npcs = [.. o.Npcs!];
                area.NpcsTail = [0xFF, 0, 0, 0, 0, 0, 0, 0];
                break;
            case AreaDataKind.SpriteSheets:
                area.SpriteSheets = (byte[]?)o.SpriteSheets?.Clone();
                area.WideSheets = (int[]?)o.WideSheets?.Clone();
                break;
            case AreaDataKind.TileAnim:
                area.TileAnim = (byte[]?)o.TileAnim?.Clone();
                break;
        }

        area.Owners[kind] = area.Id;
    }

    /// <summary>The sheet slots a map has room for (the field's 14 sheet slots in VRAM; an NPC names 0-15).</summary>
    public const int MaxSheetSlots = 14;

    /// <summary>
    /// The slots of a map's sheet list as codes: a byte of the game (0 the player's form, 1-0xBF a sheet, 0xC0+ codes)
    /// or <see cref="WideCode"/> + sheet for a {"sheet": N} slot (Meda2 ReCore).
    /// </summary>
    public static List<int> SheetSlots(Area owner)
    {
        var raw = owner.SpriteSheets ?? [];
        var list = new List<int>();
        for (var i = 0; i < raw.Length && raw[i] != 0xFF; i++)
        {
            list.Add(owner.WideSheets is { } w && i < w.Length && w[i] >= 0 ? WideCode + w[i] : raw[i]);
        }

        return list;
    }

    public const int WideCode = 0x10000;

    /// <summary>
    /// The slot of <paramref name="area"/>'s sheet list that shows <paramref name="sheet"/>: the one there, or a new
    /// last slot (the byte itself for sheets 1-191; {"sheet": N} for any other, Meda2 ReCore only). The area takes the
    /// list as its own. Throws when the list is full.
    /// </summary>
    public static int UseSheet(AreaSet set, Area area, int sheet, bool wideAllowed)
    {
        if (sheet is < 0 or > 65534 or 0xFF)
        {
            throw new ArgumentOutOfRangeException(nameof(sheet), "A sheet is 0-65534, but 255 (it ends the list).");
        }

        var owner = area.Owners.TryGetValue(AreaDataKind.SpriteSheets, out var o) ? set.Areas[o] : area;
        var slots = SheetSlots(owner);
        var code = sheet is >= 1 and <= 0xBF ? sheet : WideCode + sheet;
        var at = slots.IndexOf(code);
        if (at < 0 && code < WideCode)
        {
            at = slots.IndexOf(WideCode + sheet);
        }

        if (at >= 0)
        {
            return at;
        }

        if (code >= WideCode && !wideAllowed)
        {
            throw new InvalidOperationException($"Sheet {sheet}: the GBA's list reaches sheets 1-191 only.");
        }

        if (slots.Count >= MaxSheetSlots)
        {
            throw new InvalidOperationException($"This map uses {MaxSheetSlots} sheets already, the most the field loads.");
        }

        TakeOwnership(set, area, AreaDataKind.SpriteSheets);
        slots.Add(code);
        area.SpriteSheets = [.. slots.Select(c => (byte)(c >= WideCode ? 1 : c)), 0xFF];
        area.WideSheets = slots.Any(c => c >= WideCode) ? [.. slots.Select(c => c >= WideCode ? c - WideCode : -1)] : null;
        return slots.Count - 1;
    }

    /// <summary>The biggest map, in 16-px tiles a side (Meda2 ReCore, a free tileset's: as RPG Maker's 256).</summary>
    public const int MaxTiles16 = 256;

    /// <summary>The GBA's BG screen: 64 cells of 8 px (512 px) a side, the most GBA graphics draw.</summary>
    public const int GbaMaxCells = 64;

    /// <summary>
    /// A new map (id after the last): the tileset, palette and tile animation of <paramref name="like"/>, three empty layers
    /// of the given size (16 px tiles), the ground optionally filled, walkable collision, no events. Its layers are new
    /// graphics (At = -1): the generator puts them at the end of the area region. <paramref name="slot"/>: an id to fill
    /// instead, or one past the last (a mod of the native port fills the free ids; its ids go to
    /// <paramref name="maxId"/>, the GBA's engine keeps the id in a byte).
    /// </summary>
    public static Area NewArea(AreaSet set, Area like, string title, int width16, int height16, uint groundFill, int? slot = null,
        int maxId = 254)
    {
        var id = slot ?? set.Areas.Count;
        if (id > maxId)
        {
            throw new InvalidOperationException($"Map ids go to {maxId}: {maxId + 1} maps at most.");
        }

        var (w, h) = (width16 * 2, height16 * 2);
        if (width16 < 1 || height16 < 1 || width16 > MaxTiles16 || height16 > MaxTiles16)
        {
            throw new InvalidOperationException($"A map is 1-{MaxTiles16} tiles of 16 px a side.");
        }

        if (!like.IsFree && (w > GbaMaxCells || h > GbaMaxCells))
        {
            throw new InvalidOperationException($"A map past {GbaMaxCells / 2} tiles of 16 px (512 px) a side needs a tileset in free colours: " +
                                                "open a map of this tileset and use Free colours first.");
        }

        var tileCount = !like.IsFree && like.Tilemaps[0] is { } t0 ? MapLayer.Parse(set.GfxData[t0]).TileCount : 0;
        var area = new Area
        {
            Id = id, Title = title, Width = w, Height = h, Song = like.Song, Type = like.Type,
            TownMapPlace = like.TownMapPlace, BattleSettings = (byte[])like.BattleSettings.Clone(), EncounterGroups = new byte[4],
            Tiles = like.Tiles, AnimTiles = like.AnimTiles, Palette = like.Palette,
            FreeTileset = like.FreeTileset, Backdrop = like.Backdrop, FreeAnimations = like.FreeAnimations.Select(a => (int[])a.Clone()).ToList(),
        };
        // a map smaller than the screen sits centred in a wider layer, as the game's rooms (MapRenderer.Origin)
        var (lw, lh) = (w < 30 ? 30 : w, h < 20 ? 30 : h);
        var (ox, oy) = MapRenderer.Origin(new Area { Width = w, Height = h }, lw, lh);
        for (var l = 0; l < 3; l++)
        {
            var name = $"tilemap_new_{id:D3}_{l}";
            var cells = new uint[lw * lh];
            if (l == 2 && groundFill != 0)
            {
                for (var y = 0; y < h; y++)
                {
                    Array.Fill(cells, groundFill, (y + oy) * lw + ox, w);
                }
            }

            if (like.IsFree)
            {
                set.GfxData[name] = FreeLayer.New(lw, lh, cells);   // its own cells: tile + 1, flips; no 0x80 base
                set.Gfx.Add(new GfxBlob(name, "tm32", -1, 0));
            }
            else
            {
                set.GfxData[name] = new MapLayer(lw, lh, tileCount, 0, cells).Serialize();
                set.Gfx.Add(new GfxBlob(name, "tilemap", -1, 0));
            }

            area.Tilemaps[l] = name;
        }

        area.Collision = new byte[width16 * height16];
        area.Warps = [];
        area.WarpsTail = [0xFF];
        area.Exits = [];
        area.ExitsTail = [0xFF, 0, 0, 0];
        area.Npcs = [];
        area.NpcsTail = [0xFF, 0, 0, 0, 0, 0, 0, 0];
        area.SpriteSheets = [0x00, 0xFF];   // sheet 0 first: the player (without it the game draws only the shadow)
        foreach (var kind in new[] { AreaDataKind.Collision, AreaDataKind.Warps, AreaDataKind.Exits, AreaDataKind.Npcs, AreaDataKind.SpriteSheets })
        {
            area.Owners[kind] = id;
        }

        if (like.Owners.TryGetValue(AreaDataKind.TileAnim, out var anim))
        {
            area.Owners[AreaDataKind.TileAnim] = anim;   // the animation table of its tileset
        }

        if (slot is { } at && at < set.Areas.Count)
        {
            set.Areas[at] = area;
        }
        else
        {
            while (set.Areas.Count < id)   // ids skipped: empty areas
            {
                set.Areas.Add(new Area { Id = set.Areas.Count });
            }

            set.Areas.Add(area);
        }

        return area;
    }

    /// <summary>
    /// What the ground layers of every map with this tileset allow (cell beside cell, cell above cell) and how often each
    /// cell is used: the auto-border brush keeps the painted ground consistent with these.
    /// </summary>
    public sealed record GroundRules(HashSet<(uint, uint)> Horizontal, HashSet<(uint, uint)> Vertical, Dictionary<uint, int> Uses);

    public static GroundRules Ground(AreaSet set, Area like)
    {
        var rules = new GroundRules([], [], []);
        if (like.IsFree)
        {
            return rules;   // the borders are learnt from GBA layers
        }

        foreach (var area in set.Areas.Where(a => !a.IsFree && a.Tiles == like.Tiles && a.Palette == like.Palette && a.Tilemaps[2] is not null))
        {
            var g = MapLayer.Parse(set.GfxData[area.Tilemaps[2]!]);
            for (var y = 0; y < g.Height; y++)
            {
                for (var x = 0; x < g.Width; x++)
                {
                    var c = g.Cells[y * g.Width + x];
                    rules.Uses[c] = rules.Uses.GetValueOrDefault(c) + 1;
                    if (x + 1 < g.Width)
                    {
                        rules.Horizontal.Add((c, g.Cells[y * g.Width + x + 1]));
                    }

                    if (y + 1 < g.Height)
                    {
                        rules.Vertical.Add((c, g.Cells[(y + 1) * g.Width + x]));
                    }
                }
            }
        }

        return rules;
    }

    /// <summary>
    /// After painting the ground. In the tileset's maps the edge of a road (the curb) belongs to the road itself, so
    /// the painted cells may become any cell of the painted one's family (itself and the cells seen right next to it),
    /// and the cells around (up to <paramref name="radius"/> away) any ground cell. Each pass gives every cell the
    /// candidate that agrees with the most neighbours (pairs seen in the maps), preferring the painted cell inside the
    /// painted area and the most used one outside. Returns how many cells changed.
    /// </summary>
    public static int FixBorders(byte[] layerBlob, IReadOnlyCollection<(int X, int Y)> painted, GroundRules rules, int radius = 1)
    {
        var layer = MapLayer.Parse(layerBlob);
        int w = layer.Width, h = layer.Height;
        uint Get(int x, int y) => layer.Cells[y * w + x];
        int Score(int x, int y, uint c) =>
            (x == 0 || rules.Horizontal.Contains((Get(x - 1, y), c)) ? 1 : 0) + (x == w - 1 || rules.Horizontal.Contains((c, Get(x + 1, y))) ? 1 : 0) +
            (y == 0 || rules.Vertical.Contains((Get(x, y - 1), c)) ? 1 : 0) + (y == h - 1 || rules.Vertical.Contains((c, Get(x, y + 1))) ? 1 : 0);

        var paintedSet = painted.ToHashSet();
        var paintedTiles = painted.Select(p => Get(p.X, p.Y)).ToHashSet();
        var family = new HashSet<uint>(paintedTiles);
        foreach (var (a, b) in rules.Horizontal.Concat(rules.Vertical))
        {
            if (paintedTiles.Contains(a))
            {
                family.Add(b);
            }

            if (paintedTiles.Contains(b))
            {
                family.Add(a);
            }
        }

        var byUse = rules.Uses.OrderByDescending(u => u.Value).Select(u => u.Key).ToList();
        var familyByUse = byUse.Where(family.Contains).ToList();
        var region = new List<(int X, int Y)>();
        var seen = new HashSet<(int, int)>();
        foreach (var (px, py) in painted)
        {
            for (var y = Math.Max(0, py - radius); y <= Math.Min(h - 1, py + radius); y++)
            {
                for (var x = Math.Max(0, px - radius); x <= Math.Min(w - 1, px + radius); x++)
                {
                    if (seen.Add((x, y)))
                    {
                        region.Add((x, y));
                    }
                }
            }
        }

        var original = layer.Cells.ToArray();
        for (var pass = 0; pass < 6; pass++)
        {
            var any = false;
            foreach (var (x, y) in region)
            {
                var cur = Get(x, y);
                var curScore = Score(x, y, cur);
                if (curScore == 4)
                {
                    continue;
                }

                var inside = paintedSet.Contains((x, y));
                var (best, bestScore) = (cur, curScore);
                foreach (var c in inside ? familyByUse : byUse)
                {
                    var sc = Score(x, y, c);
                    if (sc > bestScore)
                    {
                        (best, bestScore) = (c, sc);
                        if (sc == 4)
                        {
                            break;
                        }
                    }
                }

                if (best != cur)
                {
                    layer.Cells[y * w + x] = best;
                    any = true;
                }
            }

            if (!any)
            {
                break;
            }
        }

        var changed = layer.Cells.Where((c, k) => c != original[k]).Count();
        if (changed > 0)
        {
            var bytes = layer.Serialize();
            Array.Copy(bytes, layerBlob, Math.Min(bytes.Length, layerBlob.Length));
        }

        return changed;
    }

    public static AreaSnapshot Snapshot(AreaSet set, Area area)
    {
        var layers = area.Tilemaps.Where(n => n is not null).Distinct().ToDictionary(n => n!, n => (byte[])set.GfxData[n!].Clone());
        var ids = new HashSet<int> { area.Id };
        foreach (var o in area.Owners.Values)
        {
            ids.Add(o);
        }

        return new AreaSnapshot(layers,
            ids.ToDictionary(i => i, i => new Dictionary<AreaDataKind, int>(set.Areas[i].Owners)),
            ids.ToDictionary(i => i, i =>
            {
                var a = set.Areas[i];
                return ((byte[]?)a.Collision?.Clone(), a.Warps?.ToList(), a.Exits?.ToList(), a.Npcs?.ToList(),
                    (byte[]?)a.SpriteSheets?.Clone(), (int[]?)a.WideSheets?.Clone());
            }));
    }

    public static void Restore(AreaSet set, AreaSnapshot s)
    {
        foreach (var (name, blob) in s.Layers)
        {
            set.GfxData[name] = (byte[])blob.Clone();
        }

        foreach (var (id, owners) in s.Owners)
        {
            var a = set.Areas[id];
            a.Owners.Clear();
            foreach (var (k, v) in owners)
            {
                a.Owners[k] = v;
            }
        }

        foreach (var (id, r) in s.Records)
        {
            var a = set.Areas[id];
            a.Collision = (byte[]?)r.Collision?.Clone();
            a.Warps = r.Warps?.ToList();
            a.Exits = r.Exits?.ToList();
            a.Npcs = r.Npcs?.ToList();
            a.SpriteSheets = (byte[]?)r.Sheets?.Clone();
            a.WideSheets = (int[]?)r.Wide?.Clone();
        }
    }

    public static bool Same(AreaSnapshot a, AreaSnapshot b) =>
        a.Layers.All(kv => b.Layers.TryGetValue(kv.Key, out var o) && o.AsSpan().SequenceEqual(kv.Value)) &&
        a.Owners.All(kv => b.Owners.TryGetValue(kv.Key, out var o) && o.Count == kv.Value.Count && !o.Except(kv.Value).Any()) &&
        a.Records.All(kv => b.Records.TryGetValue(kv.Key, out var o) &&
                            (o.Collision ?? []).AsSpan().SequenceEqual(kv.Value.Collision ?? []) &&
                            (o.Warps ?? []).SequenceEqual(kv.Value.Warps ?? []) &&
                            (o.Exits ?? []).SequenceEqual(kv.Value.Exits ?? []) &&
                            (o.Npcs ?? []).SequenceEqual(kv.Value.Npcs ?? []) &&
                            (o.Sheets ?? []).AsSpan().SequenceEqual(kv.Value.Sheets ?? []) &&
                            (o.Wide ?? []).AsSpan().SequenceEqual(kv.Value.Wide ?? []));
}
