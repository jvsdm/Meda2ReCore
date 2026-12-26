using Medabots.Data.Formats;
using Medabots.Data.Gba;
using Medabots.Data.Rom;

namespace Medabots.Data.Tests;

/// <summary>
/// The originals are the only judges (ARQUITETURA.md, A0). Tests that need a ROM read it from MEDABOTS_ROMS (default
/// D:\claude-brain\Medabots) and pass without checking when it is not there: ROMs never go into the repo.
/// </summary>
public class FormatTests
{
    private static readonly string RomFolder = Environment.GetEnvironmentVariable("MEDABOTS_ROMS") ?? @"D:\claude-brain\Medabots";

    private static readonly Dictionary<string, string> RomFiles = new()
    {
        ["metabee-us"] = "Medabots - Metabee (USA).gba",
        ["rokusho-us"] = "Medabots - Rokusho (USA).gba",
        ["metabee-eu"] = "Medabots - Metabee (Europe).gba",
        ["rokusho-eu"] = "Medabots - Rokusho (Europe).gba",
        ["kabuto-jp"] = "Medarot 2 Core - Kabuto Version.gba",
        ["kuwagata-jp"] = "Medarot 2 Core - Kuwagata Version.gba",
    };

    private static byte[]? Rom(string id) =>
        File.Exists(Path.Combine(RomFolder, RomFiles[id])) ? File.ReadAllBytes(Path.Combine(RomFolder, RomFiles[id])) : null;

    public static TheoryData<string> BaseGameIds => new(RomFiles.Keys);

    [Theory]
    [MemberData(nameof(BaseGameIds))]
    public void Each_original_is_recognised(string id)
    {
        if (Rom(id) is not { } rom)
        {
            return;
        }

        var identity = RomIdentity.Read(rom);
        Assert.Equal(id, identity.Base?.Id);
    }

    [Fact]
    public void A_changed_byte_is_not_an_original_but_is_still_recognised_as_the_game()
    {
        if (Rom("rokusho-us") is not { } rom)
        {
            return;
        }

        rom[0x1000] ^= 0xFF;
        var identity = RomIdentity.Read(rom);
        Assert.False(identity.IsOriginal);
        Assert.Equal("rokusho-us", identity.LooksLike?.Id);
    }

    [Fact]
    public void Lz77_round_trip_on_made_up_data()
    {
        var rng = new Random(1);
        foreach (var size in new[] { 0, 1, 7, 100, 5000 })
        {
            var data = new byte[size];
            for (var i = 0; i < size; i++)
            {
                data[i] = (byte)(rng.Next(4) == 0 ? rng.Next(256) : i % 7);    // repeats and noise
            }

            Assert.Equal(data, Lz77.Decompress(Lz77.Compress(data)));
        }
    }

    /// <summary>Every LZ77 blob of the area tables decompresses and our compressor gives back the very same bytes.</summary>
    [Fact]
    public void Lz77_compressor_reproduces_the_original_area_blobs()
    {
        if (Rom("rokusho-us") is not { } rom)
        {
            return;
        }

        var t = AreaTables.For(RomIdentity.Read(rom).Base!)!;
        var checkedBlobs = 0;
        foreach (var p in AreaLzBlobs(rom, t))
        {
            var plain = Lz77.Decompress(rom, p, out var consumed);
            Assert.True(Lz77.Compress(plain, pad: false).AsSpan().SequenceEqual(rom.AsSpan(p, consumed)), $"blob at 0x{p:X}");
            checkedBlobs++;
        }

        Assert.Equal(760, checkedBlobs);
    }

    /// <summary>Tileset → indexed PNG (bank 0 colours) → tileset, and each area palette → JASC → palette, without loss.</summary>
    [Fact]
    public void Area_tilesets_and_palettes_survive_png_and_jasc()
    {
        if (Rom("rokusho-us") is not { } rom)
        {
            return;
        }

        var t = AreaTables.For(RomIdentity.Read(rom).Base!)!;
        var seen = new HashSet<int>();
        for (var area = 0; area < t.AreaCount; area++)
        {
            var tiles = AreaTables.Pointer(rom, t.BgTiles + area * 4);
            var pal = AreaTables.Pointer(rom, t.BgPalettes + area * 4);
            if (tiles < 0 || pal < 0 || !seen.Add(tiles))
            {
                continue;
            }

            // Some originals set the unused bit 15 (mostly black 0x8000 in index 0). JASC keeps RGB only; untouched
            // palettes go back with their original bytes (byte cache, ARQUITETURA.md A3), so here the colour must survive.
            var banks = GbaColor.ReadPalette(rom.AsSpan(pal), 13 * 16);
            for (var b = 0; b < 13; b++)
            {
                var bank = banks.Skip(b * 16).Take(16).ToArray();
                Assert.Equal(bank.Select(c => c.Raw & 0x7FFF), JascPalette.Read(JascPalette.Write(bank)).Select(c => (int)c.Raw));
            }

            var tileset = Lz77.Decompress(rom, tiles);
            var pixels = Gba4bpp.ToPixels(tileset, 16, out var w, out var h);
            var png = IndexedPng.Write(new IndexedImage(w, h, pixels, banks.Take(16).ToArray()));
            var back = IndexedPng.Read(png);
            Assert.Equal(tileset, Gba4bpp.FromPixels(back.Pixels, back.Width, tileset.Length / Gba4bpp.TileBytes));
        }

        Assert.NotEmpty(seen);
    }

