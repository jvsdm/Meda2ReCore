using System.Text.Json;
using System.Text.Json.Nodes;

namespace Medabots.Data.Maps;

/// <summary>
/// A named piece of map saved to paint again (a TV, a bed, a table with its chairs): cells of 8 px of each layer
/// (null = a layer it does not paint), for one tileset (the cells only mean something with its tiles and palette).
/// <paramref name="GridX"/>/<paramref name="GridY"/>: the parity of the cell it started on in its map (1 = half a 16 px
/// block off), so the 16 px brush paints it on the same footing.
/// </summary>
/// <paramref name="Imported"/>: a picture imported into the tileset (it shows in the palette too).
public sealed record SavedStamp(string Name, string Tileset, int Width, int Height, uint[]?[] Layers, int GridX = 0, int GridY = 0, bool Imported = false);

/// <summary>
/// The project's stamps: studio/stamps.json of a mod (the game does not read that folder), stamps.json of a ROM
/// project. Saved as soon as one is added or deleted.
/// </summary>
public sealed class StampBook
{
    private static readonly JsonSerializerOptions Indented = new() { WriteIndented = true };

    public required string Path { get; init; }

    public List<SavedStamp> Stamps { get; } = [];

    /// <summary>The tileset a stamp is for: the graphic's name without the mod's prefix (a game's tileset copied into the mod keeps its name).</summary>
    public static string TilesetKey(string tiles) => tiles.StartsWith("mod/", StringComparison.Ordinal) ? tiles[4..] : tiles;

    public IEnumerable<SavedStamp> For(string? tiles) =>
        tiles is null ? [] : Stamps.Where(s => s.Tileset == TilesetKey(tiles));

    public static StampBook Load(string path)
    {
        var book = new StampBook { Path = path };
        if (!File.Exists(path))
        {
            return book;
        }

        var json = JsonNode.Parse(File.ReadAllText(path));
        foreach (var s in json?["stamps"]?.AsArray() ?? [])
        {
            var layers = s!["layers"]!.AsArray().Select(l => l is JsonArray a ? a.Select(c => (uint)(int)c!).ToArray() : null).ToArray();
            var grid = s["grid"] as JsonArray;
            book.Stamps.Add(new SavedStamp((string)s["name"]!, (string)s["tileset"]!, (int)s["width"]!, (int)s["height"]!, layers,
                grid is { Count: 2 } ? (int)grid[0]! & 1 : 0, grid is { Count: 2 } ? (int)grid[1]! & 1 : 0, (bool?)s["imported"] ?? false));
        }

        return book;
    }

    public void Add(SavedStamp stamp)
    {
        if (stamp.Layers.Length != 3 || stamp.Layers.All(l => l is null) ||
            stamp.Layers.Any(l => l is not null && l.Length != stamp.Width * stamp.Height))
        {
            throw new ArgumentException("A stamp has 3 layers (null = not painted) of Width × Height cells.", nameof(stamp));
        }

        Stamps.Add(stamp);
        Save();
    }

    /// <summary>Stamps rewritten (a cleanup renumbered their tiles): each takes the place of the one at its index in <paramref name="old"/>.</summary>
    public void Replace(IReadOnlyList<SavedStamp> old, IReadOnlyList<SavedStamp> now)
    {
        for (var i = 0; i < old.Count; i++)
        {
            var at = Stamps.IndexOf(old[i]);
            if (at >= 0)
            {
                Stamps[at] = now[i];
            }
        }

        Save();
    }

    public void Remove(SavedStamp stamp)
    {
        Stamps.Remove(stamp);
        Save();
    }

    public void Save()
    {
        Directory.CreateDirectory(System.IO.Path.GetDirectoryName(System.IO.Path.GetFullPath(Path))!);
        var list = new JsonArray();
        foreach (var s in Stamps)
        {
            var o = new JsonObject
            {
                ["name"] = s.Name, ["tileset"] = s.Tileset, ["width"] = s.Width, ["height"] = s.Height,
                ["layers"] = new JsonArray(s.Layers.Select(l => l is null ? null : (JsonNode)new JsonArray(l.Select(c => (JsonNode)(int)c).ToArray())).ToArray()),
            };
            if ((s.GridX | s.GridY) != 0)
            {
                o["grid"] = new JsonArray(s.GridX & 1, s.GridY & 1);
            }

            if (s.Imported)
            {
                o["imported"] = true;
            }

            list.Add(o);
        }

        File.WriteAllText(Path, new JsonObject
        {
            ["_doc"] = "Meda2Studio: pieces of map to paint again (cells of 8 px per layer: front, middle, ground; null = not painted)",
            ["stamps"] = list,
        }.ToJsonString(Indented) + "\n");
    }
}
