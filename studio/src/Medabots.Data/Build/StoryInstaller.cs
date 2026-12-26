using System.Text;
using Medabots.Data.Scripts;
using Medabots.Data.Text;

namespace Medabots.Data.Build;

/// <summary>
/// Puts the project's map scripts and messages into the engine tree (Rokusho US layout):
/// <list type="bullet">
/// <item>gMapScripts (graphics/graphics_08590000.s) includes asm/gen/map_scripts.bin, the block built by
///   <see cref="ScriptBank.Build"/> (scripts that grew go to new banks at its end).</item>
/// <item>the messages and the 16 bank tables (0x414D68–0x47E45C) become asm/text_data.s: the messages as
///   asm/gen/text_strings.bin (changed ones in place while they fit), the tables as .4byte, and the messages that
///   grew after the tables. The template is split once (data_08414394.s / data_0847E45C.s and their pointer lists).</item>
/// </list>
/// Untouched, both give the game's bytes back (make compare).
/// </summary>
public static class StoryInstaller
{
    private const string Nl = "\n";
    private const string Tab = "\t";
    private const string TextAsm = "asm/text_data.s";
    private const string ScriptsBin = "asm/gen/map_scripts.bin";
    private const string StringsBin = "asm/gen/text_strings.bin";

    public static void Install(string tree, ScriptBank scripts, TextBanks text)
    {
        Directory.CreateDirectory(Path.Combine(tree, "asm", "gen"));
        InstallScripts(tree, scripts);
        PrepareText(tree);
        InstallText(tree, text);
    }

    private static string Read(string path) => File.ReadAllText(path).Replace(((char)13).ToString(), "");

    /// <summary>Writes the file; when the bytes are new, touches <paramref name="dependent"/> so make assembles it again.</summary>
    private static void WriteBin(string path, byte[] data, string dependent)
    {
        if (File.Exists(path) && File.ReadAllBytes(path).AsSpan().SequenceEqual(data))
        {
            return;
        }

        File.WriteAllBytes(path, data);
        if (File.Exists(dependent))
        {
            File.SetLastWriteTimeUtc(dependent, DateTime.UtcNow);
        }
    }

    // ---- scripts ----

    private static void InstallScripts(string tree, ScriptBank scripts)
    {
        var stub = Path.Combine(tree, "graphics", "graphics_08590000.s");
        var s = Read(stub);
        var old = $".incbin \"baserom.gba\", 0x{ScriptBank.BlobAt:X}, 0x{ScriptBank.BlobLength:X}";
        // "@ offset, size": the baserom span the file replaces (label_data.py keeps counting from there; the file may grow)
        var now = $".incbin \"{ScriptsBin}\" @ 0x{ScriptBank.BlobAt:X}, 0x{ScriptBank.BlobLength:X}";
        var early = $".incbin \"{ScriptsBin}\"{Nl}";        // trees prepared before the span was written
        if (s.Contains(old))
        {
            File.WriteAllText(stub, s.Replace(old, now));
        }
        else if (s.Contains(early))
        {
            File.WriteAllText(stub, s.Replace(early, now + Nl));
        }
        else if (!s.Contains(now))
        {
            throw new InvalidDataException("graphics_08590000.s: gMapScripts is not as expected.");
        }

        WriteBin(Path.Combine(tree, ScriptsBin), scripts.Build(), stub);
    }

    // ---- text: template preparation (first run) ----