    /// <summary>Each layer of each area: ROM → layer → layerN.bin + header → layer → compressed = the ROM bytes.</summary>
    [Fact]
    public void Area_layers_survive_the_project_format_byte_for_byte()
    {
        if (Rom("rokusho-us") is not { } rom)
        {
            return;
        }

        var t = AreaTables.For(RomIdentity.Read(rom).Base!)!;
        var layers = 0;
        for (var area = 0; area < t.AreaCount; area++)
        {
            for (var l = 0; l < 3; l++)
            {
                var p = AreaTables.Pointer(rom, t.BgTilemaps + area * 12 + l * 4);
                if (p < 0 || rom[p] != Lz77.Type)
                {
                    continue;
                }

                Lz77.Decompress(rom, p, out var consumed);
                var layer = Medabots.Data.Maps.MapLayer.FromRom(rom, p);
                var again = Medabots.Data.Maps.MapLayer.FromCellsBin(layer.Width, layer.Height, layer.TileCount, layer.Reserved, layer.CellsBin());
                Assert.True(Lz77.Compress(again.Serialize(), pad: false).AsSpan().SequenceEqual(rom.AsSpan(p, consumed)), $"area {area} layer {l}");
                layers++;
            }
        }

        Assert.True(layers > 400, $"{layers} layers");
    }

    private static IEnumerable<int> AreaLzBlobs(byte[] rom, AreaTables t)
    {
        var blobs = new SortedSet<int>();
        for (var area = 0; area < t.AreaCount; area++)
        {
            var slots = new[] { t.BgTiles + area * 4, t.AnimBgTiles + area * 4 }
                .Concat(Enumerable.Range(0, 3).Select(l => t.BgTilemaps + area * 12 + l * 4));
            foreach (var slot in slots)
            {
                if (AreaTables.Pointer(rom, slot) is var p and >= 0 && rom[p] == Lz77.Type)
                {
                    blobs.Add(p);
                }
            }
        }

        return blobs;
    }
}

public class AreaCodecTests
{
    private static byte[]? RokushoUs()
    {
        var path = Path.Combine(Environment.GetEnvironmentVariable("MEDABOTS_ROMS") ?? @"D:\claude-brain\Medabots", "Medabots - Rokusho (USA).gba");
        return File.Exists(path) ? File.ReadAllBytes(path) : null;
    }

    /// <summary>Extract every area of the Rokusho US and serialize each segment and graphics blob back: same bytes.</summary>
    [Fact]
    public void Areas_round_trip_through_the_model()
    {
        if (RokushoUs() is not { } rom)
        {
            return;
        }

        var game = Medabots.Data.Rom.RomIdentity.Read(rom).Base!;
        var set = Medabots.Data.Maps.AreaCodec.Extract(rom, game);
        Assert.Equal(192, set.Areas.Count);
        foreach (var s in set.Segments)
        {
            var bytes = Medabots.Data.Maps.AreaCodec.Serialize(set.Areas[s.Owner], s.Kind);
            Assert.True(bytes.AsSpan().SequenceEqual(rom.AsSpan(s.At, s.Length)), $"{s.Kind} at 0x{s.At:X}");
        }

        foreach (var g in set.Gfx)
        {
            var bytes = Medabots.Data.Maps.AreaCodec.SerializeGfx(g, set.GfxData[g.Name]);
            Assert.True(bytes.AsSpan().SequenceEqual(rom.AsSpan(g.At, g.Length)), $"{g.Name}");
        }
    }

