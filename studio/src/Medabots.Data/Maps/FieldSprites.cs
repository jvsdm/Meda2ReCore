using Medabots.Data.Formats;
using Medabots.Data.Gba;
using Medabots.Data.Graphics;
using Medabots.Data.Rom;

namespace Medabots.Data.Maps;

/// <summary>
/// Field sprite sheets (who an NPC is): gFieldSpriteTiles (LZ77, 0x900 bytes = 12 frames of 16x24, 2x3 tiles in row
/// order: back 0–2, front 3–5, side 6–11) and gFieldSpritePalettes (16 colours). Sheet N is character N (same number
/// as the portrait and as gOpponentNames). Read from the project's base ROM until sprites become project files (F5).
/// An NPC's "anim" byte: high nibble = slot in the map's sheet list (gAreaSpriteSheetIds), low 2 bits = direction
/// (0 up, 1 down, 2 left, 3 right); 0xFF = no sprite (a trigger).
/// </summary>
public sealed class FieldSprites
{
    private readonly byte[] _rom;
    private readonly int _tiles, _palettes, _count, _names, _nameCount, _variants;
    private readonly Dictionary<int, byte[]?> _sheets = [];
    private readonly Dictionary<int, MapRenderer.Frame> _mod = [];

    /// <summary>A mod's sheets/NNN.png (Meda2 ReCore): drawn in place of the game's sheet NNN, or as new sheet NNN.</summary>
    public IReadOnlyDictionary<int, MapRenderer.Frame> ModSheets => _mod;

    /// <summary>Reads a mod's sheets/ folder; the pictures the game would refuse are left out (their reasons returned).</summary>
    public List<string> AddModSheets(string dir)
    {
        _mod.Clear();
        var refused = new List<string>();
        foreach (var (n, path) in ModArt.Files(dir, 0, ModArt.MaxSheet))
        {
            var (f, err) = ModArt.Read(path);
            err ??= f is null ? "unreadable" : ModArt.CheckSheet(f);
            if (err is not null)
            {
                refused.Add($"sheets/{Path.GetFileName(path)}: {err}");
                continue;
            }

            _mod[n] = f!;
        }

        return refused;
    }

    private FieldSprites(byte[] rom, int tiles, int palettes, int count, int names, int nameCount, int variants)
    {
        (_rom, _tiles, _palettes, _count, _names, _nameCount, _variants) = (rom, tiles, palettes, count, names, nameCount, variants);
    }

    public static FieldSprites? For(BaseGame game, byte[] rom) => game.Id switch
    {
        // symbols of the decomp (Medabots/motor/medabots_rokusho.map)
        "rokusho-us" => new FieldSprites(rom, 0x3F80F4, 0x3F8634, (0x3F8634 - 0x3F80F4) / 4, 0x3C3F38, 96, 0x414394),
        _ => null,
    };

    public int SheetCount => _count;

    /// <summary>
    /// The sheet a slot of a map's list shows: <see cref="MapEditing.WideCode"/> + N is sheet N ({"sheet": N}, Meda2
    /// ReCore), any other code as <see cref="Resolve"/>.
    /// </summary>
    public int ResolveSlot(int code) => code >= MapEditing.WideCode ? code - MapEditing.WideCode : Resolve(code);

    /// <summary>The sheet the engine loads for an id of a map's list (0 = the player, 0xD0+ = a variant: its first).</summary>
    public int Resolve(int id)
    {
        if (id >= 0xD0 && id < 0xFF && AreaTables.Pointer(_rom, _variants + (id - 0xD0) * 4) is var t and >= 0)
        {
            id = _rom[t];
        }

        return id is >= 0 and < 0xC0 && id < _count ? id : 1;
    }

    public string? Name(int sheet)
    {
        if (sheet >= _count && _mod.ContainsKey(sheet))
        {
            return null;
        }

        if (sheet < 0 || sheet >= _nameCount || AreaTables.Pointer(_rom, _names + sheet * 4) is not (var p and >= 0))
        {
            return null;
        }

        return GameText.Decode(_rom.AsSpan(p, Math.Min(32, _rom.Length - p)));
    }

