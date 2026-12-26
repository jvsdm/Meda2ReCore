using System.Security.Cryptography;
using System.Text.Json;
using System.Text.Json.Nodes;
using Medabots.Data.Formats;
using Medabots.Data.Gba;
using Medabots.Data.Maps;
using Medabots.Data.Rom;

namespace Medabots.Data.Project;

/// <summary>
/// The areas of a project on disk, pret style (ARQUITETURA.md, A3):
/// <code>
/// graphics/tilesets/&lt;tiles_XXXXXX | animtiles_XXXXXX&gt;/tiles.png   indexed PNG, 16 tiles per row (+ tiles.json: count)
/// graphics/palettes/&lt;palette_XXXXXX&gt;/00.pal … 12.pal               JASC, one per bank
/// data/layers/&lt;tilemap_XXXXXX&gt;.bin + .json                        u16 per cell + the layer header
/// data/maps/MAP_AREA_NNN/map.json (+ collision.bin)                  area values, graphics by name, records
/// rom_layout.json                                                    where each piece sat in the base ROM
/// .mbcache/original/&lt;sha1&gt;.bin                                     original bytes of pieces the formats normalise
/// </code>
/// JSON goes through JsonNode (no reflection), so the trimmed mbtool keeps working.
/// </summary>
public static class ProjectMaps
{
    private static readonly JsonSerializerOptions Indented = new() { WriteIndented = true };

    public static void Write(AreaSet set, string root)
    {
        var cache = new OriginalCache(root);
        var paletteOfTiles = new Dictionary<string, string>();      // tileset → a palette it is drawn with (for the PNG)
        foreach (var a in set.Areas)
        {
            foreach (var t in new[] { a.Tiles, a.AnimTiles })
            {
                if (t is not null && a.Palette is not null)
                {
                    paletteOfTiles.TryAdd(t, a.Palette);
                }
            }
        }

        foreach (var blob in set.Gfx)
        {
            var data = set.GfxData[blob.Name];
            switch (blob.Kind)
            {
                case "tiles" or "animtiles":
                    WriteTiles(root, blob.Name, data, paletteOfTiles.TryGetValue(blob.Name, out var p) ? set.GfxData[p] : null);
                    break;
                case "palette":
                    var dir = Dir(root, "graphics", "palettes", blob.Name);
                    var colours = GbaColor.ReadPalette(data, AreaTables.PaletteColours);
                    for (var b = 0; b < AreaTables.PaletteColours / 16; b++)
                    {
                        File.WriteAllText(Path.Combine(dir, $"{b:D2}.pal"), JascPalette.Write(colours.Skip(b * 16).Take(16).ToArray()));
                    }

                    cache.Remember(PaletteCanonical(data), data);
                    break;
                case "tilemap":
                    var layer = MapLayer.Parse(data);
                    var expected = MapLayer.HeaderBytes + layer.Cells.Length * 2;
                    Dir(root, "data", "layers");
                    File.WriteAllBytes(Path.Combine(root, "data", "layers", blob.Name + ".bin"), layer.CellsBin());
                    WriteJson(Path.Combine(root, "data", "layers", blob.Name + ".json"), new JsonObject
                    {
                        ["width"] = layer.Width, ["height"] = layer.Height, ["tile_count"] = layer.TileCount,
                        ["reserved"] = layer.Reserved,
                        ["extra"] = Convert.ToHexStringLower(data.AsSpan(Math.Min(expected, data.Length))),
                    });
                    break;
            }
        }

        foreach (var a in set.Areas)
        {
            WriteArea(set, a, root);
        }

        WriteLayout(set, root);
    }

    /// <summary>rom_layout.json: where each piece sat in the base ROM; pieces the game did not have are "new".</summary>
    public static void WriteLayout(AreaSet set, string root)
    {
        WriteJson(Path.Combine(root, "rom_layout.json"), new JsonObject
        {
            ["base_game"] = set.BaseGameId,
            ["segments"] = new JsonArray(set.Segments.Select(s => (JsonNode)new JsonObject
            {
                ["kind"] = Key(s.Kind), ["at"] = $"0x{s.At:X6}", ["length"] = s.Length, ["owner"] = set.Areas[s.Owner].Name,
            }).ToArray()),
            ["gfx"] = new JsonArray(set.Gfx.Select(g => (JsonNode)new JsonObject
            {
                ["name"] = g.Name, ["kind"] = g.Kind, ["at"] = g.At < 0 ? "new" : $"0x{g.At:X6}", ["length"] = g.Length,
            }).ToArray()),
        });
    }

