using System.Globalization;
using System.Text.Json;
using System.Text.Json.Nodes;
using System.Text.RegularExpressions;
using Medabots.Data.Database;

namespace Medabots.Data.Mods;

/// <summary>One of the game's 15 shop stocks (gShopStock): up to 4 bots, whose part the player picks.</summary>
public sealed record GameShop(int Id, int[] Stock);

/// <summary>A row of a shop: a bot of the game (Bot) or of the mod (ModKey), at Price cents (0: the part's).</summary>
public sealed record ShopRow(int Bot, string? ModKey, int Price);

/// <summary>
/// Shops: the game's (read from Rokusho US) and a Meda2 ReCore mod's shops/NN.json (docs/MODS.md, "Shops"):
/// {"stock": [bot | {"bot", "price"}], "game_stock": bool, "keeper": 0-14}. The game's scripts open shops 00-14
/// (open_shop N); 15-255 are new shops for the mod's scripts. The file is edited in place (keys the Studio does not
/// know survive).
/// </summary>
public static partial class ModShops
{
    public const int StockAt = 0x483E50; // Rokusho US: gShopStock, 4 bytes a shop, 0xFF ends
    public const int GameShops = 15, GameRows = 4, MaxId = 255, MaxRows = 64, MaxPrice = 99999;

    public static bool IsNew(int id) => id >= GameShops;

    public static List<GameShop> ReadGame(ReadOnlySpan<byte> rom)
    {
        var list = new List<GameShop>();
        for (var id = 0; id < GameShops; id++)
        {
            var rows = new List<int>();
            for (var i = 0; i < GameRows && rom[StockAt + id * GameRows + i] != 0xFF; i++)
            {
                rows.Add(rom[StockAt + id * GameRows + i]);
            }

            list.Add(new GameShop(id, [.. rows]));
        }

        return list;
    }

    public static string Dir(string modRoot) => Path.Combine(modRoot, "shops");

    /// <summary>"03.json" (00-99), "120.json" (100-255), as the engine names them.</summary>
    public static string FileOf(string modRoot, int id) => Path.Combine(Dir(modRoot), id < 100 ? $"{id:D2}.json" : $"{id}.json");

    public static int IdOf(string fileName)
    {
        var n = Path.GetFileNameWithoutExtension(fileName);
        if (n.Length is < 2 or > 3 || !n.All(char.IsAsciiDigit) || (n.Length == 3 && n[0] == '0'))
        {
            return -1;
        }

        var v = int.Parse(n, CultureInfo.InvariantCulture);
        return v <= MaxId ? v : -1;
    }

    public static List<int> Ids(string modRoot) =>
        !Directory.Exists(Dir(modRoot)) ? [] : Directory.EnumerateFiles(Dir(modRoot), "*.json").Select(IdOf).Where(v => v >= 0).Order().ToList();

    /// <summary>The first new shop (15 on) the mod has no file for, or -1.</summary>
    public static int NextFree(string modRoot)
    {
        var used = Ids(modRoot).ToHashSet();
        for (var id = GameShops; id <= MaxId; id++)
        {
            if (!used.Contains(id))
            {
                return id;
            }
        }

        return -1;
    }

    public static JsonObject Load(string modRoot, int id) =>
        File.Exists(FileOf(modRoot, id)) ? JsonNode.Parse(File.ReadAllText(FileOf(modRoot, id))) as JsonObject ?? [] : [];

    public static void Save(string modRoot, int id, JsonObject shop)
    {
        Directory.CreateDirectory(Dir(modRoot));
        File.WriteAllText(FileOf(modRoot, id), shop.ToJsonString(new JsonSerializerOptions
        {
            WriteIndented = true, Encoder = System.Text.Encodings.Web.JavaScriptEncoder.UnsafeRelaxedJsonEscaping,
        }) + "\n");
    }

    public static void Remove(string modRoot, int id) => File.Delete(FileOf(modRoot, id));

    /// <summary>The stock list of the file (made empty the first time).</summary>
    public static JsonArray Stock(JsonObject shop)
    {
        if (shop["stock"] is not JsonArray a)
        {
            shop["stock"] = a = [];
        }

        return a;
    }

    public static bool KeepsGame(JsonObject? shop) => shop?["game_stock"] is JsonValue v && v.TryGetValue<bool>(out var b) && b;

    /// <summary>The game's shop (0-14) whose shopkeeper greets: the file's keeper, else the shop's own (a new one: 0).</summary>
    public static int Keeper(JsonObject? shop, int id) =>
        shop?["keeper"] is JsonValue v && v.TryGetValue<int>(out var k) && k is >= 0 and < GameShops ? k : id < GameShops ? id : 0;

