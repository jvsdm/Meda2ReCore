using System.Buffers.Binary;
using System.Globalization;

namespace Medabots.Data.Rom;

/// <summary>A name of the ROM: its GBA address (0x08000000 + offset).</summary>
public sealed record RomSymbol(int Address, string Name)
{
    public int Offset => Address - AreaTables.GbaRomBase;
}

/// <summary>
/// The names of the Rokusho (USA) ROM (Catalog/rom_symbols.txt, tools/gen_rom_symbols.py from a byte-identical
/// build): what an address is ("gShopStock + 0x08"), where a name is, and the words of the ROM that point somewhere.
/// </summary>
public sealed class RomSymbols
{
    private readonly List<RomSymbol> _list;
    private readonly Dictionary<string, RomSymbol> _byName;

    private RomSymbols(List<RomSymbol> list)
    {
        _list = list;
        _byName = list.GroupBy(s => s.Name, StringComparer.OrdinalIgnoreCase).ToDictionary(g => g.Key, g => g.First(), StringComparer.OrdinalIgnoreCase);
    }

    public IReadOnlyList<RomSymbol> All => _list;

    private static RomSymbols? _rokusho;

    /// <summary>Rokusho (USA)'s names, read once.</summary>
    public static RomSymbols RokushoUs => _rokusho ??= Parse(new StreamReader(
        typeof(RomSymbols).Assembly.GetManifestResourceStream("Medabots.Data.Catalog.rom_symbols.txt")!).ReadToEnd());

    public static RomSymbols Parse(string text)
    {
        var list = new List<RomSymbol>();
        foreach (var line in text.Split('\n'))
        {
            var parts = line.Trim().Split(' ', 2);
            if (parts.Length == 2 && int.TryParse(parts[0], NumberStyles.HexNumber, CultureInfo.InvariantCulture, out var a))
            {
                list.Add(new RomSymbol(a, parts[1]));
            }
        }

        list.Sort((x, y) => x.Address.CompareTo(y.Address));
        return new RomSymbols(list);
    }

    /// <summary>The symbol an offset of the ROM falls in (the last one at or before it), or null before the first.</summary>
    public RomSymbol? At(int offset)
    {
        var address = offset + AreaTables.GbaRomBase;
        int lo = 0, hi = _list.Count - 1, found = -1;
        while (lo <= hi)
        {
            var mid = (lo + hi) / 2;
            if (_list[mid].Address <= address)
            {
                found = mid;
                lo = mid + 1;
            }
            else
            {
                hi = mid - 1;
            }
        }

        return found < 0 ? null : _list[found];
    }

    /// <summary>"gShopStock + 0x8" for an offset of the ROM ("gShopStock" at its start).</summary>
    public string Describe(int offset) => At(offset) is { } s
        ? offset == s.Offset ? s.Name : $"{s.Name} + 0x{offset - s.Offset:X}"
        : $"0x{offset:X6}";

    /// <summary>A name or a number (0x483E50, 08483E50, 483e50) as an offset of the ROM; -1 when neither.</summary>
    public int Resolve(string text)
    {
        text = text.Trim();
        if (_byName.TryGetValue(text, out var s))
        {
            return s.Offset;
        }

        var hex = text.StartsWith("0x", StringComparison.OrdinalIgnoreCase) ? text[2..] : text;
        if (int.TryParse(hex, NumberStyles.HexNumber, CultureInfo.InvariantCulture, out var v))
        {
            return v >= AreaTables.GbaRomBase ? v - AreaTables.GbaRomBase : v;
        }

        return -1;
    }

    /// <summary>The names that contain text (for a search box), at most max.</summary>
    public IEnumerable<RomSymbol> Search(string text, int max = 50) =>
        _list.Where(s => s.Name.Contains(text, StringComparison.OrdinalIgnoreCase)).Take(max);

    /// <summary>
    /// The aligned words of the ROM that point at offset (0x08000000 + offset; + 1 too, a Thumb function's pointer):
    /// tables, scripts and code that use it.
    /// </summary>
    public static List<int> PointersTo(ReadOnlySpan<byte> rom, int offset)
    {
        var list = new List<int>();
        var (a, thumb) = ((uint)(offset + AreaTables.GbaRomBase), (uint)(offset + AreaTables.GbaRomBase + 1));
        for (var i = 0; i + 4 <= rom.Length; i += 4)
        {
            var w = BinaryPrimitives.ReadUInt32LittleEndian(rom[i..]);
            if (w == a || w == thumb)
            {
                list.Add(i);
            }
        }

        return list;
    }
}
