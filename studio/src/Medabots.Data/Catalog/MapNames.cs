using System.Text.Json.Nodes;

namespace Medabots.Data.Catalog;

/// <summary>
/// Map names by area id (map_names.json, embedded): from Simon Tulling's Medabots-Romhacking-Toolkit catalog, used with
/// his permission (02/12/2026). The English and European versions share the Rokusho US list; the Japanese ones get
/// their own when the engine builds them (F6).
/// </summary>
public static class MapNames
{
    private static readonly Lazy<JsonNode> Data = new(() =>
    {
        using var s = typeof(MapNames).Assembly.GetManifestResourceStream("Medabots.Data.Catalog.map_names.json")!;
        return JsonNode.Parse(s)!;
    });

    public static IReadOnlyList<string>? For(string baseGameId)
    {
        var key = baseGameId is "rokusho-us" or "metabee-us" or "rokusho-eu" or "metabee-eu" ? "rokusho-us" : baseGameId;
        return Data.Value[key]?.AsArray().Select(n => (string)n!).ToList();
    }
}
