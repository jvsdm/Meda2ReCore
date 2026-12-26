using System.Buffers.Binary;
using System.Text;
using Medabots.Data.Maps;
using Medabots.Data.Rom;

namespace Medabots.Data.Build;

/// <summary>
/// Puts the areas of a project into a decomp tree (the template: decomp branch main + this generator, ARQUITETURA.md A3).
/// Port of Medabots/tools/maps_build.py (ours), for the Rokusho US layout:
/// <list type="bullet">
/// <item>region A (0x3F8B74–0x414394) and region B (0x47ED40–0x483AA0) become asm/maps_area_data.s and
///   asm/maps_npc_data.s: the game's labels, the per-area pointer tables and each area's records; what is not area data
///   stays .incbin, with words that point inside the region rewritten relative to it (so the region can move);</item>
/// <item>the five one-value-per-area tables become .byte lines inside their stubs;</item>
/// <item>the graphics blobs inside gVehicleIconBlankTiles become graphics/maps/&lt;name&gt; files with a label each, and the
///   game's pointers into that block become label+offset.</item>
/// </list>
/// The first run also prepares the template (splits the stubs, the pointer .tsv files and the ld_script); later runs only
/// rewrite the generated pieces. Data that grew goes to the end of its region.
/// </summary>
public static class MapsInstaller
{
    private const string Nl = "\n";
    private const string Tab = "\t";
    private const int Gba = 0x08000000;

    private sealed record Region(string Name, string File, int Start, int End, (string Label, int At)[] Labels);

    private static readonly Region A = new("area", "asm/maps_area_data.s", 0x3F8B74, 0x414394,
    [
        ("gAreaMapSizes", 0x3F8B74), ("gAreaBgTiles", 0x3F8CF4), ("gAreaAnimBgTiles", 0x3F8FF4), ("gAreaBgTilemaps", 0x3F92F4),
        ("gAreaBgPalettes", 0x3F9BF4), ("gAreaCollisionMaps", 0x4045A8), ("gAreaTileAnims", 0x4096F4), ("gAreaExits", 0x40FAF4),
        ("gRoomExitMessages", 0x411D54), ("gAreaWarps", 0x413114), ("gAreaSpriteSheetIds", 0x413514),
    ]);

    private static readonly Region B = new("npc", "asm/maps_npc_data.s", 0x47ED40, 0x483AA0,
        [("gData_08480000", 0x480000), ("gAreaNpcRecords", 0x4837A0)]);

    private static readonly (string Table, AreaDataKind Kind, string Label)[] DataKinds =
    [
        ("gAreaCollisionMaps", AreaDataKind.Collision, "Collision"), ("gAreaTileAnims", AreaDataKind.TileAnim, "TileAnim"),
        ("gAreaExits", AreaDataKind.Exits, "Exits"), ("gAreaWarps", AreaDataKind.Warps, "Warps"),
        ("gAreaSpriteSheetIds", AreaDataKind.SpriteSheets, "Sprites"), ("gAreaNpcRecords", AreaDataKind.Npcs, "Npcs"),
    ];

    private static readonly (string Label, int At, int Size, Func<Area, byte[]> Values)[] Inline =
    [
        ("gAreaBattleSettings", 0x3BEA90, 0x600, a => a.BattleSettings),
        ("gAreaRandomEncounters", 0x3BF090, 0x2970, a => a.EncounterGroups),
        ("gAreaTypes", 0x3D29EB, 0xC0, a => [a.Type]),
        ("gAreaSongs", 0x47EB80, 0xC0, a => [a.Song]),
        ("gAreaTownMapPlace", 0x483CE0, 0xC0, a => [a.TownMapPlace]),
    ];

    private const int OriginalAreaCount = 192;
    private const string GfxBlockLabel = "gVehicleIconBlankTiles";
    private const int GfxBlockStart = 0x5FAA98, GfxBlockLength = 0x16A218;
    private const string TablesAsm = "asm/maps_area_tables.s";

