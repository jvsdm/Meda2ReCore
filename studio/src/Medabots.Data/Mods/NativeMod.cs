using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;
using Medabots.Data.Formats;
using Medabots.Data.Gba;
using Medabots.Data.Maps;
using Medabots.Data.Rom;

namespace Medabots.Data.Mods;

/// <summary>
/// A mod of Meda2 ReCore (the native port), as the game reads it (Medabots-Native/docs/MODS.md): the mod folder is the
/// project. This class reads and writes its manifest and its maps:
/// <code>
/// manifest.json                       id, name, version, author, api 2, rulesets (key, base, name, start)
/// maps/area_NNN/area.json             size, song, type..., graphics by name, records by owner ("area_NNN")
/// maps/area_NNN/collision.txt (+ .tail)   one character per 16 px tile, a row per line
/// maps/area_NNN/warps|exits|npcs.json     the records and their "tail" (hex), or "hex"
/// maps/area_NNN/sprites|tileanim.json     {"hex": ...}
/// maps/gfx/NAME.lz, maps/gfx/palette_*.pal
/// </code>
/// The areas are loaded into an <see cref="AreaSet"/> over the base game's (from the player's ROM) or over empty areas,
/// so the map editor works on it as on a GBA project. The mod's graphics are named "mod/NAME" in the set.
/// Saving writes only what changed: unchanged files keep their bytes (and the fields other tools put in them).
/// </summary>
public sealed class NativeMod
{
    /// <summary>Area ids a mod can use (NAREAS of the port): the game's 0-191, then new areas 192-65534.</summary>
    public const int MaxAreas = 65535;

    /// <summary>The game's areas (the 2 Core uses all of them).</summary>
    public const int GameAreas = 192;

    public const string GfxPrefix = "mod/";

    /// <summary>Collision values, as collision.txt writes them (the index is the value).</summary>
    public const string CollisionChars = ".#23456789abcdefghijklmnopqrstuvwxyz";

    private static readonly JsonSerializerOptions Indented = new() { WriteIndented = true };

    private static readonly (string Key, AreaDataKind Kind, string File)[] Segments =
    [
        ("collision", AreaDataKind.Collision, "collision.txt"), ("tileanim", AreaDataKind.TileAnim, "tileanim.json"),
        ("exits", AreaDataKind.Exits, "exits.json"), ("warps", AreaDataKind.Warps, "warps.json"),
        ("sprites", AreaDataKind.SpriteSheets, "sprites.json"), ("npcs", AreaDataKind.Npcs, "npcs.json"),
    ];

    public required string Root { get; init; }
    public required JsonObject Manifest { get; init; }
    public required AreaSet Areas { get; init; }

    /// <summary>Areas the mod has (maps/area_NNN): the others are the base game's, untouched.</summary>
    public SortedSet<int> ModAreas { get; } = [];

    /// <summary>area.json as read, so keys the Studio does not edit survive a save.</summary>
    private readonly Dictionary<int, JsonObject> _areaJson = [];

    /// <summary>warps / exits / npcs .json as read (per owner and file), for the fields of each record the Studio does not edit.</summary>
    private readonly Dictionary<(int, string), JsonObject> _segJson = [];

    public string Id => (string?)Manifest["id"] ?? Path.GetFileName(Root);

    public string Name => (string?)Manifest["name"] ?? Id;

    public string MapsDir => Path.Combine(Root, "maps");

    public string GfxDir => Path.Combine(MapsDir, "gfx");

    /// <summary>The first ruleset's key (the one "Play" starts), or null for a mod without rulesets.</summary>
    public string? FirstRuleset => (string?)Manifest["rulesets"]?.AsArray().FirstOrDefault()?["key"];

    /// <summary>The start of a ruleset (area, x, y), when the manifest gives one.</summary>
    public (int Area, int X, int Y)? Start(string ruleset)
    {
        var map = Manifest["rulesets"]?.AsArray().FirstOrDefault(r => (string?)r?["key"] == ruleset)?["start"]?["map"];
        return map is null ? null : ((int)map["area"]!, (int)map["x"]!, (int)map["y"]!);
    }

    /// <summary>The name the Studio gave the area (area.json "name"; the game does not read it).</summary>
    public string? AreaTitle(int id) => _areaJson.TryGetValue(id, out var j) ? (string?)j["name"] : null;

    /// <summary>
    /// An id for a new map: the first the mod does not have and the base game leaves empty (over the 2 Core: 192 and
    /// up, the port's new areas); null when all 65535 are taken. It may be one past the set's last area
    /// (<see cref="MapEditing.NewArea"/> adds it).
    /// </summary>
    public int? FreeAreaId()
    {
        for (var id = 0; id < MaxAreas; id++)
        {
            if (id >= Areas.Areas.Count)
            {
                return id;
            }

            if (!ModAreas.Contains(id) && Areas.Areas[id].Tiles is null)
            {
                return id;
            }
        }

        return null;
    }

    // ---- create ----

    /// <summary>The longest id: the game keeps it as the ruleset's key too (15 characters, docs/MODS.md).</summary>
    public const int MaxIdLength = 15;

    public static bool ValidId(string id) =>
        id.Length is > 0 and <= MaxIdLength && id.All(c => c is >= 'a' and <= 'z' or >= '0' and <= '9' or '_');

    private static string Cut(string s, int n) => s.Length <= n ? s : s[..n];