    private static void PrepareText(string tree)
    {
        var ldPath = Path.Combine(tree, "ld_script.ld");
        var ld = Read(ldPath);
        var obj = "build/asm/text_data.o(.rodata);";
        if (ld.Contains(obj))
        {
            return;
        }

        var ds = Path.Combine(tree, "data", "data_08414394.s");
        var lines = Read(ds).Split(Nl).ToList();
        var oldBin = $"{Tab}.incbin \"baserom.gba\", 0x414968, 0x69AF4";
        var i0 = lines.IndexOf(oldBin);
        var i1 = lines.IndexOf($"{Tab}.global gTextBankTables");
        if (i0 < 0 || i1 < 0)
        {
            throw new InvalidDataException("The template's data_08414394.s is not as expected (gTextTable / gTextBankTables).");
        }

        lines[i0] = $"{Tab}.incbin \"baserom.gba\", 0x414968, 0x{TextBanks.StringsStart - 0x414968:X}";
        File.WriteAllText(Path.Combine(tree, "data", "data_0847E45C.s"), string.Join(Nl, new[] { $"{Tab}.section .rodata", "" }.Concat(lines[i1..])));
        File.WriteAllText(ds, string.Join(Nl, lines[..i1]) + Nl);

        // pointer words: the text's own go (the generator writes them), the ones after it move to the new stub, and the
        // pointers of gTextBankTables name the tables of asm/text_data.s
        var ptrs = Path.Combine(tree, "config", "data_ptrs");
        var tsv = Path.Combine(ptrs, "data_data_08414394.tsv");
        var all = Read(tsv).Split(Nl).Where(l => l.Length > 0).ToList();
        long At(string l) => Convert.ToInt64(l.Split(Tab)[0], 16) - 0x08000000;
        var keep = all.Where(l => l.StartsWith('#') || At(l) < TextBanks.StringsStart).ToList();
        var moved = all.Where(l => !l.StartsWith('#') && At(l) >= TextBanks.BankTables).Select(l =>
        {
            var at = At(l);
            return at < TextBanks.BankTables + 4 * TextBanks.BankCount
                ? $"{l.Split(Tab)[0]}{Tab}sTextBank_{(at - TextBanks.BankTables) / 4:D2}"
                : l;
        }).ToList();
        File.WriteAllText(tsv, string.Join(Nl, keep) + Nl);
        File.WriteAllText(Path.Combine(ptrs, "data_data_0847E45C.tsv"),
            string.Join(Nl, new[] { "# ROM address of a pointer word in the stub, and the symbol it points to" }.Concat(moved)) + Nl);

        const string a = "build/data/data_08414394.o(.rodata);";
        var i = ld.IndexOf(a, StringComparison.Ordinal);
        if (i < 0)
        {
            throw new InvalidDataException($"'{a}' not found in ld_script.ld");
        }

        ld = ld[..(i + a.Length)] + $"{Nl}        {obj}{Nl}        build/data/data_0847E45C.o(.rodata);" + ld[(i + a.Length)..];
        File.WriteAllText(ldPath, ld);
    }

    // ---- text ----

    private static void InstallText(string tree, TextBanks text)
    {
        var rom = File.ReadAllBytes(Path.Combine(tree, "baserom.gba"));
        var strings = rom[TextBanks.StringsStart..TextBanks.TablesStart];
        var sb = new StringBuilder($"{Tab}.section .rodata{Nl}{Nl}@ generated by mbtool (Meda2Studio) from data/text: do not edit{Nl}");
        sb.Append($"sTextStrings:{Nl}{Tab}.incbin \"{StringsBin}\"{Nl}");
        var moved = new StringBuilder();
        foreach (var bank in text.Banks)
        {
            sb.Append($"{Tab}.global sTextBank_{bank.Index:D2}{Nl}sTextBank_{bank.Index:D2}:{Nl}");
            var label = new Dictionary<int, string>();
            foreach (var e in bank.Entries)
            {
                if (e.Raw is { } w)
                {
                    sb.Append($"{Tab}.4byte 0x{w:X8}{Nl}");
                    continue;
                }

                if (e.SameAs is { } same)
                {
                    sb.Append($"{Tab}.4byte {label[same]}{Nl}");
                    continue;
                }

                string where;
                if (e.At >= 0 && e.Bytes.Length <= e.Room)
                {
                    e.Bytes.CopyTo(strings, e.At - TextBanks.StringsStart);
                    where = $"sTextStrings+0x{e.At - TextBanks.StringsStart:X}";
                }
                else
                {
                    where = $"sText_{bank.Index:D2}_{e.Id:D3}";
                    moved.Append($"{where}:{Nl}");
                    for (var k = 0; k < e.Bytes.Length; k += 16)
                    {
                        moved.Append($"{Tab}.byte ").AppendJoin(", ", e.Bytes.Skip(k).Take(16)).Append(Nl);
                    }
                }

                label[e.Id] = where;
                sb.Append($"{Tab}.4byte {where}{Nl}");
            }
        }

        if (moved.Length > 0)
        {
            sb.Append(moved).Append($"{Tab}.align 2{Nl}");
        }

        var asm = Path.Combine(tree, TextAsm);
        var content = sb.ToString();
        WriteBin(Path.Combine(tree, StringsBin), strings, asm);
        if (!File.Exists(asm) || Read(asm) != content)
        {
            File.WriteAllText(asm, content);
        }
    }
}