    public static void Install(string tree, AreaSet set)
    {
        if (set.BaseGameId != "rokusho-us")
        {
            throw new NotSupportedException($"The map generator knows the Rokusho US layout only ({set.BaseGameId}).");
        }

        var rom = File.ReadAllBytes(Path.Combine(tree, "baserom.gba"));
        foreach (var region in new[] { A, B })
        {
            PrepareTemplate(tree, region);
            File.WriteAllText(Path.Combine(tree, region.File), EmitRegion(set, rom, region));
        }

        InstallInline(tree, set);
        InstallGfx(tree, set);
    }

    // ---- regions ----

    private static string ByteLines(ReadOnlySpan<byte> data)
    {
        var sb = new StringBuilder();
        for (var i = 0; i < data.Length; i += 16)
        {
            var row = data.Slice(i, Math.Min(16, data.Length - i));
            sb.Append(Tab).Append(".byte ");
            for (var k = 0; k < row.Length; k++)
            {
                sb.Append(k == 0 ? "" : ", ").Append(row[k]);
            }

            sb.Append(Nl);
        }

        return sb.ToString();
    }

    private static string Gfx(string? name) => name is null ? "0" : $"sAreaGfx_{name}";

    private sealed record Item(int At, int Length, string? Text, byte[]? Data, string? Label);