    /// <summary>Writes one area: data/maps/&lt;name&gt;/map.json (+ collision.bin when it owns its collision).</summary>
    public static void WriteArea(AreaSet set, Area a, string root)
    {
        var dir = Dir(root, "data", "maps", a.Name);
        var json = new JsonObject
        {
            ["id"] = a.Name, ["name"] = a.Title, ["width"] = a.Width, ["height"] = a.Height, ["song"] = a.Song, ["type"] = a.Type,
            ["town_map_place"] = a.TownMapPlace, ["battle_settings"] = Bytes(a.BattleSettings),
            ["encounter_groups"] = Bytes(a.EncounterGroups),
            ["tiles"] = a.Tiles, ["anim_tiles"] = a.AnimTiles,
            ["layers"] = new JsonArray(a.Tilemaps.Select(t => (JsonNode?)t).ToArray()), ["palette"] = a.Palette,
        };
        var shared = new JsonObject();
        foreach (var (kind, owner) in a.Owners.OrderBy(o => o.Key))
        {
            if (owner != a.Id)
            {
                shared[Key(kind)] = set.Areas[owner].Name;
            }
        }

        json["shared_from"] = shared;
        if (a.Owns(AreaDataKind.Collision))
        {
            File.WriteAllBytes(Path.Combine(dir, "collision.bin"), a.Collision!);
            json["collision_tail"] = Hex(a.CollisionTail);
        }

        if (a.Owns(AreaDataKind.Warps))
        {
            json["warps"] = new JsonArray(a.Warps!.Select(w => (JsonNode)new JsonObject
            {
                ["x"] = w.X, ["y"] = w.Y, ["to_area"] = $"MAP_AREA_{w.ToArea:D3}", ["dir"] = w.Dir,
                ["unused"] = Bytes([w.Unused0, w.Unused1]), ["to_x"] = w.ToX, ["to_y"] = w.ToY,
            }).ToArray());
            json["warps_tail"] = Hex(a.WarpsTail);
        }

        if (a.Owns(AreaDataKind.Exits))
        {
            json["signs"] = new JsonArray(a.Exits!.Select(e => (JsonNode)new JsonObject
            {
                ["x"] = e.X, ["y"] = e.Y, ["mask"] = e.Mask, ["message"] = e.Value,
            }).ToArray());
            json["signs_tail"] = Hex(a.ExitsTail);
        }

        if (a.Owns(AreaDataKind.Npcs))
        {
            json["npcs"] = new JsonArray(a.Npcs!.Select(n => (JsonNode)new JsonObject
            {
                ["x"] = n.X, ["y"] = n.Y, ["kind"] = n.Kind, ["event"] = n.Event, ["anim"] = n.Anim,
                ["load_order"] = n.LoadOrder,
                ["phases"] = new JsonArray(Enumerable.Range(0, 16).Where(b => (n.Phases >> b & 1) != 0).Select(b => (JsonNode)b).ToArray()),
            }).ToArray());
            json["npcs_tail"] = Hex(a.NpcsTail);
        }

        if (a.Owns(AreaDataKind.TileAnim))
        {
            json["tile_anim"] = Hex(a.TileAnim!);
        }

        if (a.Owns(AreaDataKind.SpriteSheets))
        {
            json["sprite_sheets"] = Hex(a.SpriteSheets!);
        }

        WriteJson(Path.Combine(dir, "map.json"), json);
    }