    /// <summary>
    /// A new mod in an empty folder: the manifest with one ruleset, no maps yet. Its base is "none": the 2 Core's story
    /// and tables without the Expanded's added encounters ("2core" asks for at least one of those in "bots").
    /// </summary>
    public static NativeMod Create(string root, string id, string name, string author, AreaSet? baseSet)
    {
        if (Directory.Exists(root) && Directory.EnumerateFileSystemEntries(root).Any())
        {
            throw new IOException($"The folder is not empty: {root}");
        }

        if (!ValidId(id))
        {
            throw new InvalidDataException($"The mod id is 1 to {MaxIdLength} lower case letters, digits and '_'.");
        }

        Directory.CreateDirectory(root);
        var manifest = new JsonObject
        {
            ["id"] = id, ["name"] = name, ["version"] = "0.1", ["author"] = author, ["api"] = 2,
            ["rulesets"] = new JsonArray(new JsonObject
            {
                ["key"] = id, ["base"] = "none", ["name"] = new JsonObject { ["en-US"] = Cut(name.ToUpperInvariant(), 16) },
                ["description"] = new JsonObject { ["en-US"] = Cut(name, 90) },
            }),
        };
        File.WriteAllText(Path.Combine(root, "manifest.json"), manifest.ToJsonString(Indented) + "\n");
        return Open(root, baseSet);
    }

    // ---- read ----

    /// <summary>
    /// Opens the mod at <paramref name="root"/> over <paramref name="baseSet"/> (the base game's areas, from the player's
    /// ROM; it is changed in place) or, without one, over empty areas.
    /// </summary>
    public static NativeMod Open(string root, AreaSet? baseSet)
    {
        var manifestPath = Path.Combine(root, "manifest.json");
        if (!File.Exists(manifestPath))
        {
            throw new FileNotFoundException("The folder has no manifest.json: it is not a mod of Meda2 ReCore.", manifestPath);
        }

        var manifest = JsonNode.Parse(File.ReadAllText(manifestPath)) as JsonObject
                       ?? throw new InvalidDataException("manifest.json is not a JSON object.");
        var set = baseSet ?? new AreaSet { BaseGameId = "none" };
        Pad(set, GameAreas);
        var mod = new NativeMod { Root = root, Manifest = manifest, Areas = set };
        if (Directory.Exists(mod.MapsDir))
        {
            mod.ReadMaps();
        }

        return mod;
    }

    /// <summary>Empty areas up to <paramref name="count"/> (the ids a mod skips are areas with nothing in them).</summary>
    private static void Pad(AreaSet set, int count)
    {
        while (set.Areas.Count < count)
        {
            set.Areas.Add(new Area { Id = set.Areas.Count });
        }
    }

    /// <summary>The id of an area folder, as the port reads it: area_ and at least three digits, no leading zero past three.</summary>
    public static int? FolderAreaId(string name)
    {
        var digits = name.StartsWith("area_", StringComparison.Ordinal) ? name[5..] : "";
        if (digits.Length < 3 || !digits.All(char.IsAsciiDigit) || (digits.Length > 3 && digits[0] == '0') ||
            !int.TryParse(digits, out var id) || id >= MaxAreas)
        {
            return null;
        }

        return id;
    }

    private void ReadMaps()
    {
        foreach (var dir in Directory.GetDirectories(MapsDir, "area_*").Order(StringComparer.Ordinal))
        {
            if (FolderAreaId(Path.GetFileName(dir)) is { } id && File.Exists(Path.Combine(dir, "area.json")))
            {
                ModAreas.Add(id);
            }
        }

        if (ModAreas.Count > 0)
        {
            Pad(Areas, ModAreas.Max() + 1);
        }

        // first the values and graphics of every area (the collision needs its owner's size), then the records
        foreach (var id in ModAreas)
        {
            var json = ReadJson($"area_{id:D3}/area.json");
            _areaJson[id] = json;
            var area = Areas.Areas[id];
            if (json["size_8px"] is JsonArray size)
            {
                area.Width = (int)size[0]!;
                area.Height = (int)size[1]!;
            }

            area.Song = Byte(json, "song", area.Song);
            area.Type = Byte(json, "type", area.Type);
            area.TownMapPlace = Byte(json, "town_map_place", area.TownMapPlace);
            area.BattleSettings = Bytes(json, "battle_settings", area.BattleSettings);
            area.RandomBattles = RandomBattles.Read(json["encounter_groups"]);
            if (area.RandomBattles is null)
            {
                area.EncounterGroups = Bytes(json, "encounter_groups", area.EncounterGroups);
            }
            if ((string?)json["tileset_png"] is { } freeName)
            {
                // a free tileset: the PNG's tiles and three .tm32 layers, no GBA graphics
                area.FreeTileset = FreeFile(freeName);
                area.Tiles = area.AnimTiles = area.Palette = null;
                area.PaletteBanks = null;
                area.Backdrop = (string?)json["backdrop"] is { Length: 7 } bd ? System.Convert.ToInt32(bd[1..], 16) : 0;
                area.FreeAnimations = json["animations"] is JsonArray an
                    ? an.Select(l => l!.AsArray().Select(t => (int)t!).ToArray()).ToList()
                    : [];
                string[] keys = ["tilemaps", "tilemaps1", "tilemaps2"];
                for (var k = 0; k < 3; k++)
                {
                    area.Tilemaps[k] = (string?)json[keys[k]] is { } n ? Tm32File(n) : null;
                }

                continue;
            }

            area.Tiles = Gfx(json, "tiles", "tiles") ?? area.Tiles;
            area.AnimTiles = Gfx(json, "animtiles", "animtiles") ?? area.AnimTiles;
            area.Palette = Gfx(json, "palette", "palette") ?? area.Palette;
            area.PaletteBanks = json["palette_banks"] is JsonValue pb ? (int)pb : null;
            if (json["tilemaps"] is not null)
            {
                area.Tilemaps[0] = Gfx(json, "tilemaps", "tilemap");
                var more = json["tilemaps_unused"] is JsonArray { Count: 2 } un
                    ? new[] { (string?)un[0], (string?)un[1] }
                    : [(string?)json["tilemaps1"], (string?)json["tilemaps2"]];
                for (var k = 0; k < 2; k++)
                {
                    if (more[k] is { } n)
                    {
                        area.Tilemaps[1 + k] = GfxFile(n, "tilemap");
                    }
                }
            }
        }

        foreach (var id in ModAreas)
        {
            var json = _areaJson[id];
            var area = Areas.Areas[id];
            foreach (var (key, kind, file) in Segments)
            {
                if ((string?)json[key] is not { } ownerName)
                {
                    continue;
                }

                if (!ownerName.StartsWith("area_", StringComparison.Ordinal) || !int.TryParse(ownerName[5..], out var owner) ||
                    !ModAreas.Contains(owner))
                {
                    throw new InvalidDataException($"maps/area_{id:D3}/area.json: \"{key}\" is \"area_NNN\" of the mod, not \"{ownerName}\".");
                }

                area.Owners[kind] = owner;
                if (owner == id)
                {
                    ReadSegment(area, kind, file);
                }
            }
        }
    }