    private static string EmitRegion(AreaSet set, byte[] rom, Region region)
    {
        var areas = set.Areas;
        var n = OriginalAreaCount;              // the game's slots; tables of a project with new maps run longer
        var addr = region.Labels.ToDictionary(l => l.Label, l => l.At);
        var items = new List<Item>();
        if (addr.TryGetValue("gAreaMapSizes", out var sizes))
        {
            var bytes = areas.SelectMany(a => new[] { (byte)a.Width, (byte)a.Height }).Concat(areas.Count % 2 == 1 ? new byte[2] : []).ToArray();
            items.Add(new Item(sizes, 2 * n, ByteLines(bytes), null, null));
            items.Add(new Item(addr["gAreaBgTiles"], 4 * n, string.Concat(areas.Select(a => $"{Tab}.4byte {Gfx(a.Tiles)}{Nl}")), null, null));
            items.Add(new Item(addr["gAreaAnimBgTiles"], 4 * n, string.Concat(areas.Select(a => $"{Tab}.4byte {Gfx(a.AnimTiles)}{Nl}")), null, null));
            items.Add(new Item(addr["gAreaBgTilemaps"], 12 * n, string.Concat(areas.Select(a =>
                $"{Tab}.4byte {Gfx(a.Tilemaps[0])}, {Gfx(a.Tilemaps[1])}, {Gfx(a.Tilemaps[2])}{Nl}")), null, null));
        }

        if (addr.TryGetValue("gAreaBgPalettes", out var palettes))
        {
            items.Add(new Item(palettes, 4 * n, string.Concat(areas.Select(a => $"{Tab}.4byte {Gfx(a.Palette)}{Nl}")), null, null));
        }

        foreach (var (table, kind, label) in DataKinds)
        {
            foreach (var s in set.Segments.Where(s => s.Kind == kind && region.Start <= s.At && s.At < region.End))
            {
                items.Add(new Item(s.At, s.Length, null, AreaCodec.Serialize(areas[s.Owner], kind), $"sArea{label}{s.Owner:D3}"));
            }

            if (addr.TryGetValue(table, out var at))
            {
                items.Add(new Item(at, 4 * n, string.Concat(areas.Select(a =>
                    $"{Tab}.4byte sArea{label}{(a.Owners.TryGetValue(kind, out var o) ? o : a.Id):D3}{Nl}")), null, null));
            }
        }

        items = items.OrderBy(i => i.At).ToList();
        var marks = new LinkedList<(string Label, int At)>(region.Labels.OrderBy(l => l.At));
        var outText = new StringBuilder($"{Tab}.section .rodata{Nl}{Nl}@ generated by mbtool (Meda2Studio) from the project's areas: do not edit{Nl}");
        var baseLabel = $"sMapsRegion_{region.Name}";
        outText.Append($"{baseLabel}:{Nl}");
        var cur = region.Start;

        void Label(string name) => outText.Append($"{Tab}.global {name}{Nl}{name}:{Nl}");

        void Incbin(int a, int b)
        {
            var p = a;
            for (var w = (a + 3) / 4 * 4; w <= b - 4; w += 4)
            {
                var v = BinaryPrimitives.ReadUInt32LittleEndian(rom.AsSpan(w));
                if (Gba + region.Start <= v && v < Gba + region.End)
                {
                    if (w > p)
                    {
                        outText.Append($"{Tab}.incbin \"baserom.gba\", 0x{p:X}, 0x{w - p:X}{Nl}");
                    }

                    outText.Append($"{Tab}.4byte {baseLabel}+0x{v - Gba - region.Start:X}{Nl}");
                    p = w + 4;
                }
            }

            if (b > p)
            {
                outText.Append($"{Tab}.incbin \"baserom.gba\", 0x{p:X}, 0x{b - p:X}{Nl}");
            }
        }

        void Gap(int to)
        {
            while (marks.First is { } m && cur <= m.Value.At && m.Value.At < to)
            {
                marks.RemoveFirst();
                if (m.Value.At > cur)
                {
                    Incbin(cur, m.Value.At);
                    cur = m.Value.At;
                }

                Label(m.Value.Label);
            }

            if (to > cur)
            {
                Incbin(cur, to);
                cur = to;
            }
        }

        var grown = new List<Item>();
        foreach (var item in items)
        {
            if (item.At < cur)
            {
                throw new InvalidDataException($"Overlap at 0x{item.At:X} (current 0x{cur:X}).");
            }

            if (item.Data is not null && item.Data.Length > item.Length)
            {
                grown.Add(item);
                continue;
            }

            Gap(item.At);
            while (marks.First is { } m && m.Value.At == item.At)
            {
                marks.RemoveFirst();
                Label(m.Value.Label);
            }

            if (item.Text is not null)
            {
                outText.Append(item.Text);
                cur = item.At + item.Length;
                continue;
            }

            outText.Append($"{item.Label}:{Nl}");
            var data = item.Data!.AsSpan();
            var pos = item.At;
            while (marks.First is { } m && pos < m.Value.At && m.Value.At < item.At + item.Data!.Length)
            {
                marks.RemoveFirst();                     // a game label in the middle of the data: split there
                outText.Append(ByteLines(data[..(m.Value.At - pos)]));
                Label(m.Value.Label);
                data = data[(m.Value.At - pos)..];
                pos = m.Value.At;
            }

            outText.Append(ByteLines(data));
            cur = item.At + item.Data!.Length;
        }

        Gap(region.End);
        if (marks.Count > 0)
        {
            throw new InvalidDataException($"Labels did not fit in region {region.Name}: {string.Join(", ", marks.Select(m => m.Label))}");
        }

        var extra = false;
        foreach (var g in grown)
        {
            extra = true;
            outText.Append($"{Tab}.align 2{Nl}{g.Label}:{Nl}").Append(ByteLines(g.Data));
        }

        // data the game did not have (a new area, or one that stopped sharing): at the end of the region
        foreach (var (table, kind, label) in DataKinds)
        {
            if (!addr.ContainsKey(table))
            {
                continue;
            }

            var had = set.Segments.Where(s => s.Kind == kind).Select(s => s.Owner).ToHashSet();
            foreach (var a in areas.Where(a => a.Owns(kind) && !had.Contains(a.Id)))
            {
                extra = true;
                outText.Append($"{Tab}.align 2{Nl}sArea{label}{a.Id:D3}:{Nl}").Append(ByteLines(AreaCodec.Serialize(a, kind)));
            }
        }

        if (region == A)
        {
            foreach (var g in set.Gfx.Where(g => g.At < 0))     // graphics the game did not have (layers of a new map)
            {
                extra = true;
                outText.Append($"{Tab}.align 2{Nl}{Tab}.global sAreaGfx_{g.Name}{Nl}sAreaGfx_{g.Name}:{Nl}");
                outText.Append($"{Tab}.incbin \"graphics/maps/{g.Name}.{Ext(g)}\"{Nl}");
            }
        }

        if (extra || areas.Count > n)
        {
            outText.Append($"{Tab}.align 2{Nl}");
        }

        return outText.ToString();
    }

