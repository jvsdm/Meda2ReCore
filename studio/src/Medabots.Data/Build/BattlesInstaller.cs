using Medabots.Data.Database;
using Medabots.Data.Mods;
using Medabots.Data.Rom;

namespace Medabots.Data.Build;

/// <summary>
/// Puts the project's Robattles (data/battles/NNN.json, the same file as a Meda2 ReCore mod's) into the engine tree
/// (Rokusho US layout): the 246 records of 0x28 bytes (0x3BF390, the incbin before gEncounterSetups) become
/// asm/gen/encounter_setups.bin with each file's battle over the game's. Same size and place: the pointer table
/// stays. Without files it gives the game's bytes back (make compare).
/// </summary>
public static class BattlesInstaller
{
    public const int RecordsAt = 0x3BF390;
    public const int RecordsSize = ModBattles.GameBattles * 0x28; // 0x2670
    private const string Bin = "asm/gen/encounter_setups.bin";
    private static readonly string GameLine = $".incbin \"baserom.gba\", 0x{RecordsAt:X}, 0x{RecordsSize:X}";
    // "@ offset, size": the span of the ROM it stands for (tools/scripts/label_data.py keeps the stub's chunks contiguous)
    private static readonly string OurLine = $".incbin \"{Bin}\" @ 0x{RecordsAt:X}, 0x{RecordsSize:X}";

    /// <summary>The records block: the game's, each battle file's over it. Errors (CheckRom) stop the build.</summary>
    public static byte[] Records(ReadOnlySpan<byte> rom, string projectRoot, MedabotDatabase db)
    {
        var block = rom.Slice(RecordsAt, RecordsSize).ToArray();
        var data = ModBattles.RomDataRoot(projectRoot);
        var game = ModBattles.ReadGame(rom);
        foreach (var id in ModBattles.Ids(data))
        {
            var battle = ModBattles.Load(data, id);
            if (ModBattles.CheckRom(battle, db, id) is { } error)
            {
                throw new InvalidDataException($"data/battles/{id:D3}.json: {error}");
            }

            // the game's pointer for this battle names its record; they are in order, but follow the table
            var p = BitConverter.ToInt32(rom.Slice(ModBattles.TableAt + 4 * id, 4)) - AreaTables.GbaRomBase - RecordsAt;
            if (p < 0 || p + 0x28 > RecordsSize)
            {
                throw new InvalidDataException($"battle {id}: its record is not in the block at 0x{RecordsAt:X}");
            }

            ModBattles.Encode(game[id], battle, db).CopyTo(block, p);
        }

        return block;
    }

    public static void Install(string tree, MedabotDatabase db)
    {
        var rom = File.ReadAllBytes(Path.Combine(tree, "baserom.gba"));
        var block = Records(rom, tree, db);
        Directory.CreateDirectory(Path.Combine(tree, "asm", "gen"));

        // the data file that holds the records (data_083AB9D0.s, or its tail once the database split it)
        string? holder = null;
        foreach (var f in Directory.GetFiles(Path.Combine(tree, "data"), "*.s"))
        {
            var t = File.ReadAllText(f);
            if (t.Contains(GameLine, StringComparison.Ordinal))
            {
                File.WriteAllText(f, t.Replace(GameLine, OurLine, StringComparison.Ordinal));
                holder = f;
                break;
            }

            if (t.Contains(OurLine, StringComparison.Ordinal))
            {
                holder = f;
                break;
            }
        }

        if (holder is null)
        {
            throw new InvalidDataException($"the Robattle records ({GameLine}) are in no data/*.s of the tree");
        }

        var bin = Path.Combine(tree, Bin);
        if (File.Exists(bin) && File.ReadAllBytes(bin).AsSpan().SequenceEqual(block))
        {
            return;
        }

        File.WriteAllBytes(bin, block);
        File.SetLastWriteTimeUtc(holder, DateTime.UtcNow); // make assembles it again
    }
}