    private JsonObject ReadJson(string rel)
    {
        var text = File.ReadAllText(Path.Combine(MapsDir, rel));
        NoteNewlines(rel, text);
        if (!text.EndsWith('\n'))
        {
            _noNewline.Add(rel.Replace('\\', '/'));
        }

        if (!text.TrimEnd().Contains('\n'))
        {
            _oneLine.Add(rel.Replace('\\', '/'));
        }
        var second = text.Split('\n').Skip(1).FirstOrDefault() ?? "";
        var indent = second.Length - second.TrimStart(' ').Length;
        if (indent is > 0 and <= 8)
        {
            _indent = indent;                   // the mod's own style (the remake's export: 1), kept when the Studio writes
        }

        return JsonNode.Parse(text) as JsonObject ?? throw new InvalidDataException($"maps/{rel} is not a JSON object.");
    }

    private int _indent = 2;

    /// <summary>Files (maps/-relative) whose lines end in CR LF (saved on Windows), written back the same way.</summary>
    private HashSet<string> _crlf = [];

    private void NoteNewlines(string rel, string text)
    {
        if (text.Contains("\r\n", StringComparison.Ordinal))
        {
            _crlf.Add(rel.Replace('\\', '/'));
        }
    }

    /// <summary>Files (maps/-relative) that end without a newline, written back the same way.</summary>
    private HashSet<string> _noNewline = [];

    /// <summary>Files written on one line ({"hex": ...} of the exports), written back the same way.</summary>
    private HashSet<string> _oneLine = [];

    private JsonSerializerOptions Style => new() { WriteIndented = true, IndentSize = _indent };

    private static byte Byte(JsonObject j, string key, byte fallback) => j[key] is { } v ? (byte)(int)v : fallback;

    private static byte[] Bytes(JsonObject j, string key, byte[] fallback) =>
        j[key] is JsonArray a ? a.Select(v => (byte)(int)v!).ToArray() : fallback;

    private string? Gfx(JsonObject j, string key, string kind) => (string?)j[key] is { } n ? GfxFile(n, kind) : null;

    /// <summary>Loads maps/gfx/NAME (.lz, or .pal for a palette) into the set once; returns its name in the set.</summary>
    private string GfxFile(string name, string kind)
    {
        if (name.StartsWith("0x", StringComparison.Ordinal))
        {
            throw new InvalidDataException($"maps: the graphic {name} is an address; a mod names a file of maps/gfx.");
        }

        var key = GfxPrefix + name;
        if (Areas.GfxData.ContainsKey(key))
        {
            return key;
        }

        var palette = name.StartsWith("palette", StringComparison.Ordinal);
        var path = Path.Combine(GfxDir, name + (palette ? ".pal" : ".lz"));
        var raw = File.ReadAllBytes(path);
        Areas.GfxData[key] = palette ? raw : Lz77.Decompress(raw);
        Areas.Gfx.Add(new GfxBlob(key, palette ? "palette" : kind, -1, raw.Length));
        return key;
    }

    /// <summary>maps/gfx/NAME.png, a free tileset, into the set once.</summary>
    private string FreeFile(string name)
    {
        var key = GfxPrefix + name;
        if (!Areas.GfxData.ContainsKey(key))
        {
            var img = RgbaPng.Read(File.ReadAllBytes(Path.Combine(GfxDir, name + ".png")));
            Areas.GfxData[key] = FreeTiles.FromPng(img);
            Areas.FreeColumns[key] = img.Width / 8;
            Areas.Gfx.Add(new GfxBlob(key, "freetiles", -1, 0));
        }

        return key;
    }