    /// <summary>A row of the file: its bot (a number of the game, a name of the game, or a mod's key) and price.</summary>
    public static ShopRow RowOf(JsonNode? row, MedabotDatabase? db)
    {
        var bot = row is JsonObject o ? o["bot"] : row;
        var price = row is JsonObject p && p["price"] is JsonValue pv && pv.TryGetValue<int>(out var x) ? x : 0;
        if (bot is JsonValue v && v.TryGetValue<int>(out var n))
        {
            return new ShopRow(n, null, price);
        }

        if (bot is JsonValue s && s.TryGetValue<string>(out var text))
        {
            var k = db is null ? -1 : Enumerable.Range(0, db.Count).FirstOrDefault(i => string.Equals(db.BotNames.Text(i), text, StringComparison.OrdinalIgnoreCase), -1);
            return k >= 0 ? new ShopRow(k, null, price) : new ShopRow(-1, text, price);
        }

        return new ShopRow(-1, null, price);
    }

    /// <summary>
    /// What the shop sells, as the engine lists it: the game's rows (unless the file replaces them), the file's, then
    /// the mod's bots whose "shop" names it (when the game's rows stay).
    /// </summary>
    public static List<ShopRow> Effective(GameShop? game, JsonObject? shop, MedabotDatabase? db, IEnumerable<string> modBotsInShop)
    {
        var list = new List<ShopRow>();
        var keep = shop is null || KeepsGame(shop);
        if (keep && game is not null)
        {
            list.AddRange(game.Stock.Select(b => new ShopRow(b, null, 0)));
        }

        if (shop?["stock"] is JsonArray a)
        {
            list.AddRange(a.Select(r => RowOf(r, db)));
        }

        if (keep)
        {
            list.AddRange(modBotsInShop.Select(k => new ShopRow(-1, k, 0)));
        }

        return list;
    }

    /// <summary>What the engine would refuse (the first one), or null.</summary>
    public static string? Check(JsonObject shop, MedabotDatabase db, ISet<string> modBots, int id)
    {
        if (shop["game_stock"] is { } g && (g is not JsonValue gv || !gv.TryGetValue<bool>(out _)))
        {
            return "game_stock must be true or false";
        }

        if (KeepsGame(shop) && IsNew(id))
        {
            return $"game_stock: the game's shops are 00-{GameShops - 1:D2}";
        }

        if (shop["keeper"] is { } k && (k is not JsonValue kv || !kv.TryGetValue<int>(out var kn) || kn is < 0 or >= GameShops))
        {
            return $"keeper must be a shop of the game, 0-{GameShops - 1}";
        }

        if (shop["stock"] is not JsonArray stock || (stock.Count == 0 && !KeepsGame(shop)))
        {
            return "stock must be a list of bots (1 at least)";
        }

        if (stock.Count > MaxRows)
        {
            return $"stock has {stock.Count} rows; {MaxRows} at most";
        }

        for (var i = 0; i < stock.Count; i++)
        {
            var bot = stock[i] is JsonObject o ? o["bot"] : stock[i];
            if (bot is null)
            {
                return $"stock[{i}] needs a bot";
            }

            var ok = bot is JsonValue b && (b.TryGetValue<int>(out var n) ? n >= 0 && n < db.Count
                : b.TryGetValue<string>(out var s) && (modBots.Contains(s) || Enumerable.Range(0, db.Count).Any(x => string.Equals(db.BotNames.Text(x), s, StringComparison.OrdinalIgnoreCase))));
            if (!ok)
            {
                return $"stock[{i}] is not a bot of the game nor of the mod";
            }

            if (stock[i] is JsonObject p && p["price"] is { } pn && (pn is not JsonValue pv || !pv.TryGetValue<int>(out var price) || price is < 1 or > MaxPrice))
            {
                return $"stock[{i}].price must be 1-{MaxPrice}";
            }
        }

        return null;
    }

    /// <summary>"$12.34" for 1234 cents, as the shop shows it.</summary>
    public static string Money(int cents) => "$" + (cents / 100).ToString(CultureInfo.InvariantCulture) + "." + (cents % 100).ToString("D2", CultureInfo.InvariantCulture);

    /// <summary>Every shop each script opens: shop id → scripts (one pass over the scripts).</summary>
    public static Dictionary<int, List<int>> AllScripts(Func<int, string> source, int scriptCount)
    {
        var d = new Dictionary<int, List<int>>();
        for (var s = 0; s < scriptCount; s++)
        {
            foreach (Match m in OpenShop().Matches(source(s)))
            {
                var id = int.Parse(m.Groups[1].Value, CultureInfo.InvariantCulture);
                if (!d.TryGetValue(id, out var list))
                {
                    d[id] = list = [];
                }

                if (!list.Contains(s))
                {
                    list.Add(s);
                }
            }
        }

        return d;
    }

    [GeneratedRegex(@"^\s*open_shop\s+(\d+)", RegexOptions.Multiline)]
    private static partial Regex OpenShop();
}