    // ---- template preparation (first run) ----

    // trees checked out on Windows may have CRLF; the generator reads with LF (as Python's text mode did) and writes LF
    private static string Read(string path) => File.ReadAllText(path).Replace(((char)13).ToString(), "");

    private static List<string> Lines(string path) => Read(path).Split(Nl).ToList();

    private static void Save(string path, IEnumerable<string> lines) => File.WriteAllText(path, string.Join(Nl, lines));

    private static void DropPointers(string tsv, int lo, int hi)
    {
        Save(tsv, Lines(tsv).Where(l => l.Length == 0 || l.StartsWith('#') || !InRange(l, lo, hi)));
    }

    private static bool InRange(string tsvLine, int lo, int hi)
    {
        var at = Convert.ToInt64(tsvLine.Split(Tab)[0], 16) - Gba;
        return lo <= at && at < hi;
    }

    private static void PrepareTemplate(string tree, Region region)
    {
        var ldPath = Path.Combine(tree, "ld_script.ld");
        var ld = Read(ldPath);
        var obj = "build/" + region.File.Replace(".s", ".o") + "(.rodata);";
        if (ld.Contains(obj))
        {
            return;
        }

        var ptrs = Path.Combine(tree, "config", "data_ptrs");
        if (region == A)
        {
            var ds = Path.Combine(tree, "data", "data_083AB9D0.s");
            var lines = Lines(ds);
            var i0 = lines.IndexOf($"{Tab}.global gAreaMapSizes");
            var i1 = lines.IndexOf($"{Tab}.global gSpriteSheetVariantTables");
            Save(ds, lines[..i0].Append(""));
            Save(Path.Combine(tree, "data", "data_08414394.s"), new[] { $"{Tab}.section .rodata", "" }.Concat(lines[i1..]));
            var tsv = Path.Combine(ptrs, "data_data_083AB9D0.tsv");
            var rest = Lines(tsv).Where(l => l.Length > 0 && !l.StartsWith('#') && Convert.ToInt64(l.Split(Tab)[0], 16) - Gba >= region.End).ToList();
            DropPointers(tsv, region.Start, 0x10000000);
            File.WriteAllText(Path.Combine(ptrs, "data_data_08414394.tsv"),
                string.Join(Nl, new[] { "# ROM address of a pointer word in the stub, and the symbol it points to" }.Concat(rest)) + Nl);
            const string a = "build/data/data_083AB9D0.o(.rodata);";
            ld = ReplaceFirst(ld, a, $"{a}{Nl}        {obj}{Nl}        build/data/data_08414394.o(.rodata);");
        }
        else
        {
            var ds = Path.Combine(tree, "data", "data_08414394.s");
            var s = Read(ds);
            const string old = ".incbin \"baserom.gba\", 0x47ECC0, 0x1340";
            if (!s.Contains(old))
            {
                throw new InvalidDataException("The template's data_08414394.s is not as expected (gFieldEffectObjTiles).");
            }

            File.WriteAllText(ds, s.Replace(old, $".incbin \"baserom.gba\", 0x47ECC0, 0x{region.Start - 0x47ECC0:X}"));
            var d2 = Path.Combine(tree, "data", "data_08480000.s");
            var lines = Lines(d2);
            var i1 = lines.IndexOf($"{Tab}.global gMenuDigitPalette");
            Save(d2, new[] { $"{Tab}.section .rodata", "" }.Concat(lines[i1..]));
            DropPointers(Path.Combine(ptrs, "data_data_08414394.tsv"), region.Start, region.End);
            DropPointers(Path.Combine(ptrs, "data_data_08480000.tsv"), region.Start, region.End);
            const string a = "build/data/data_08480000.o(.rodata);";
            ld = ReplaceFirst(ld, a, $"{obj}{Nl}        {a}");
            var tablesObj = "build/" + TablesAsm.Replace(".s", ".o") + "(.rodata);";
            ld = ReplaceFirst(ld, obj, $"{obj}{Nl}        {tablesObj}");
        }

        File.WriteAllText(ldPath, ld);
    }