    public static AreaSet Read(string root)
    {
        var cache = new OriginalCache(root);
        var layout = ReadJson(Path.Combine(root, "rom_layout.json"));
        var set = new AreaSet { BaseGameId = (string)layout["base_game"]! };
        foreach (var g in layout["gfx"]!.AsArray())
        {
            var at = (string)g!["at"]!;
            var blob = new GfxBlob((string)g["name"]!, (string)g["kind"]!, at == "new" ? -1 : Convert.ToInt32(at, 16), (int)g["length"]!);
            set.Gfx.Add(blob);
            set.GfxData[blob.Name] = blob.Kind switch
            {
                "tiles" or "animtiles" => ReadTiles(root, blob.Name),
                "palette" => ReadPalette(root, blob.Name, cache),
                _ => ReadLayer(root, blob.Name),
            };
        }

        var mapDirs = Directory.GetDirectories(Path.Combine(root, "data", "maps")).Order().ToArray();
        var byName = new Dictionary<string, int>();
        foreach (var d in mapDirs)
        {
            byName[Path.GetFileName(d)] = byName.Count;
        }

        foreach (var d in mapDirs)
        {
            var j = ReadJson(Path.Combine(d, "map.json"));
            var a = new Area
            {
                Id = byName[(string)j["id"]!],
                Title = (string?)j["name"],
                Width = (byte)(int)j["width"]!, Height = (byte)(int)j["height"]!, Song = (byte)(int)j["song"]!,
                Type = (byte)(int)j["type"]!, TownMapPlace = (byte)(int)j["town_map_place"]!,
                BattleSettings = ToBytes(j["battle_settings"]!), EncounterGroups = ToBytes(j["encounter_groups"]!),
                Tiles = (string?)j["tiles"], AnimTiles = (string?)j["anim_tiles"], Palette = (string?)j["palette"],
                Tilemaps = j["layers"]!.AsArray().Select(n => (string?)n).ToArray(),
            };
            set.Areas.Add(a);
        }

        foreach (var d in mapDirs)
        {
            var j = ReadJson(Path.Combine(d, "map.json"));
            var a = set.Areas[byName[(string)j["id"]!]];
            foreach (var kind in Enum.GetValues<AreaDataKind>())
            {
                if (j["shared_from"]![Key(kind)] is { } from)
                {
                    a.Owners[kind] = byName[(string)from!];
                }
            }

            if (File.Exists(Path.Combine(d, "collision.bin")))
            {
                a.Owners[AreaDataKind.Collision] = a.Id;
                a.Collision = File.ReadAllBytes(Path.Combine(d, "collision.bin"));
                a.CollisionTail = FromHex(j["collision_tail"]);
            }

            if (j["warps"] is JsonArray warps)
            {
                a.Owners[AreaDataKind.Warps] = a.Id;
                a.Warps = warps.Select(w =>
                {
                    var u = ToBytes(w!["unused"]!);
                    return new Warp((byte)(int)w["x"]!, (byte)(int)w["y"]!, (byte)byName[(string)w["to_area"]!], (byte)(int)w["dir"]!,
                        u[0], u[1], (byte)(int)w["to_x"]!, (byte)(int)w["to_y"]!);
                }).ToList();
                a.WarpsTail = FromHex(j["warps_tail"]);
            }

            if (j["signs"] is JsonArray signs)
            {
                a.Owners[AreaDataKind.Exits] = a.Id;
                a.Exits = signs.Select(e => new AreaExit((byte)(int)e!["x"]!, (byte)(int)e["y"]!, (byte)(int)e["mask"]!, (byte)(int)e["message"]!)).ToList();
                a.ExitsTail = FromHex(j["signs_tail"]);
            }

            if (j["npcs"] is JsonArray npcs)
            {
                a.Owners[AreaDataKind.Npcs] = a.Id;
                a.Npcs = npcs.Select(n => new Npc((byte)(int)n!["x"]!, (byte)(int)n["y"]!, (int)n["kind"]!, (int)n["event"]!,
                    (byte)(int)n["anim"]!, (byte)(int)n["load_order"]!,
                    (ushort)n["phases"]!.AsArray().Sum(b => 1 << (int)b!))).ToList();
                a.NpcsTail = FromHex(j["npcs_tail"]);
            }

            if (j["tile_anim"] is { } anim)
            {
                a.Owners[AreaDataKind.TileAnim] = a.Id;
                a.TileAnim = FromHex(anim);
            }

            if (j["sprite_sheets"] is { } sheets)
            {
                a.Owners[AreaDataKind.SpriteSheets] = a.Id;
                a.SpriteSheets = FromHex(sheets);
            }
        }

        foreach (var s in layout["segments"]!.AsArray())
        {
            set.Segments.Add(new AreaSegment(Enum.GetValues<AreaDataKind>().First(k => Key(k) == (string)s!["kind"]!),
                Convert.ToInt32((string)s["at"]!, 16), (int)s["length"]!, byName[(string)s["owner"]!]));
        }

        return set;
    }

    /// <summary>Writes one layer (decompressed engine form: header + cells) back to data/layers/&lt;name&gt;.bin.</summary>
    public static void WriteLayer(string root, string name, byte[] data)
    {
        var layer = MapLayer.Parse(data);
        Dir(root, "data", "layers");
        File.WriteAllBytes(Path.Combine(root, "data", "layers", name + ".bin"), layer.CellsBin());
        var meta = Path.Combine(root, "data", "layers", name + ".json");
        if (!File.Exists(meta))                 // a layer the game did not have (new map)
        {
            WriteJson(meta, new JsonObject
            {
                ["width"] = layer.Width, ["height"] = layer.Height, ["tile_count"] = layer.TileCount,
                ["reserved"] = layer.Reserved, ["extra"] = "",
            });
        }
    }

    // ---- pieces ----