    /// <summary>maps/gfx/NAME.tm32, a layer of a free area, into the set once (as it is).</summary>
    private string Tm32File(string name)
    {
        var key = GfxPrefix + name;
        if (!Areas.GfxData.ContainsKey(key))
        {
            var raw = File.ReadAllBytes(Path.Combine(GfxDir, name + ".tm32"));
            if (!FreeLayer.Is(raw))
            {
                throw new InvalidDataException($"maps/gfx/{name}.tm32 is not a .tm32.");
            }

            Areas.GfxData[key] = raw;
            Areas.Gfx.Add(new GfxBlob(key, "tm32", -1, raw.Length));
        }

        return key;
    }

    private void ReadSegment(Area area, AreaDataKind kind, string file)
    {
        var rel = $"area_{area.Id:D3}/{file}";
        if (kind == AreaDataKind.Collision)
        {
            var text = File.ReadAllText(Path.Combine(MapsDir, rel));
            NoteNewlines(rel, text);
            var bytes = new List<byte>();
            foreach (var c in text.Where(c => !char.IsWhiteSpace(c)))
            {
                var v = CollisionChars.IndexOf(c);
                bytes.Add(v >= 0 ? (byte)v : throw new InvalidDataException($"maps/{rel}: '{c}' is not a collision tile."));
            }

            var tailPath = Path.Combine(MapsDir, $"area_{area.Id:D3}/collision.tail");
            area.Collision = [.. bytes];
            area.CollisionTail = File.Exists(tailPath) ? Hex(File.ReadAllText(tailPath).Trim()) : [];
            return;
        }

        var json = ReadJson(rel);
        _segJson[(area.Id, file)] = json;
        var hex = (string?)json["hex"];
        switch (kind)
        {
            case AreaDataKind.TileAnim:
                area.TileAnim = Hex(hex ?? throw new InvalidDataException($"maps/{rel}: needs \"hex\"."));
                return;
            case AreaDataKind.SpriteSheets:
                if (hex is null && json["sprites"] is JsonArray sprites)
                {
                    (area.SpriteSheets, area.WideSheets) = SpriteList(sprites, rel);
                    return;
                }

                area.SpriteSheets = Hex(hex ?? throw new InvalidDataException($"maps/{rel}: needs \"hex\" or \"sprites\"."));
                area.WideSheets = null;
                return;
        }

        if (hex is not null)
        {
            // the records as bytes: decoded as the ROM's (records up to the 0xFF terminator, then the tail)
            DecodeRecords(area, kind, Hex(hex));
            return;
        }

        var list = json[kind switch { AreaDataKind.Warps => "warps", AreaDataKind.Exits => "exits", _ => "npcs" }] as JsonArray
                   ?? throw new InvalidDataException($"maps/{rel}: needs the list or \"hex\".");
        var tail = Hex((string?)json["tail"] ?? throw new InvalidDataException($"maps/{rel}: needs \"tail\"."));
        switch (kind)
        {
            case AreaDataKind.Warps:
                area.Warps = list.Select(r => new Warp(B(r, "x"), B(r, "y"), (byte)(int)r!["to_area"]!, B(r, "dir"),
                    (byte)(int)r["unused"]![0]!, (byte)(int)r["unused"]![1]!, B(r, "to_x"), B(r, "to_y")) is var w &&
                    (int)r["to_area"]! > 255 ? w.WithTarget((int)r["to_area"]!) : w).ToList();
                area.WarpsTail = tail;
                break;
            case AreaDataKind.Exits:
                area.Exits = list.Select(r => new AreaExit(B(r, "x"), B(r, "y"), B(r, "mask"), (ushort)(int)r!["value"]!)).ToList();
                area.ExitsTail = tail;
                break;
            default:
                area.Npcs = list.Select(r => new Npc(B(r, "x"), B(r, "y"), (int)r!["kind"]!, (int)r["event"]!, B(r, "anim"),
                    B(r, "load_order"), (ushort)r["phases"]!.AsArray().Aggregate(0, (m, p) => m | 1 << (int)p!))).ToList();
                area.NpcsTail = tail;
                break;
        }
    }

    private static byte B(JsonNode? r, string key) => (byte)(int)r![key]!;

    private static void DecodeRecords(Area area, AreaDataKind kind, byte[] seg)
    {
        var size = kind == AreaDataKind.Exits ? 4 : 8;
        var i = 0;
        var records = new List<byte[]>();
        while (i + size <= seg.Length && seg[i] != 0xFF)
        {
            records.Add(seg[i..(i + size)]);
            i += size;
        }

        var tail = seg[i..];
        switch (kind)
        {
            case AreaDataKind.Warps:
                area.Warps = records.Select(r => Warp.From(r)).ToList();
                area.WarpsTail = tail;
                break;
            case AreaDataKind.Exits:
                area.Exits = records.Select(r => AreaExit.From(r)).ToList();
                area.ExitsTail = tail;
                break;
            default:
                area.Npcs = records.Select(r => Npc.From(r)).ToList();
                area.NpcsTail = tail;
                break;
        }
    }

    private static byte[] Hex(string s) => s.Length % 2 == 0 ? Convert.FromHexString(s) : throw new InvalidDataException($"\"{s}\": an odd number of hex digits.");

    private static string Hex(byte[] b) => Convert.ToHexString(b).ToLowerInvariant();

    // ---- write ----