    /// <summary>ROM → project on disk (PNG, JASC, .bin, JSON) → read back → every segment and blob = the ROM bytes.</summary>
    [Fact]
    public void Areas_round_trip_through_the_project_files()
    {
        if (RokushoUs() is not { } rom)
        {
            return;
        }

        var root = Path.Combine(Path.GetTempPath(), "mbstudio-test-" + Guid.NewGuid().ToString("N"));
        try
        {
            var game = Medabots.Data.Rom.RomIdentity.Read(rom).Base!;
            Medabots.Data.Project.ProjectMaps.Write(Medabots.Data.Maps.AreaCodec.Extract(rom, game), root);
            var set = Medabots.Data.Project.ProjectMaps.Read(root);
            Assert.Equal(192, set.Areas.Count);
            foreach (var s in set.Segments)
            {
                var bytes = Medabots.Data.Maps.AreaCodec.Serialize(set.Areas[s.Owner], s.Kind);
                Assert.True(bytes.AsSpan().SequenceEqual(rom.AsSpan(s.At, s.Length)), $"{s.Kind} at 0x{s.At:X}");
            }

            foreach (var g in set.Gfx)
            {
                var bytes = Medabots.Data.Maps.AreaCodec.SerializeGfx(g, set.GfxData[g.Name]);
                Assert.True(bytes.AsSpan().SequenceEqual(rom.AsSpan(g.At, g.Length)), g.Name);
            }
        }
        finally
        {
            Directory.Delete(root, recursive: true);
        }
    }
}

public class EditingTests
{
    /// <summary>
    /// A map stops borrowing its collision (gets its own copy) and gains a warp; the project is written for a build.
    /// MBSTUDIO_EDIT_OUT = a folder to keep the project in (the build is checked with make outside the tests).
    /// </summary>
    [Fact]
    public void Unsharing_and_adding_survive_the_project_files()
    {
        var path = Path.Combine(Environment.GetEnvironmentVariable("MEDABOTS_ROMS") ?? @"D:\claude-brain\Medabots", "Medabots - Rokusho (USA).gba");
        if (!File.Exists(path))
        {
            return;
        }

        var rom = File.ReadAllBytes(path);
        var set = Medabots.Data.Maps.AreaCodec.Extract(rom, Medabots.Data.Rom.RomIdentity.Read(rom).Base!);
        var borrower = set.Areas.First(a => !a.Owns(Medabots.Data.Rom.AreaDataKind.Collision));
        Medabots.Data.Maps.MapEditing.TakeOwnership(set, borrower, Medabots.Data.Rom.AreaDataKind.Collision);
        borrower.Collision![0] = 1;
        var town = set.Areas[0];
        Medabots.Data.Maps.MapEditing.TakeOwnership(set, town, Medabots.Data.Rom.AreaDataKind.Warps);
        town.Warps!.Add(new Medabots.Data.Maps.Warp(5, 5, 17, 0, 0, 0, 1, 2));

        var keep = Environment.GetEnvironmentVariable("MBSTUDIO_EDIT_OUT");
        var root = keep ?? Path.Combine(Path.GetTempPath(), "mbstudio-edit-" + Guid.NewGuid().ToString("N"));
        if (Directory.Exists(root))
        {
            Directory.Delete(root, true);
        }

        Medabots.Data.Project.ProjectMaps.Write(set, root);
        var back = Medabots.Data.Project.ProjectMaps.Read(root);
        Assert.True(back.Areas[borrower.Id].Owns(Medabots.Data.Rom.AreaDataKind.Collision));
        Assert.Equal(1, back.Areas[borrower.Id].Collision![0]);
        Assert.Equal(town.Warps.Count, back.Areas[0].Warps!.Count);
        Assert.Equal(town.Warps[^1], back.Areas[0].Warps![^1]);
        File.WriteAllText(Path.Combine(root, "borrower.txt"), borrower.Id.ToString());
        if (keep is null)
        {
            Directory.Delete(root, true);
        }
    }
}