    private static void WriteTiles(string root, string name, byte[] data, byte[]? palette)
    {
        var dir = Dir(root, "graphics", "tilesets", name);
        var colours = palette is not null
            ? GbaColor.ReadPalette(palette, 16)
            : Enumerable.Range(0, 16).Select(i => GbaColor.FromRgb(i * 17, i * 17, i * 17)).ToArray();
        var count = data.Length / Gba4bpp.TileBytes;
        var pixels = Gba4bpp.ToPixels(data, 16, out var w, out var h);
        File.WriteAllBytes(Path.Combine(dir, "tiles.png"), IndexedPng.Write(new IndexedImage(w, h, pixels, colours)));
        WriteJson(Path.Combine(dir, "tiles.json"), new JsonObject
        {
            ["tile_count"] = count, ["extra"] = Convert.ToHexStringLower(data.AsSpan(count * Gba4bpp.TileBytes)),
        });
    }

    private static byte[] ReadTiles(string root, string name)
    {
        var dir = Path.Combine(root, "graphics", "tilesets", name);
        var meta = ReadJson(Path.Combine(dir, "tiles.json"));
        var image = IndexedPng.Read(File.ReadAllBytes(Path.Combine(dir, "tiles.png")));
        return [.. Gba4bpp.FromPixels(image.Pixels, image.Width, (int)meta["tile_count"]!), .. FromHex(meta["extra"])];
    }

    private static byte[] ReadPalette(string root, string name, OriginalCache cache)
    {
        var dir = Path.Combine(root, "graphics", "palettes", name);
        var colours = Enumerable.Range(0, AreaTables.PaletteColours / 16)
            .SelectMany(b => JascPalette.Read(File.ReadAllText(Path.Combine(dir, $"{b:D2}.pal")))).ToArray();
        var canonical = GbaColor.WritePalette(colours);
        return cache.Recall(canonical) ?? canonical;
    }

    private static byte[] ReadLayer(string root, string name)
    {
        var meta = ReadJson(Path.Combine(root, "data", "layers", name + ".json"));
        var layer = MapLayer.FromCellsBin((int)meta["width"]!, (int)meta["height"]!, (int)meta["tile_count"]!,
            (uint)meta["reserved"]!, File.ReadAllBytes(Path.Combine(root, "data", "layers", name + ".bin")));
        return [.. layer.Serialize(), .. FromHex(meta["extra"])];
    }

    /// <summary>A palette as JASC gives it back: bit 15 cleared.</summary>
    private static byte[] PaletteCanonical(byte[] data)
    {
        var copy = (byte[])data.Clone();
        for (var i = 1; i < copy.Length; i += 2)
        {
            copy[i] &= 0x7F;
        }

        return copy;
    }

    public static string Key(AreaDataKind kind) => kind switch
    {
        AreaDataKind.Collision => "collision", AreaDataKind.TileAnim => "tile_anim", AreaDataKind.Exits => "signs",
        AreaDataKind.Warps => "warps", AreaDataKind.SpriteSheets => "sprite_sheets", AreaDataKind.Npcs => "npcs",
        _ => throw new ArgumentOutOfRangeException(nameof(kind)),
    };

    private static string Dir(string root, params string[] parts)
    {
        var d = Path.Combine([root, .. parts]);
        Directory.CreateDirectory(d);
        return d;
    }

    private static JsonArray Bytes(byte[] b) => new(b.Select(x => (JsonNode)x).ToArray());

    private static byte[] ToBytes(JsonNode n) => n.AsArray().Select(x => (byte)(int)x!).ToArray();

    private static string Hex(byte[] b) => Convert.ToHexStringLower(b);

    private static byte[] FromHex(JsonNode? n) => n is null ? [] : Convert.FromHexString((string)n!);

    private static void WriteJson(string path, JsonNode node) => File.WriteAllText(path, node.ToJsonString(Indented) + "\n");

    private static JsonNode ReadJson(string path) => JsonNode.Parse(File.ReadAllText(path))!;
}

/// <summary>
/// Original bytes of pieces a project format normalises (ARQUITETURA.md, A3): keyed by the SHA-1 of the normalised
/// content, so an untouched piece rebuilds byte for byte and an edited one simply misses. Lives in .mbcache/ (not git).
/// </summary>
public sealed class OriginalCache(string root)
{
    private readonly string _dir = Path.Combine(root, ".mbcache", "original");

    public void Remember(byte[] canonical, byte[] original)
    {
        if (canonical.AsSpan().SequenceEqual(original))
        {
            return;
        }

        Directory.CreateDirectory(_dir);
        File.WriteAllBytes(Path.Combine(_dir, Convert.ToHexStringLower(SHA1.HashData(canonical)) + ".bin"), original);
    }

    public byte[]? Recall(byte[] canonical)
    {
        var path = Path.Combine(_dir, Convert.ToHexStringLower(SHA1.HashData(canonical)) + ".bin");
        return File.Exists(path) ? File.ReadAllBytes(path) : null;
    }
}