    /// <summary>
    /// Writes the changed areas (<paramref name="areas"/>) and graphics (<paramref name="layers"/>, names in the set).
    /// An area of the base game that changed joins the mod: it gets its own copy of everything it borrows.
    /// </summary>
    public void Save(IEnumerable<int> areas, IEnumerable<string> layers)
    {
        var dirtyAreas = areas.ToHashSet();
        var dirtyGfx = layers.ToHashSet();

        // a layer of the base game painted: the areas the mod does not have that show it join the mod
        foreach (var name in dirtyGfx.Where(n => !n.StartsWith(GfxPrefix, StringComparison.Ordinal)).ToList())
        {
            dirtyAreas.UnionWith(Areas.Areas.Where(a => !ModAreas.Contains(a.Id) && (a.Tilemaps.Contains(name) || a.Tiles == name || a.Palette == name)).Select(a => a.Id));
        }

        // an area of the base game that changed joins the mod with its own copy of what it borrows; every area written
        // points at the mod's graphics (a graphic of the game it used becomes the mod's, same name)
        foreach (var id in dirtyAreas)
        {
            var a = Areas.Areas[id];
            if (!ModAreas.Contains(id))
            {
                Adopt(a);
            }

            a.Tiles = Own(a.Tiles, dirtyGfx);
            a.AnimTiles = Own(a.AnimTiles, dirtyGfx);
            a.Palette = Own(a.Palette, dirtyGfx);
            for (var l = 0; l < 3; l++)
            {
                a.Tilemaps[l] = Own(a.Tilemaps[l], dirtyGfx);
            }
        }

        // an area painted with a bank past the game's 13 loads it ("palette_banks"), and its palette holds it
        foreach (var id in dirtyAreas)
        {
            var a = Areas.Areas[id];
            if (a.IsFree)
            {
                continue;   // no banks
            }

            var top = TopBank(a);
            if (top >= 13 && (a.PaletteBanks ?? 13) <= top && a.Palette is { } pal)
            {
                a.PaletteBanks = top + 1;
                if (Areas.GfxData[pal].Length < (top + 1) * 32)
                {
                    var longer = new byte[(top + 1) * 32];
                    Areas.GfxData[pal].CopyTo(longer, 0);
                    Areas.GfxData[pal] = longer;
                }

                dirtyGfx.Add(pal);
            }
        }

        foreach (var name in dirtyGfx.Where(n => n.StartsWith(GfxPrefix, StringComparison.Ordinal)))
        {
            WriteGfx(name);
        }

        foreach (var id in dirtyAreas)
        {
            WriteArea(Areas.Areas[id]);
        }
    }

    /// <summary>
    /// The area's tileset and palette become the mod's before something changes them (an imported picture): an area of
    /// the base game joins the mod. Returns the names to mark changed.
    /// </summary>
    public IReadOnlyList<string> TakeGraphics(Area a)
    {
        if (!ModAreas.Contains(a.Id))
        {
            Adopt(a);
        }

        var changed = new HashSet<string>();
        a.Tiles = Own(a.Tiles, changed);
        a.Palette = Own(a.Palette, changed);
        return changed.ToList();
    }

    /// <summary>An imported picture kept: the area's tileset and palette (the mod's now) become the result's. Returns the names to mark changed.</summary>
    public IReadOnlyList<string> AddPicture(Area a, TilesetImportResult picture) => AddPicture(a, picture.Tiles, picture.Palette);

    /// <summary>New tiles and palette (an imported picture, a piece of another map) kept for the area: its tileset and palette become the mod's.</summary>
    public IReadOnlyList<string> AddPicture(Area a, byte[] tiles, byte[] palette)
    {
        var changed = TakeGraphics(a).ToHashSet();
        Areas.GfxData[a.Tiles!] = tiles;
        Areas.GfxData[a.Palette!] = palette;
        changed.Add(a.Tiles!);
        changed.Add(a.Palette!);
        return changed.ToList();
    }

    /// <summary>A tile animation that does nothing (the game's own for the maps without one): flag 0, no frames.</summary>
    public static byte[] NoAnimation => [0xFF, 0xFF, 0x00, .. Enumerable.Repeat((byte)0xFF, 128)];

    /// <summary>
    /// The area (a new map of the mod) gets a tileset and a palette of its own, from an imported picture. Its tile
    /// animation is turned off: one borrowed from the game would copy other tiles over the first ones.
    /// Returns the names to mark changed.
    /// </summary>
    public IReadOnlyList<string> GiveOwnTileset(Area a, TilesetImportResult picture) =>
        GiveTileset(a, picture.Tiles, picture.Palette, null, NoAnimation);

    /// <summary>
    /// The area (a new map of the mod) gets a copy of the tileset, palette and tile animation of a map of
    /// <paramref name="from"/> (the base game's library, or the mod), its own to change: tiles_aNNN, palette_aNNN.
    /// </summary>
    public IReadOnlyList<string> GiveTilesetOf(Area a, AreaSet from, Area source)
    {
        if (source.Tiles is null || source.Palette is null)
        {
            throw new InvalidOperationException($"Map {source.Id} has no tileset.");
        }

        var anim = source.AnimTiles is { } n && from.GfxData.TryGetValue(n, out var at) ? (byte[])at.Clone() : null;
        var record = source.TileAnim ?? (source.Owners.TryGetValue(AreaDataKind.TileAnim, out var o) ? from.Areas[o].TileAnim : null);
        return GiveTileset(a, (byte[])from.GfxData[source.Tiles].Clone(), (byte[])from.GfxData[source.Palette].Clone(), anim,
            anim is null || record is null ? NoAnimation : (byte[])record.Clone(), source.PaletteBanks);
    }