public class SpriteTests
{
    [Fact]
    public void Npcs_of_the_town_have_a_sprite_and_a_name()
    {
        var path = Path.Combine(Environment.GetEnvironmentVariable("MEDABOTS_ROMS") ?? @"D:\claude-brain\Medabots", "Medabots - Rokusho (USA).gba");
        if (!File.Exists(path))
        {
            return;
        }

        var rom = File.ReadAllBytes(path);
        var game = Medabots.Data.Rom.RomIdentity.Read(rom).Base!;
        var set = Medabots.Data.Maps.AreaCodec.Extract(rom, game);
        var sprites = Medabots.Data.Maps.FieldSprites.For(game, rom)!;
        var town = set.Areas[0];
        var owner = set.Areas[town.Owners[Medabots.Data.Rom.AreaDataKind.SpriteSheets]];
        var slots = owner.SpriteSheets!.TakeWhile(b => b != 0xFF).Select(b => (int)b).ToList();
        var npcs = set.Areas[town.Owners[Medabots.Data.Rom.AreaDataKind.Npcs]].Npcs!;
        var lines = new List<string>();
        foreach (var n in npcs.Where(n => n.Anim != 0xFF))
        {
            var sheet = sprites.Resolve(slots[n.Anim >> 4]);
            Assert.NotNull(sprites.Frame(sheet, n.Anim & 3));
            lines.Add($"({n.X},{n.Y}) anim {n.Anim} -> sheet {sheet} {sprites.Name(sheet)}");
        }

        Assert.NotEmpty(lines);
        File.WriteAllLines(Path.Combine(Path.GetTempPath(), "mbstudio-town-npcs.txt"), lines);
    }
}

public class NewMapTests
{
    /// <summary>A new map (id 192) like Ikki's room, ground filled; written and read back. MBSTUDIO_NEWMAP_OUT keeps it.</summary>
    [Fact]
    public void A_new_map_survives_the_project_files()
    {
        var path = Path.Combine(Environment.GetEnvironmentVariable("MEDABOTS_ROMS") ?? @"D:\claude-brain\Medabots", "Medabots - Rokusho (USA).gba");
        if (!File.Exists(path))
        {
            return;
        }

        var rom = File.ReadAllBytes(path);
        var set = Medabots.Data.Maps.AreaCodec.Extract(rom, Medabots.Data.Rom.RomIdentity.Read(rom).Base!);
        var like = set.Areas[17];
        var fill = Medabots.Data.Maps.MapRenderer.GetCell(set.GfxData[like.Tilemaps[2]!], 10, 12);
        var area = Medabots.Data.Maps.MapEditing.NewArea(set, like, "Test room", 12, 10, fill);
        area.Warps!.Add(new Medabots.Data.Maps.Warp(3, 3, 17, 0, 0, 0, 5, 5));
        Assert.Equal(192, area.Id);

        var keep = Environment.GetEnvironmentVariable("MBSTUDIO_NEWMAP_OUT");
        var root = keep ?? Path.Combine(Path.GetTempPath(), "mbstudio-new-" + Guid.NewGuid().ToString("N"));
        if (Directory.Exists(root))
        {
            Directory.Delete(root, true);
        }

        Medabots.Data.Project.ProjectMaps.Write(set, root);
        var back = Medabots.Data.Project.ProjectMaps.Read(root);
        Assert.Equal(193, back.Areas.Count);
        var b = back.Areas[192];
        Assert.Equal("Test room", b.Title);
        Assert.Equal((24, 20), ((int)b.Width, (int)b.Height));
        Assert.Equal(fill, Medabots.Data.Maps.MapRenderer.GetMapCell(b, back.GfxData[b.Tilemaps[2]!], 23, 19));
        // 12 tiles wide, under the screen's 15: centred in a 30-cell layer from column 3, as the game's rooms
        Assert.Equal(30, Medabots.Data.Maps.MapLayer.Parse(back.GfxData[b.Tilemaps[2]!]).Width);
        Assert.Equal(fill, Medabots.Data.Maps.MapRenderer.GetCell(back.GfxData[b.Tilemaps[2]!], 3, 0));
        Assert.Equal(0u, Medabots.Data.Maps.MapRenderer.GetCell(back.GfxData[b.Tilemaps[2]!], 2, 0));
        Assert.Single(b.Warps!);
        Assert.True(back.Gfx.Count(g => g.At < 0) == 3);
        if (keep is null)
        {
            Directory.Delete(root, true);
        }
    }
}