    private static string ReplaceFirst(string text, string find, string with)
    {
        var i = text.IndexOf(find, StringComparison.Ordinal);
        return i < 0 ? throw new InvalidDataException($"'{find}' not found") : text[..i] + with + text[(i + find.Length)..];
    }

    // ---- one value per area ----

    private static void InstallInline(string tree, AreaSet set)
    {
        var stubs = Directory.GetFiles(Path.Combine(tree, "data"), "*.s");
        var moved = new System.Text.StringBuilder();
        foreach (var (label, at, size, values) in Inline)
        {
            var table = set.Areas.Take(OriginalAreaCount).SelectMany(values).ToArray();
            var extra = set.Areas.Skip(OriginalAreaCount).SelectMany(values).ToArray();
            // with new maps the code reads the whole table under the game's label in maps_area_tables.s; the old place
            // keeps the game's values as sOrig_<label> (pointers to data after the table use label+offset)
            var here = extra.Length > 0 ? $"sOrig_{label}" : label;
            var file = stubs.First(f => Read(f).Contains($"{Nl}{label}:{Nl}") || Read(f).Contains($"{Nl}sOrig_{label}:{Nl}"));
            var lines = Lines(file);
            var name = lines.Contains($"{label}:") ? label : $"sOrig_{label}";
            if (name != here)
            {
                lines[lines.IndexOf($"{name}:")] = $"{here}:";
                lines[lines.IndexOf($"{Tab}.global {name}")] = $"{Tab}.global {here}";
                foreach (var tsv in Directory.GetFiles(Path.Combine(tree, "config", "data_ptrs"), "*.tsv"))
                {
                    var t = Read(tsv);
                    if (t.Contains($"{Tab}{name}+"))
                    {
                        File.WriteAllText(tsv, t.Replace($"{Tab}{name}+", $"{Tab}{here}+"));
                    }
                }
            }

            if (extra.Length > 0)
            {
                moved.Append($"{Tab}.align 2{Nl}{Tab}.global {label}{Nl}{label}:{Nl}").Append(ByteLines([.. table, .. extra]));
            }

            var i = lines.IndexOf($"{here}:") + 1;
            var j = i;
            while (j < lines.Count && (lines[j].TrimStart().StartsWith(".byte") || lines[j].TrimStart().StartsWith(".2byte")))
            {
                j++;
            }

            if (j < lines.Count && lines[j].TrimStart().StartsWith(".incbin") && (j == i || lines[j].Contains($"0x{at + table.Length:X},")))
            {
                j++;
            }

            var fresh = ByteLines(table).TrimEnd('\n').Split(Nl).ToList();
            if (size > table.Length)
            {
                fresh.Add($"{Tab}.incbin \"baserom.gba\", 0x{at + table.Length:X}, 0x{size - table.Length:X}");
            }

            lines.RemoveRange(i, j - i);
            lines.InsertRange(i, fresh);
            Save(file, lines);
        }

        File.WriteAllText(Path.Combine(tree, TablesAsm),
            $"{Tab}.section .rodata{Nl}{Nl}@ generated by mbtool: one-value tables of a project with new maps{Nl}" + moved +
            (moved.Length > 0 ? $"{Tab}.align 2{Nl}" : ""));
    }

    // ---- graphics ----