    /// <summary>
    /// The game's sheet as the mod's sheets/NNN.png is written: 192x24, its 12 frames of 16x24 side by side, indexed
    /// with the sheet's 16 colours (index 0 transparent). Null when the game has no such sheet.
    /// </summary>
    public IndexedImage? SheetImage(int sheet)
    {
        var p = sheet >= 0 && sheet < _count ? AreaTables.Pointer(_rom, _tiles + sheet * 4) : -1;
        if (p < 0 || _rom[p] != Lz77.Type)
        {
            return null;
        }

        var tiles = Lz77.Decompress(_rom, p);
        var palPtr = AreaTables.Pointer(_rom, _palettes + sheet * 4);
        var palette = palPtr >= 0 ? GbaColor.ReadPalette(_rom.AsSpan(palPtr), 16) : new GbaColor[16];
        var px = new byte[192 * 24];
        for (var frame = 0; frame < 12; frame++)
        {
            for (var k = 0; k < 6; k++)
            {
                for (var i = 0; i < 64; i++)
                {
                    var o = frame * 0xC0 + k * 32 + i / 2;
                    if (o < tiles.Length)
                    {
                        px[(k / 2 * 8 + i / 8) * 192 + frame * 16 + k % 2 * 8 + i % 8] = (byte)((i & 1) == 0 ? tiles[o] & 0x0F : tiles[o] >> 4);
                    }
                }
            }
        }

        return new IndexedImage(192, 24, px, palette);
    }

    /// <summary>One frame (16x24) as BGRA with alpha 0 for transparent pixels; null when the sheet is empty.</summary>
    public byte[]? Frame(int sheet, int direction, int step = 1)
    {
        if (_mod.TryGetValue(sheet, out var art))
        {
            var (f, mirror) = direction switch { 0 => (0 + step, false), 1 => (3 + step, false), 2 => (6 + step, true), _ => (6 + step, false) };
            return ModArt.Crop(art, f * 16, 0, 16, 24, mirror).Bgra;
        }

        if (!_sheets.TryGetValue(sheet, out var tiles))
        {
            var p = sheet >= 0 && sheet < _count ? AreaTables.Pointer(_rom, _tiles + sheet * 4) : -1;
            tiles = p >= 0 && _rom[p] == Lz77.Type ? Lz77.Decompress(_rom, p) : null;
            _sheets[sheet] = tiles;
        }

        if (tiles is null)
        {
            return null;
        }

        var palPtr = AreaTables.Pointer(_rom, _palettes + sheet * 4);
        var palette = palPtr >= 0 ? GbaColor.ReadPalette(_rom.AsSpan(palPtr), 16) : new GbaColor[16];
        var (frame, flip) = direction switch
        {
            0 => (0 + step, false),
            1 => (3 + step, false),
            2 => (6 + step, true),
            _ => (6 + step, false),
        };
        var px = new byte[16 * 24 * 4];
        for (var k = 0; k < 6; k++)
        {
            for (var i = 0; i < 64; i++)
            {
                var o = frame * 0xC0 + k * 32 + i / 2;
                if (o >= tiles.Length)
                {
                    continue;
                }

                var v = (i & 1) == 0 ? tiles[o] & 0x0F : tiles[o] >> 4;
                if (v == 0)
                {
                    continue;
                }

                var x = k % 2 * 8 + i % 8;
                var y = k / 2 * 8 + i / 8;
                if (flip)
                {
                    x = 15 - x;
                }

                var d = (y * 16 + x) * 4;
                (px[d], px[d + 1], px[d + 2], px[d + 3]) = (palette[v].B, palette[v].G, palette[v].R, 255);
            }
        }

        return px;
    }
}

/// <summary>The English / European text encoding of the game (the font's order; 0xFE ends a name, 0xFF a message).</summary>
public static class GameText
{
    public const string Encoding =
        " ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789·" +
        ".,'-/:?!\"()♥£&% " +
        "ÄäÁáÂâÈèÉéÊêËëÎî" +
        "ÏïÍíÖöÔôÓóÜüÛûÙù" +
        "ÚúßÇçÑñ¡¿ÀàÆæÃãÕ";

    public static string Decode(ReadOnlySpan<byte> data)
    {
        var sb = new System.Text.StringBuilder();
        foreach (var b in data)
        {
            if (b >= 0xFE)
            {
                break;
            }

            sb.Append(b < Encoding.Length ? Encoding[b] : '?');
        }

        return sb.ToString().Trim();
    }
}