public class MapOriginTests
{
    /// <summary>A room smaller than the screen is drawn centred in its layers: the Studio reads it from there.</summary>
    [Fact]
    public void Small_rooms_start_at_their_origin()
    {
        var path = Path.Combine(Environment.GetEnvironmentVariable("MEDABOTS_ROMS") ?? @"D:\claude-brain\Medabots", "Medabots - Rokusho (USA).gba");
        if (!File.Exists(path))
        {
            return;
        }

        var rom = File.ReadAllBytes(path);
        var set = Medabots.Data.Maps.AreaCodec.Extract(rom, Medabots.Data.Rom.RomIdentity.Read(rom).Base!);
        var (rooms, exact) = (0, 0);
        foreach (var a in set.Areas.Where(a => a.Tilemaps[2] is not null && a.Width < 30))
        {
            var layer = Medabots.Data.Maps.MapLayer.Parse(set.GfxData[a.Tilemaps[2]!]);
            var (ox, oy) = Medabots.Data.Maps.MapRenderer.Origin(a, layer.Width, layer.Height);
            var cols = Enumerable.Range(0, layer.Width).Where(x => Enumerable.Range(0, layer.Height).Any(y => layer.Cells[y * layer.Width + x] != 0)).ToList();
            // the room is inside what the layer draws (some rooms draw scenery around it too, seen on the screen's sides)
            Assert.True(cols.Min() <= ox && cols.Max() >= ox + a.Width - 1, $"area {a.Id}: drawn {cols.Min()}..{cols.Max()}, map {ox}..{ox + a.Width - 1}");
            rooms++;
            exact += cols.Min() == ox && cols.Max() == ox + a.Width - 1 ? 1 : 0;
        }

        Assert.True(exact * 10 >= rooms * 8, $"{exact} of {rooms} rooms drawn exactly from the origin");
    }
}

public class GroundBrushTests
{
    /// <summary>Road painted into grass: around it, pairs never seen in the tileset's maps go down (edges get fixed).</summary>
    [Fact]
    public void Auto_borders_reduce_unseen_pairs()
    {
        var path = Path.Combine(Environment.GetEnvironmentVariable("MEDABOTS_ROMS") ?? @"D:\claude-brain\Medabots", "Medabots - Rokusho (USA).gba");
        if (!File.Exists(path))
        {
            return;
        }

        var rom = File.ReadAllBytes(path);
        var set = Medabots.Data.Maps.AreaCodec.Extract(rom, Medabots.Data.Rom.RomIdentity.Read(rom).Base!);
        var town = set.Areas[0];
        var rules = Medabots.Data.Maps.MapEditing.Ground(set, town);
        var blob = set.GfxData[town.Tilemaps[2]!];
        var road = Medabots.Data.Maps.MapRenderer.GetCell(blob, 30, 29);      // inside the wide brick street
        var painted = new List<(int X, int Y)>();
        for (var y = 34; y < 38; y++)
        {
            for (var x = 30; x < 36; x++)
            {
                Medabots.Data.Maps.MapRenderer.SetCell(blob, x, y, road);
                painted.Add((x, y));
            }
        }

        int Unseen()
        {
            var n = 0;
            for (var y = 31; y <= 40; y++)
            {
                for (var x = 27; x <= 38; x++)
                {
                    var c = Medabots.Data.Maps.MapRenderer.GetCell(blob, x, y);
                    n += rules.Horizontal.Contains((c, Medabots.Data.Maps.MapRenderer.GetCell(blob, x + 1, y))) ? 0 : 1;
                    n += rules.Vertical.Contains((c, Medabots.Data.Maps.MapRenderer.GetCell(blob, x, y + 1))) ? 0 : 1;
                }
            }

            return n;
        }

        void Dump(string name)
        {
            var f = Medabots.Data.Maps.MapRenderer.Render(set, town, [true, true, true]);
            File.WriteAllBytes(Path.Combine(Path.GetTempPath(), $"mbstudio-ground-{name}.bgra"), f.Bgra);
        }

        var before = Unseen();
        Dump("before");
        var changed = Medabots.Data.Maps.MapEditing.FixBorders(blob, painted, rules);
        Dump("after");
        var after = Unseen();
        File.WriteAllText(Path.Combine(Path.GetTempPath(), "mbstudio-ground.txt"), $"road 0x{road:X4} unseen {before} -> {after}, changed {changed}");
        Assert.True(changed > 0);
        Assert.True(after < before, $"{before} -> {after}");
    }
}

public class ScriptTests
{
    private static byte[]? Rom()
    {
        var path = Path.Combine(Environment.GetEnvironmentVariable("MEDABOTS_ROMS") ?? @"D:\claude-brain\Medabots", "Medabots - Rokusho (USA).gba");
        return File.Exists(path) ? File.ReadAllBytes(path) : null;
    }

    [Fact]
    public void The_script_block_rebuilds_byte_for_byte()
    {
        if (Rom() is not { } rom)
        {
            return;
        }

        var bank = Medabots.Data.Scripts.ScriptBank.Extract(rom);
        Assert.Equal(2288, bank.Scripts.Count);
        Assert.True(bank.Build().AsSpan().SequenceEqual(rom.AsSpan(Medabots.Data.Scripts.ScriptBank.BlobAt, Medabots.Data.Scripts.ScriptBank.BlobLength)));
    }

