using System.Buffers.Binary;
using System.Globalization;
using System.Text;

namespace Medabots.Data.Text;

/// <summary>One entry of a bank table: a message, the same message as an earlier entry, or a word that is not a message.</summary>
public sealed class TextEntry
{
    public int Id { get; init; }
    public int At { get; init; }                   // ROM offset of the message (-1 = new or moved; Raw = not a message)
    public uint? Raw { get; init; }                // a word kept as it is (not a pointer into the text)
    public int? SameAs { get; init; }              // an earlier entry of the bank that points to the same message
    public byte[] Bytes { get; set; } = [];        // the message, up to and including its FF mode
    public int Room { get; init; }                 // how many bytes it may take in place (up to the next message)
}

public sealed class TextBank
{
    public int Index { get; init; }                // gTextBankTables index (the script's bank byte minus 2)
    public int TableAt { get; init; }
    public List<TextEntry> Entries { get; } = [];

    /// <summary>A new message at the end of the bank (the build puts it after the tables).</summary>
    public TextEntry Add(byte[] bytes)
    {
        var e = new TextEntry { Id = Entries.Count, At = -1, Bytes = bytes };
        Entries.Add(e);
        return e;
    }
}

/// <summary>
/// The game's messages (Rokusho US layout): gTextBankTables (0x47E45C) holds 16 tables of pointers (0x479E2C–0x47E45C);
/// the messages they point to sit at 0x414D68–0x479E2C. Project files: data/text/bank_NN.txt, one message per entry:
/// <code>
/// @23
/// Hello!
/// &lt;page&gt;
/// @24 = @23             (the same message as entry 23)
/// @389 word 0x00000000  (not a message: the word stays as it is)
/// </code>
/// </summary>
public sealed class TextBanks
{
    public const int BankTables = 0x47E45C, BankCount = 16, TablesStart = 0x479E2C, StringsStart = 0x414D68;
    private const int Gba = 0x08000000;

    public List<TextBank> Banks { get; } = [];

    public static TextBanks Extract(ReadOnlySpan<byte> rom)
    {
        var tables = new int[BankCount + 1];
        for (var i = 0; i < BankCount; i++)
        {
            tables[i] = BinaryPrimitives.ReadInt32LittleEndian(rom[(BankTables + 4 * i)..]) - Gba;
        }

        tables[BankCount] = BankTables;

        // every message start, to know how much room each one has
        var starts = new SortedSet<int>();
        for (var i = 0; i < BankCount; i++)
        {
            for (var p = tables[i]; p < tables[i + 1]; p += 4)
            {
                var v = BinaryPrimitives.ReadInt32LittleEndian(rom[p..]) - Gba;
                if (v is >= StringsStart and < TablesStart)
                {
                    starts.Add(v);
                }
            }
        }

        var all = starts.ToArray();
        var next = new Dictionary<int, int>();
        for (var k = 0; k < all.Length; k++)
        {
            next[all[k]] = k + 1 < all.Length ? all[k + 1] : TablesStart;
        }

        var set = new TextBanks();
        for (var i = 0; i < BankCount; i++)
        {
            var bank = new TextBank { Index = i, TableAt = tables[i] };
            var first = new Dictionary<int, int>();
            for (int p = tables[i], id = 0; p < tables[i + 1]; p += 4, id++)
            {
                var word = BinaryPrimitives.ReadUInt32LittleEndian(rom[p..]);
                var v = (int)(word - Gba);
                if (word < Gba || v is < StringsStart or >= TablesStart)
                {
                    bank.Entries.Add(new TextEntry { Id = id, At = -1, Raw = word });
                    continue;
                }

                if (first.TryGetValue(v, out var f))
                {
                    bank.Entries.Add(new TextEntry { Id = id, At = v, SameAs = f });
                    continue;
                }

                first[v] = id;
                var room = next[v] - v;
                var len = Math.Min(TextCodec.Length(rom.Slice(v, room), 0), room);
                bank.Entries.Add(new TextEntry { Id = id, At = v, Bytes = rom.Slice(v, len).ToArray(), Room = room });
            }

            set.Banks.Add(bank);
        }

        return set;
    }

    public static string FileName(int bank) => $"bank_{bank:D2}.txt";

    public static string Serialize(TextBank bank)
    {
        var sb = new StringBuilder();
        sb.Append($"; bank {bank.Index}: in a script, message {bank.Index + 2}, <id>\n");
        foreach (var e in bank.Entries)
        {
            if (e.Raw is { } w)
            {
                sb.Append($"@{e.Id} word 0x{w:X8}\n");
            }
            else if (e.SameAs is { } s)
            {
                sb.Append($"@{e.Id} = @{s}\n");
            }
            else
            {
                sb.Append($"@{e.Id}\n").Append(TextCodec.Decode(e.Bytes)).Append('\n');
            }
        }

        return sb.ToString();
    }

    /// <summary>Reads a bank file over the bank extracted from the ROM: messages get the file's text.</summary>
    public static void Apply(TextBank bank, string text, string where)
    {
        var byId = bank.Entries.ToDictionary(e => e.Id);
        var lines = text.Replace("\r", "").Split('\n');
        int? cur = null;
        var body = new List<string>();

        void Flush()
        {
            if (cur is not { } id)
            {
                return;
            }

            while (body.Count > 0 && body[^1].Length == 0)
            {
                body.RemoveAt(body.Count - 1);
            }

            if (!byId.ContainsKey(id) && id == bank.Entries.Count)
            {
                byId[id] = bank.Add([0xFF, 0x00]);        // a message the game did not have: the next id of the bank
            }

            if (!byId.TryGetValue(id, out var e) || e.Raw is not null || e.SameAs is not null)
            {
                throw new FormatException($"{where}: @{id} is not a message of bank {bank.Index}");
            }

            e.Bytes = TextCodec.Encode(string.Join('\n', body), $"{where} @{id}");
            body.Clear();
            cur = null;
        }

        foreach (var line in lines)
        {
            if (line.StartsWith('@'))
            {
                Flush();
                var head = line.Trim();
                var sp = head.IndexOf(' ');
                var id = int.Parse(sp < 0 ? head[1..] : head[1..sp], NumberStyles.Integer, CultureInfo.InvariantCulture);
                if (sp < 0)
                {
                    cur = id;
                }

                continue;                             // "@n = @m" and "@n word ..." keep what the game has
            }

            if (cur is null)
            {
                continue;                             // comments before the first entry
            }

            body.Add(line);
        }

        Flush();
    }
}