    private List<string> GiveTileset(Area a, byte[] tiles, byte[] palette, byte[]? animTiles, byte[] tileAnim, int? banks = null)
    {
        var names = new List<string>();
        string Put(string what, string kind, byte[] data)
        {
            var name = $"{GfxPrefix}{what}_a{a.Id:D3}";
            Areas.GfxData[name] = data;
            Areas.Gfx.RemoveAll(g => g.Name == name);
            Areas.Gfx.Add(new GfxBlob(name, kind, -1, data.Length));
            names.Add(name);
            return name;
        }

        a.Tiles = Put("tiles", "tiles", tiles);
        a.Palette = Put("palette", "palette", palette);
        a.AnimTiles = animTiles is null ? null : Put("animtiles", "animtiles", animTiles);
        a.PaletteBanks = banks;
        a.TileAnim = tileAnim;
        a.Owners[AreaDataKind.TileAnim] = a.Id;
        return names;
    }

    /// <summary>The highest palette bank a cell of the area's layers uses (−1: none).</summary>
    public int TopBank(Area a)
    {
        var top = -1;
        foreach (var name in a.Tilemaps)
        {
            if (name is null || !Areas.GfxData.TryGetValue(name, out var blob))
            {
                continue;
            }

            for (var o = Maps.MapLayer.HeaderBytes; o + 1 < blob.Length; o += 2)
            {
                var cell = blob[o] | blob[o + 1] << 8;
                if ((cell & 0x3FF) != 0)
                {
                    top = Math.Max(top, cell >> 12);
                }
            }
        }

        return top;
    }

    /// <summary>Writes every area of the mod and every graphic they use into <paramref name="dir"/> (a copy of the mod's maps).</summary>
    public void WriteAllMaps(string dir)
    {
        var target = new NativeMod { Root = dir, Manifest = Manifest, Areas = Areas, _indent = _indent, _noNewline = _noNewline, _oneLine = _oneLine, _crlf = _crlf };
        foreach (var id in ModAreas)
        {
            target.ModAreas.Add(id);
            target._areaJson[id] = _areaJson.TryGetValue(id, out var j) ? (JsonObject)j.DeepClone() : new JsonObject();
        }

        foreach (var (k, v) in _segJson)
        {
            target._segJson[k] = (JsonObject)v.DeepClone();
        }

        File.WriteAllText(Path.Combine(dir, "manifest.json"), Manifest.ToJsonString(Indented) + "\n");
        foreach (var name in ModAreas.SelectMany(id => GfxOf(Areas.Areas[id])).Distinct())
        {
            target.WriteGfx(name);
        }

        foreach (var id in ModAreas)
        {
            target.WriteArea(Areas.Areas[id]);
        }

        var messages = Path.Combine(MapsDir, "_exit_messages.json");
        if (File.Exists(messages))
        {
            File.Copy(messages, Path.Combine(target.MapsDir, "_exit_messages.json"), overwrite: true);
        }
    }

    private static IEnumerable<string> GfxOf(Area a) =>
        new[] { a.Tiles, a.AnimTiles, a.Palette, a.FreeTileset }.Concat(a.Tilemaps).Where(n => n is not null).Select(n => n!);

    /// <summary>A graphic of the base game becomes the mod's (same name, without the prefix).</summary>
    private string? Own(string? name, HashSet<string> dirtyGfx)
    {
        if (name is null || name.StartsWith(GfxPrefix, StringComparison.Ordinal))
        {
            return name;
        }

        var key = GfxPrefix + name;
        if (!Areas.GfxData.ContainsKey(key))
        {
            var blob = Areas.Gfx.First(g => g.Name == name);
            Areas.GfxData[key] = (byte[])Areas.GfxData[name].Clone();
            Areas.Gfx.Add(blob with { Name = key, At = -1 });
        }

        dirtyGfx.Add(key);
        return key;
    }

    /// <summary>An area of the base game joins the mod with its own copy of every record it borrows.</summary>
    private void Adopt(Area a)
    {
        foreach (var kind in a.Owners.Keys.ToList())
        {
            var owner = a.Owners[kind];
            if (owner != a.Id && !ModAreas.Contains(owner))
            {
                var o = Areas.Areas[owner];
                switch (kind)
                {
                    case AreaDataKind.TileAnim:
                        a.TileAnim = (byte[]?)o.TileAnim?.Clone();
                        a.Owners[kind] = a.Id;
                        break;
                    case AreaDataKind.SpriteSheets:
                        a.SpriteSheets = (byte[]?)o.SpriteSheets?.Clone();
                        a.WideSheets = (int[]?)o.WideSheets?.Clone();
                        a.Owners[kind] = a.Id;
                        break;
                    default:
                        MapEditing.TakeOwnership(Areas, a, kind);
                        break;
                }
            }
        }

        ModAreas.Add(a.Id);
    }