    /// <summary>Every script: bytes → text → bytes. MBSTUDIO_SCRIPTS_OUT keeps the texts (one file per script).</summary>
    [Fact]
    public void Every_script_survives_the_text_format()
    {
        if (Rom() is not { } rom)
        {
            return;
        }

        var bank = Medabots.Data.Scripts.ScriptBank.Extract(rom);
        var keep = Environment.GetEnvironmentVariable("MBSTUDIO_SCRIPTS_OUT");
        var failures = new List<string>();
        foreach (var s in bank.Scripts.Where(s => s.SharedWith is null))
        {
            var text = Medabots.Data.Scripts.ScriptText.Disassemble(s.Bytes);
            if (keep is not null)
            {
                Directory.CreateDirectory(keep);
                File.WriteAllText(Path.Combine(keep, $"{s.Id:D4}.evt"), text);
            }

            byte[] back;
            try
            {
                back = Medabots.Data.Scripts.ScriptText.Assemble(text, $"script {s.Id}");
            }
            catch (FormatException e)
            {
                failures.Add(e.Message);
                continue;
            }

            if (!back.AsSpan().SequenceEqual(s.Bytes))
            {
                failures.Add($"script {s.Id}: {back.Length} vs {s.Bytes.Length} bytes");
            }
        }

        Assert.True(failures.Count == 0, string.Join("\n", failures.Take(10)) + $"\n({failures.Count} in all)");
    }
}

public class TextTests
{
    private static byte[]? Rom()
    {
        var path = Path.Combine(Environment.GetEnvironmentVariable("MEDABOTS_ROMS") ?? @"D:\claude-brain\Medabots", "Medabots - Rokusho (USA).gba");
        return File.Exists(path) ? File.ReadAllBytes(path) : null;
    }

    /// <summary>Every message: bytes → text → bytes, and every bank file read back. MBSTUDIO_TEXT_OUT keeps the files.</summary>
    [Fact]
    public void Every_message_survives_the_text_format()
    {
        if (Rom() is not { } rom)
        {
            return;
        }

        var banks = Medabots.Data.Text.TextBanks.Extract(rom);
        Assert.Equal(16, banks.Banks.Count);
        var keep = Environment.GetEnvironmentVariable("MBSTUDIO_TEXT_OUT");
        var failures = new List<string>();
        var count = 0;
        foreach (var bank in banks.Banks)
        {
            foreach (var e in bank.Entries.Where(e => e.Raw is null && e.SameAs is null))
            {
                count++;
                var back = Medabots.Data.Text.TextCodec.Encode(Medabots.Data.Text.TextCodec.Decode(e.Bytes), $"{bank.Index}/{e.Id}");
                if (!back.AsSpan().SequenceEqual(e.Bytes))
                {
                    failures.Add($"bank {bank.Index} @{e.Id}: {Convert.ToHexString(e.Bytes)} -> {Convert.ToHexString(back)}");
                }
            }

            var text = Medabots.Data.Text.TextBanks.Serialize(bank);
            if (keep is not null)
            {
                Directory.CreateDirectory(keep);
                File.WriteAllText(Path.Combine(keep, Medabots.Data.Text.TextBanks.FileName(bank.Index)), text);
            }

            var before = bank.Entries.Select(e => e.Bytes).ToArray();
            Medabots.Data.Text.TextBanks.Apply(bank, text, $"bank {bank.Index}");
            for (var k = 0; k < before.Length; k++)
            {
                if (!before[k].AsSpan().SequenceEqual(bank.Entries[k].Bytes))
                {
                    failures.Add($"file of bank {bank.Index}: @{bank.Entries[k].Id} changed");
                }
            }
        }

        Assert.True(count > 4000, $"{count} messages");
        Assert.True(failures.Count == 0, string.Join("\n", failures.Take(10)) + $"\n({failures.Count} in all)");
    }
}

public class StoryEditTests
{
    private static byte[]? Rom()
    {
        var path = Path.Combine(Environment.GetEnvironmentVariable("MEDABOTS_ROMS") ?? @"D:\claude-brain\Medabots", "Medabots - Rokusho (USA).gba");
        return File.Exists(path) ? File.ReadAllBytes(path) : null;
    }

