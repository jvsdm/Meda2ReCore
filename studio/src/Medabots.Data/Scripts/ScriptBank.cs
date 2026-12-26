namespace Medabots.Data.Scripts;

/// <summary>A map script (event): its id, where it sat, its bytes, and the script it shares its code with (if any).</summary>
public sealed class MapScript
{
    public int Id { get; init; }
    public int Bank { get; set; }
    public int Start { get; set; }                 // offset inside the bank
    public byte[] Bytes { get; set; } = [];
    public int? SharedWith { get; set; }           // the first script that starts at the same place
    public int OriginalLength { get; init; }       // the room it had in the game (bytes up to the next script)
}

/// <summary>
/// gMapScripts (0x764CB0, 0x20000 bytes): 16 KB banks like on the Game Boy (read_map_script_byte, src/field/map_script.c).
/// The first 4 bytes give (offsets, banks) + 0x4000; bank 1 holds the start table (u16, value - 0x4000 = position in the
/// bank) and the bank table (u8) of every script. Model of Medabots/tools/events_lift.py + events_build.py (ours):
/// a script stays where it was while it fits; one that grew goes to a new bank at the end of the block.
/// </summary>
public sealed class ScriptBank
{
    public const int BlobAt = 0x764CB0, BlobLength = 0x20000, BankSize = 0x4000;

    public int OffsetsTable { get; init; }         // positions inside bank 1 (relative to 0x4000)
    public int BanksTable { get; init; }
    public int OriginalCount { get; init; }        // scripts the game had (new ones get the next ids)
    public List<MapScript> Scripts { get; } = [];

    /// <summary>The bytes that are not scripts (bank 0, the header, free space), by position in the block.</summary>
    public List<(int At, byte[] Bytes)> Rest { get; } = [];

    public static ScriptBank Extract(ReadOnlySpan<byte> rom) => Read(rom.Slice(BlobAt, BlobLength));

    public static ScriptBank Read(ReadOnlySpan<byte> blob)
    {
        var offs = (blob[0] | blob[1] << 8) - 0x4000;
        var banks = (blob[2] | blob[3] << 8) - 0x4000;
        var n = (banks - offs) / 2;
        var bank = new ScriptBank { OffsetsTable = offs, BanksTable = banks, OriginalCount = n };
        var pos = new int[n];
        for (var i = 0; i < n; i++)
        {
            var start = (blob[BankSize + offs + 2 * i] | blob[BankSize + offs + 2 * i + 1] << 8) - 0x4000;
            pos[i] = blob[BankSize + banks + i] * BankSize + start;
        }

        var distinct = pos.Distinct().Order().ToArray();
        var segEnd = new Dictionary<int, int>();
        for (var k = 0; k < distinct.Length; k++)
        {
            var p = distinct[k];
            var bankEnd = (p / BankSize + 1) * BankSize;
            segEnd[p] = k + 1 < distinct.Length && distinct[k + 1] < bankEnd ? distinct[k + 1] : bankEnd;
        }

        var first = new Dictionary<int, int>();
        for (var i = 0; i < n; i++)
        {
            var p = pos[i];
            var shared = first.TryGetValue(p, out var f) ? f : (int?)null;
            first.TryAdd(p, i);
            bank.Scripts.Add(new MapScript
            {
                Id = i, Bank = p / BankSize, Start = p % BankSize, SharedWith = shared,
                Bytes = shared is null ? blob[p..segEnd[p]].ToArray() : [], OriginalLength = segEnd[p] - p,
            });
        }

        // what the scripts do not cover (bank 0, the header with its two tables, free space)
        var covered = distinct.Select(p => (p, segEnd[p])).OrderBy(c => c.p).ToList();
        var cur = 0;
        foreach (var (a, e) in covered)
        {
            if (a > cur)
            {
                bank.Rest.Add((cur, blob[cur..a].ToArray()));
            }

            cur = Math.Max(cur, e);
        }

        if (cur < blob.Length)
        {
            bank.Rest.Add((cur, blob[cur..].ToArray()));
        }

        return bank;
    }

    /// <summary>A new script (the next id; NPC events are 12 bits, so up to 4096 scripts).</summary>
    public MapScript Add(byte[] bytes)
    {
        if (Scripts.Count >= 0x1000)
        {
            throw new InvalidOperationException("NPC events are 12 bits: 4096 scripts at most.");
        }

        var s = new MapScript { Id = Scripts.Count, Bank = -1, Start = 0, Bytes = bytes, OriginalLength = 0 };
        Scripts.Add(s);
        return s;
    }

    /// <summary>
    /// The block back: the rest, each script in its place (or in a new bank if it grew), the two tables. With new
    /// scripts the two tables grow in place at the start of bank 1 (read_map_script_byte reads them from there), and
    /// the scripts they now cover move to the new banks.
    /// </summary>
    public byte[] Build()
    {
        var blob = new byte[BlobLength];
        foreach (var (at, bytes) in Rest)
        {
            bytes.CopyTo(blob, at);
        }

        var n = Scripts.Count;
        var banksTable = n == OriginalCount ? BanksTable : OffsetsTable + 2 * n;
        var tablesEnd = BankSize + banksTable + n;         // block offset where the tables end
        var newBank = Math.Max(BlobLength / BankSize, Scripts.Max(s => s.Bank) + 1) - 1;
        var newPos = BankSize;                 // no new bank open yet
        var placed = new Dictionary<int, (int Bank, int Start)>();
        foreach (var s in Scripts.Where(s => s.SharedWith is null))
        {
            var at = s.Bank * BankSize + s.Start;
            if (s.Bytes.Length <= s.OriginalLength && s.OriginalLength > 0 && (n == OriginalCount || at >= tablesEnd))
            {
                s.Bytes.CopyTo(blob, s.Bank * BankSize + s.Start);
                placed[s.Id] = (s.Bank, s.Start);
                continue;
            }

            if (newPos + s.Bytes.Length > BankSize)
            {
                newBank++;
                newPos = 0;
            }

            if (newBank > 0xFF)
            {
                throw new InvalidOperationException("The script banks are numbered by a byte: no room for more scripts.");
            }

            if ((newBank + 1) * BankSize > blob.Length)          // the block grows by whole banks
            {
                Array.Resize(ref blob, (newBank + 1) * BankSize);
            }

            s.Bytes.CopyTo(blob, newBank * BankSize + newPos);
            placed[s.Id] = (newBank, newPos);
            newPos += s.Bytes.Length;
        }

        for (var i = 0; i < n; i++)
        {
            var s = Scripts[i];
            var (b, st) = placed[s.SharedWith ?? s.Id];
            var v = st + 0x4000;
            blob[BankSize + OffsetsTable + 2 * i] = (byte)v;
            blob[BankSize + OffsetsTable + 2 * i + 1] = (byte)(v >> 8);
            blob[BankSize + banksTable + i] = (byte)b;
        }

        blob[2] = (byte)(banksTable + 0x4000);
        blob[3] = (byte)((banksTable + 0x4000) >> 8);

        return blob;
    }
}