    private void WriteGfx(string name)
    {
        var blob = Areas.Gfx.First(g => g.Name == name);
        var file = name[GfxPrefix.Length..];
        Directory.CreateDirectory(GfxDir);
        var data = Areas.GfxData[name];
        if (blob.Kind == "palette")
        {
            File.WriteAllBytes(Path.Combine(GfxDir, file + ".pal"), data);
        }
        else if (blob.Kind == "freetiles")
        {
            File.WriteAllBytes(Path.Combine(GfxDir, file + ".png"),
                RgbaPng.Write(FreeTiles.ToPng(data, Areas.FreeColumns.GetValueOrDefault(name, 16))));
        }
        else if (blob.Kind == "tm32")
        {
            File.WriteAllBytes(Path.Combine(GfxDir, file + ".tm32"), data);
        }
        else
        {
            File.WriteAllBytes(Path.Combine(GfxDir, file + ".lz"), Lz77.Compress(data, pad: false));
        }
    }

    private void WriteArea(Area a)
    {
        var dir = Path.Combine(MapsDir, $"area_{a.Id:D3}");
        Directory.CreateDirectory(dir);
        var json = _areaJson.TryGetValue(a.Id, out var j) ? j : new JsonObject();
        _areaJson[a.Id] = json;
        if (a.Title is not null)
        {
            json["name"] = a.Title;
        }

        json["size_8px"] = new JsonArray(a.Width, a.Height);
        foreach (var (key, kind, _) in Segments)
        {
            if (a.Owners.TryGetValue(kind, out var owner))
            {
                json[key] = $"area_{owner:D3}";
            }
        }

        if (a.IsFree)
        {
            foreach (var key in new[] { "tiles", "animtiles", "palette", "palette_banks", "tilemaps_unused" })
            {
                json.Remove(key);
            }

            json["tileset_png"] = Plain(a.FreeTileset);
            json["backdrop"] = $"#{a.Backdrop:x6}";
            if (a.FreeAnimations.Count > 0)
            {
                json["animations"] = new JsonArray(a.FreeAnimations.Select(l => (JsonNode)new JsonArray(l.Select(t => (JsonNode)t).ToArray())).ToArray());
            }
            else
            {
                json.Remove("animations");
            }
        }
        else
        {
            json.Remove("tileset_png");
            json.Remove("backdrop");
            json.Remove("animations");
        }

        SetName(json, "tiles", a.Tiles);
        SetName(json, "animtiles", a.AnimTiles);
        SetName(json, "tilemaps", a.Tilemaps[0]);
        if (a.Tilemaps[1] is not null && a.Tilemaps[2] is not null && !json.ContainsKey("tilemaps1") && !a.IsFree)
        {
            json["tilemaps_unused"] = new JsonArray(Plain(a.Tilemaps[1]), Plain(a.Tilemaps[2]));
        }
        else
        {
            SetName(json, "tilemaps1", a.Tilemaps[1]);
            SetName(json, "tilemaps2", a.Tilemaps[2]);
        }

        SetName(json, "palette", a.Palette);
        if (a.PaletteBanks is { } banks)
        {
            json["palette_banks"] = banks;
        }
        json["song"] = a.Song;
        json["type"] = a.Type;
        json["town_map_place"] = a.TownMapPlace;
        json["battle_settings"] = new JsonArray(a.BattleSettings.Select(b => (JsonNode)(int)b).ToArray());
        json["encounter_groups"] = a.RandomBattles is { } list
            ? RandomBattles.Write(list)
            : new JsonArray(a.EncounterGroups.Select(b => (JsonNode)(int)b).ToArray());
        Save(Path.Combine(dir, "area.json"), json.ToJsonString(Style));

        foreach (var (_, kind, file) in Segments)
        {
            if (a.Owns(kind))
            {
                WriteSegment(a, kind, file, dir);
            }
        }
    }

    private static string? Plain(string? name) =>
        name is not null && name.StartsWith(GfxPrefix, StringComparison.Ordinal) ? name[GfxPrefix.Length..] : name;

    private static void SetName(JsonObject json, string key, string? name)
    {
        if (name is not null)
        {
            json[key] = Plain(name);
        }
    }