    /// <summary>A script that grew goes to a new bank at the end of the block; every other script keeps its bytes.</summary>
    [Fact]
    public void Edited_scripts_change_only_themselves()
    {
        if (Rom() is not { } rom)
        {
            return;
        }

        var bank = Medabots.Data.Scripts.ScriptBank.Extract(rom);
        var grown = bank.Scripts.Last(s => s.SharedWith is null);
        var text = Medabots.Data.Scripts.ScriptText.Disassemble(grown.Bytes);
        grown.Bytes = Medabots.Data.Scripts.ScriptText.Assemble("message 2, 1\n" + text);
        var blob = bank.Build();
        Assert.Equal(Medabots.Data.Scripts.ScriptBank.BlobLength + Medabots.Data.Scripts.ScriptBank.BankSize, blob.Length);
        var back = Medabots.Data.Scripts.ScriptBank.Read(blob);
        Assert.Equal(bank.Scripts.Count, back.Scripts.Count);
        var original = Medabots.Data.Scripts.ScriptBank.Extract(rom);
        for (var i = 0; i < back.Scripts.Count; i++)
        {
            var (a, b) = (original.Scripts[i], back.Scripts[i]);
            if (a.SharedWith is not null || i == grown.Id)
            {
                continue;
            }

            Assert.True(b.Bytes.AsSpan()[..a.Bytes.Length].SequenceEqual(a.Bytes), $"script {i}");
        }

        Assert.StartsWith("message 2, 1", Medabots.Data.Scripts.ScriptText.Disassemble(back.Scripts[grown.Id].Bytes));
    }

    [Fact]
    public void A_message_edit_reads_back()
    {
        if (Rom() is not { } rom)
        {
            return;
        }

        var banks = Medabots.Data.Text.TextBanks.Extract(rom);
        var bank = banks.Banks[0];
        var file = Medabots.Data.Text.TextBanks.Serialize(bank).Replace("Good afternoon!\n", "Good evening!!\n");
        Medabots.Data.Text.TextBanks.Apply(bank, file, "bank 0");
        Assert.Equal("<portrait 1 0 4>Good evening!!", Medabots.Data.Text.TextCodec.Decode(bank.Entries[1].Bytes));
        Assert.Throws<FormatException>(() => Medabots.Data.Text.TextCodec.Encode("emoji 😀"));
    }
}

public class MessageLayoutTests
{
    /// <summary>The game's own breaks: each line of a message as the game wrote it fits the 208 px box.</summary>
    [Fact]
    public void Game_messages_fit_the_box()
    {
        var path = Path.Combine(Environment.GetEnvironmentVariable("MEDABOTS_ROMS") ?? @"D:\claude-brain\Medabots", "Medabots - Rokusho (USA).gba");
        if (!File.Exists(path))
        {
            return;
        }

        var rom = File.ReadAllBytes(path);
        var game = Medabots.Data.Rom.RomIdentity.BaseGames.First(g => g.Id == "rokusho-us");
        var font = Medabots.Data.Text.GameFont.For(game, rom)!;
        var banks = Medabots.Data.Text.TextBanks.Extract(rom);
        var msg = banks.Banks[0].Entries[2].Bytes;
        var pages = Medabots.Data.Text.MessageLayout.Layout(msg, font);
        Assert.Equal(4, pages.Count);                  // three <page> codes
        var overflow = banks.Banks.SelectMany(b => b.Entries).Where(e => e.Raw is null && e.SameAs is null)
            .Count(e => Medabots.Data.Text.MessageLayout.Layout(e.Bytes, font).Any(p => p.Overflow));
        Assert.True(overflow < 400, $"{overflow} messages break pages by themselves");
        if (Environment.GetEnvironmentVariable("MBSTUDIO_MSG_OUT") is { } dir)
        {
            Directory.CreateDirectory(dir);
            for (var i = 0; i < pages.Count; i++)
            {
                var f = Medabots.Data.Text.MessageLayout.Render(pages[i], font);
                File.WriteAllBytes(Path.Combine(dir, $"page{i}.bgra"), f.Bgra);
            }

            File.WriteAllText(Path.Combine(dir, "overflow.txt"), overflow.ToString());
        }
    }
}

public class NewStoryTests
{
    private static byte[]? Rom()
    {
        var path = Path.Combine(Environment.GetEnvironmentVariable("MEDABOTS_ROMS") ?? @"D:\claude-brain\Medabots", "Medabots - Rokusho (USA).gba");
        return File.Exists(path) ? File.ReadAllBytes(path) : null;
    }