    private static List<(int At, int Length, GfxBlob? Blob)> GfxPieces(AreaSet set)
    {
        var pieces = new List<(int, int, GfxBlob?)>();
        var cur = GfxBlockStart;
        foreach (var g in set.Gfx.Where(g => g.At >= 0).OrderBy(g => g.At))
        {
            if (g.At < cur)
            {
                throw new InvalidDataException($"Graphics overlap at 0x{g.At:X}.");
            }

            if (g.At > cur)
            {
                pieces.Add((cur, g.At - cur, null));
            }

            pieces.Add((g.At, g.Length, g));
            cur = g.At + g.Length;
        }

        if (cur < GfxBlockStart + GfxBlockLength)
        {
            pieces.Add((cur, GfxBlockStart + GfxBlockLength - cur, null));
        }

        return pieces;
    }

    private static string GfxSymbol(List<(int At, int Length, GfxBlob? Blob)> pieces, int off)
    {
        foreach (var (at, length, blob) in pieces)
        {
            if (at <= off && off < at + length)
            {
                var label = blob is not null ? $"sAreaGfx_{blob.Name}" : $"sAreaGfxGap_{at:X6}";
                return off == at ? label : $"{label}+0x{off - at:X}";
            }
        }

        throw new InvalidDataException($"0x{off:X} is outside the graphics block.");
    }

    private static string Ext(GfxBlob blob) => blob.Kind == "palette" ? "pal" : "lz";

    private static void InstallGfx(string tree, AreaSet set)
    {
        var pieces = GfxPieces(set);
        var dir = Path.Combine(tree, "graphics", "maps");
        Directory.CreateDirectory(dir);
        foreach (var g in set.Gfx)
        {
            File.WriteAllBytes(Path.Combine(dir, $"{g.Name}.{Ext(g)}"), AreaCodec.SerializeGfx(g, set.GfxData[g.Name]));
        }

        var fresh = new List<string>();
        foreach (var (at, length, blob) in pieces)
        {
            if (blob is not null)
            {
                fresh.Add($"{Tab}.global sAreaGfx_{blob.Name}");
                fresh.Add($"sAreaGfx_{blob.Name}:");
                fresh.Add($"{Tab}.incbin \"graphics/maps/{blob.Name}.{Ext(blob)}\"   @ 0x{at:X}, 0x{length:X}");
            }
            else
            {
                if (at != GfxBlockStart)
                {
                    fresh.Add($"{Tab}.global sAreaGfxGap_{at:X6}");
                    fresh.Add($"sAreaGfxGap_{at:X6}:");
                }

                fresh.Add($"{Tab}.incbin \"baserom.gba\", 0x{at:X}, 0x{length:X}");
            }
        }

        var path = Path.Combine(tree, "graphics", "graphics_08590000.s");
        var lines = Lines(path);
        var i = lines.IndexOf($"{GfxBlockLabel}:") + 1;
        var j = i;
        while (j < lines.Count && ((lines[j].TrimStart().StartsWith(".incbin") &&
                                    (j == i || lines[j].Contains("graphics/maps/") || lines[j - 1].StartsWith("sAreaGfx")))
                                   || lines[j].StartsWith("sAreaGfx") || lines[j].TrimStart().StartsWith(".global sAreaGfx")))
        {
            j++;
        }

        lines.RemoveRange(i, j - i);
        lines.InsertRange(i, fresh);
        Save(path, lines);

        foreach (var tsv in Directory.GetFiles(Path.Combine(tree, "config", "data_ptrs"), "*.tsv"))
        {
            var t = Lines(tsv);
            var changed = false;
            for (var k = 0; k < t.Count; k++)
            {
                if (t[k].Length == 0 || t[k].StartsWith('#'))
                {
                    continue;
                }

                var cols = t[k].Split(Tab);
                var sym = cols[1];
                if (sym.Split('+')[0].Trim() == GfxBlockLabel)
                {
                    var off = GfxBlockStart + (sym.Contains('+') ? Convert.ToInt32(sym.Split('+')[1].Trim(), 16) : 0);
                    t[k] = $"{cols[0]}{Tab}{GfxSymbol(pieces, off)}";
                    changed = true;
                }
            }

            if (changed)
            {
                Save(tsv, t);
            }
        }
    }
}