    private void WriteSegment(Area a, AreaDataKind kind, string file, string dir)
    {
        var path = Path.Combine(dir, file);
        switch (kind)
        {
            case AreaDataKind.Collision:
                var col = a.Collision ?? [];
                var w = Math.Max(1, a.Width / 2);
                var sb = new StringBuilder();
                for (var i = 0; i < col.Length; i += w)
                {
                    sb.Append(col.Skip(i).Take(w).Select(v => CollisionChars[v]).ToArray()).Append('\n');
                }

                Save(path, sb.ToString().TrimEnd('\n'));
                var tail = Path.Combine(dir, "collision.tail");
                if (a.CollisionTail.Length > 0)
                {
                    File.WriteAllText(tail, Hex(a.CollisionTail) + "\n");
                }
                else if (File.Exists(tail))
                {
                    File.WriteAllText(tail, "");
                }

                return;
            case AreaDataKind.TileAnim:
                WriteJson(path, Keep(a.Id, file, ["hex"]), new JsonObject { ["hex"] = Hex(a.TileAnim ?? []) });
                return;
            case AreaDataKind.SpriteSheets:
                WriteJson(path, Keep(a.Id, file, ["hex", "sprites"]), a.WideSheets is { } wide && wide.Any(w => w >= 0)
                    ? new JsonObject { ["sprites"] = SpriteList(a.SpriteSheets ?? [], wide) }
                    : new JsonObject { ["hex"] = Hex(a.SpriteSheets ?? []) });
                return;
        }

        var old = _segJson.GetValueOrDefault((a.Id, file));
        var listKey = kind switch { AreaDataKind.Warps => "warps", AreaDataKind.Exits => "exits", _ => "npcs" };
        var oldList = old?[listKey] as JsonArray;
        JsonObject Rec(int i) => oldList is not null && i < oldList.Count && oldList[i] is JsonObject o ? (JsonObject)o.DeepClone() : new JsonObject();
        var list = new JsonArray();
        byte[] tailBytes;
        switch (kind)
        {
            case AreaDataKind.Warps:
                foreach (var (r, i) in (a.Warps ?? []).Select((r, i) => (r, i)))
                {
                    var o = Rec(i);
                    // past 255 to_area is the whole id and the port fills the unused bytes (docs/MODS.md)
                    var far = r.Target > 255;
                    o["x"] = r.X; o["y"] = r.Y; o["to_area"] = r.Target; o["dir"] = r.Dir;
                    o["unused"] = far ? new JsonArray(0, 0) : new JsonArray((int)r.Unused0, (int)r.Unused1);
                    o["to_x"] = r.ToX; o["to_y"] = r.ToY;
                    list.Add(o);
                }

                tailBytes = a.WarpsTail;
                break;
            case AreaDataKind.Exits:
                foreach (var (r, i) in (a.Exits ?? []).Select((r, i) => (r, i)))
                {
                    var o = Rec(i);
                    o["x"] = r.X; o["y"] = r.Y; o["mask"] = r.Mask; o["value"] = r.Value;
                    list.Add(o);
                }

                tailBytes = a.ExitsTail;
                break;
            default:
                foreach (var (r, i) in (a.Npcs ?? []).Select((r, i) => (r, i)))
                {
                    var o = Rec(i);
                    o["x"] = r.X; o["y"] = r.Y; o["kind"] = r.Kind; o["event"] = r.Event; o["anim"] = r.Anim;
                    o["load_order"] = r.LoadOrder;
                    o["phases"] = new JsonArray(Enumerable.Range(0, 16).Where(p => (r.Phases >> p & 1) != 0).Select(p => (JsonNode)p).ToArray());
                    list.Add(o);
                }

                tailBytes = a.NpcsTail;
                break;
        }

        var json = Keep(a.Id, file, ["hex", listKey, "tail"]);
        json[listKey] = list;
        json["tail"] = Hex(tailBytes);
        WriteJson(path, json, null);
    }

    /// <summary>
    /// sprites.json's list form (docs/MODS.md "Field sheets"): a number is the game's byte (0-254), {"sheet": N} any
    /// sheet (0-65534 but 255). The bytes (1 in a {"sheet": N} slot, then FF) and the sheets (-1: the byte's).
    /// </summary>
    internal static (byte[] Bytes, int[]? Wide) SpriteList(JsonArray list, string rel)
    {
        if (list.Count > MapEditing.MaxSheetSlots)
        {
            throw new InvalidDataException($"maps/{rel}: up to {MapEditing.MaxSheetSlots} sprites.");
        }

        var bytes = new List<byte>();
        var wide = new int[list.Count];
        for (var i = 0; i < list.Count; i++)
        {
            if (list[i] is JsonValue v && v.TryGetValue<int>(out var b) && b is >= 0 and <= 254)
            {
                bytes.Add((byte)b);
                wide[i] = -1;
            }
            else if (list[i] is JsonObject o && o["sheet"] is JsonValue s && s.TryGetValue<int>(out var n) && n is >= 0 and <= 65534 and not 0xFF)
            {
                bytes.Add(1);
                wide[i] = n;
            }
            else
            {
                throw new InvalidDataException($"maps/{rel}: sprites[{i}]: a game code 0-254 or {{\"sheet\": 0-65534}} (not 255).");
            }
        }

        bytes.Add(0xFF);
        return ([.. bytes], wide.Any(w => w >= 0) ? wide : null);
    }

    private static JsonArray SpriteList(byte[] bytes, int[] wide)
    {
        var list = new JsonArray();
        for (var i = 0; i < bytes.Length && bytes[i] != 0xFF; i++)
        {
            list.Add(i < wide.Length && wide[i] >= 0 ? new JsonObject { ["sheet"] = wide[i] } : (JsonNode)bytes[i]);
        }

        return list;
    }

    /// <summary>The file as read, without <paramref name="drop"/> (the keys about to be written again).</summary>
    private JsonObject Keep(int id, string file, string[] drop)
    {
        var json = _segJson.TryGetValue((id, file), out var old) ? (JsonObject)old.DeepClone() : new JsonObject();
        foreach (var k in drop)
        {
            json.Remove(k);
        }

        return json;
    }

    private void WriteJson(string path, JsonObject json, JsonObject? add)
    {
        if (add is not null)
        {
            foreach (var (k, v) in add)
            {
                json[k] = v?.DeepClone();
            }
        }

        var oneLine = _oneLine.Contains(Path.GetRelativePath(MapsDir, path).Replace('\\', '/'));
        // {"hex": "..."} as Python's json.dump writes one line (the separators ": " and ", ")
        Save(path, oneLine ? json.ToJsonString().Replace("\":", "\": ").Replace(",\"", ", \"") : json.ToJsonString(Style));
    }

    private void Save(string path, string text)
    {
        var rel = Path.GetRelativePath(MapsDir, path).Replace('\\', '/');
        text = (_noNewline.Contains(rel) ? text : text + "\n").Replace("\r\n", "\n");   // JSON's indented form uses the system's newline
        File.WriteAllText(path, _crlf.Contains(rel) ? text.Replace("\n", "\r\n") : text);
    }
}