    /// <summary>New scripts: the id tables grow in bank 1, the scripts they cover move; every script reads back.</summary>
    [Fact]
    public void New_scripts_get_the_next_ids()
    {
        if (Rom() is not { } rom)
        {
            return;
        }

        var bank = Medabots.Data.Scripts.ScriptBank.Extract(rom);
        var n = bank.Scripts.Count;
        var added = Enumerable.Range(0, 40).Select(i => bank.Add(Medabots.Data.Scripts.ScriptText.Assemble($"message 2, {i}\nend"))).ToList();
        var back = Medabots.Data.Scripts.ScriptBank.Read(bank.Build());
        Assert.Equal(n + 40, back.Scripts.Count);
        var original = Medabots.Data.Scripts.ScriptBank.Extract(rom);
        for (var i = 0; i < n; i++)
        {
            if (original.Scripts[i].SharedWith is not null)
            {
                Assert.NotNull(back.Scripts[i].SharedWith);
                continue;
            }

            Assert.True(back.Scripts[i].Bytes.AsSpan()[..original.Scripts[i].Bytes.Length].SequenceEqual(original.Scripts[i].Bytes), $"script {i}");
        }

        Assert.StartsWith("message 2, 39\nend", Medabots.Data.Scripts.ScriptText.Disassemble(back.Scripts[n + 39].Bytes));
    }

    [Fact]
    public void A_bank_file_can_add_messages()
    {
        if (Rom() is not { } rom)
        {
            return;
        }

        var bank = Medabots.Data.Text.TextBanks.Extract(rom).Banks[3];
        var n = bank.Entries.Count;
        var file = Medabots.Data.Text.TextBanks.Serialize(bank) + $"@{n}\nA new line<page>\nand a page.\n@{n + 1}\nHi <var 0>!\n";
        Medabots.Data.Text.TextBanks.Apply(bank, file, "bank 3");
        Assert.Equal(n + 2, bank.Entries.Count);
        Assert.Equal("Hi <var 0>!", Medabots.Data.Text.TextCodec.Decode(bank.Entries[n + 1].Bytes));
        Assert.Contains($"@{n}\nA new line<page>\nand a page.\n", Medabots.Data.Text.TextBanks.Serialize(bank));
    }
}

public class DatabaseTests
{
    /// <summary>Every Medabot: ROM → JSON → database, identical bytes (part data and the three name lists).</summary>
    [Fact]
    public void Every_medabot_survives_its_json()
    {
        var path = Path.Combine(Environment.GetEnvironmentVariable("MEDABOTS_ROMS") ?? @"D:\claude-brain\Medabots", "Medabots - Rokusho (USA).gba");
        if (!File.Exists(path))
        {
            return;
        }

        var rom = File.ReadAllBytes(path);
        var a = Medabots.Data.Database.MedabotDatabase.Extract(rom);
        var b = Medabots.Data.Database.MedabotDatabase.Extract(rom);
        Array.Clear(b.PartData);
        for (var i = 0; i < 120; i++)
        {
            var json = System.Text.Json.Nodes.JsonNode.Parse(a.ToJson(i).ToJsonString())!;
            b.FromJson(json, $"bot {i}");
        }

        Assert.Equal(a.PartData, b.PartData);
        Assert.Equal("NOCTOBAT", a.BotNames.Text(0));
        Assert.Equal("BAT-11", a.PartCodes.Text(0));
        foreach (var (x, y) in new[] { (a.BotNames, b.BotNames), (a.PartNames, b.PartNames), (a.PartCodes, b.PartCodes) })
        {
            for (var i = 0; i < x.Count; i++)
            {
                Assert.Equal(x.Names[i], y.Names[i]);
            }
        }
    }
}

public class NewMedabotTests
{
    [Fact]
    public void A_new_medabot_survives_its_json()
    {
        var path = Path.Combine(Environment.GetEnvironmentVariable("MEDABOTS_ROMS") ?? @"D:\claude-brain\Medabots", "Medabots - Rokusho (USA).gba");
        if (!File.Exists(path))
        {
            return;
        }

        var rom = File.ReadAllBytes(path);
        var a = Medabots.Data.Database.MedabotDatabase.Extract(rom);
        var id = a.Add(43, "TESTBEE");
        a.PartData[id * 64 + 4] = 77;
        Assert.Equal(120, id);
        var b = Medabots.Data.Database.MedabotDatabase.Extract(rom);
        b.FromJson(System.Text.Json.Nodes.JsonNode.Parse(a.ToJson(id).ToJsonString())!, "120");
        Assert.Equal(121, b.Count);
        Assert.Equal(43, b.LooksLike[120]);
        Assert.Equal("TESTBEE", b.BotNames.Text(120));
        Assert.Equal(a.PartData, b.PartData);
        Assert.Equal("METABEE", b.BotNames.Text(43));
    }
}
