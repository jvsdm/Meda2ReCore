using Medabots.Data.Formats;
using Medabots.Data.Gba;
using Medabots.Data.Rom;

// mbtool: the Meda2Studio command line. Converters are called by the project's Makefile (like gbagfx in pret).
try
{
    return args switch
    {
        ["info", var rom] => Info(rom),
        ["extract", var rom, var project] => Extract(rom, project),
        ["build-maps", var project, var tree] => BuildMaps(project, tree),
        ["diff-areas", var a, var b] => DiffAreas(a, b),
        ["new", var rom, var project, var template, var overlay] => New(rom, project, template, overlay),
        ["build", var project, .. var make] => BuildProject(project, string.Join(' ', make)),
        ["bps", "create", var src, var dst, var patch] => Write(patch, Medabots.Data.Formats.Bps.Create(File.ReadAllBytes(src), File.ReadAllBytes(dst))),
        ["bps", "apply", var src, var patch, var dst] => Write(dst, Medabots.Data.Formats.Bps.Apply(File.ReadAllBytes(src), File.ReadAllBytes(patch))),
        ["ups", "create", var src, var dst, var patch] => Write(patch, Medabots.Data.Formats.Ups.Create(File.ReadAllBytes(src), File.ReadAllBytes(dst))),
        ["ups", "apply", var src, var patch, var dst] => Write(dst, Medabots.Data.Formats.Ups.Apply(File.ReadAllBytes(src), File.ReadAllBytes(patch))),
        ["ips", "create", var src, var dst, var patch] => Write(patch, Medabots.Data.Formats.Ips.Create(File.ReadAllBytes(src), File.ReadAllBytes(dst))),
        ["ips", "apply", var src, var patch, var dst] => Write(dst, Medabots.Data.Formats.Ips.Apply(File.ReadAllBytes(src), File.ReadAllBytes(patch))),
        ["mod", "rewrite", var mod, var output] => ModRewrite(mod, output),
        ["mod", "import-png", var mod, var area, var png, .. var at] => ModImportPng(mod, int.Parse(area), png, at),
        ["mod", "new-map", var mod, var like, var png, var w, var h, .. var title] => ModNewMap(mod, int.Parse(like), png, int.Parse(w), int.Parse(h), string.Join(' ', title)),
        ["mod", "free", var mod, .. var ids] => ModFree(mod, ids.Select(int.Parse).ToArray()),
        ["lzstat", var rom] => LzStat(rom),
        ["lz", "compress", var input, var output] => Write(output, Lz77.Compress(File.ReadAllBytes(input))),
        ["lz", "decompress", var input, var output] => Write(output, Lz77.Decompress(File.ReadAllBytes(input))),
        ["gfx", "bpp2png", var input, var output, .. var rest] => Bpp2Png(input, output, rest),
        ["gfx", "png2bpp", var input, var output, .. var rest] => Png2Bpp(input, output, rest),
        ["pal", "gba2jasc", var input, var output] => Write(output, JascPalette.Write(GbaColor.ReadPalette(File.ReadAllBytes(input), (int)new FileInfo(input).Length / 2))),
        ["pal", "jasc2gba", var input, var output] => Write(output, GbaColor.WritePalette(JascPalette.Read(File.ReadAllText(input)))),
        _ => Usage(),
    };
}
catch (Exception e) when (e is IOException or InvalidDataException or FormatException or UnauthorizedAccessException)
{
    Console.Error.WriteLine($"mbtool: {e.Message}");
    return 1;
}

// mod free MOD ID...: those areas of the mod drawn from a free tileset (a PNG and .tm32 layers, Meda2 ReCore)
static int ModFree(string mod, int[] ids)
{
    var m = Medabots.Data.Mods.NativeMod.Open(mod, null);
    var dirty = new List<string>();
    foreach (var id in ids)
    {
        var p = Medabots.Data.Mods.NativeMod.GfxPrefix;
        dirty.AddRange(Medabots.Data.Maps.FreeTiles.Convert(m.Areas, m.Areas.Areas[id], $"{p}free_{id:D3}",
            [.. Enumerable.Range(0, 3).Select(k => $"{p}free_{id:D3}_{k}")]));
        Console.WriteLine($"area {id}: {Medabots.Data.Maps.FreeTiles.Count(m.Areas.GfxData[$"{p}free_{id:D3}"])} free tiles");
    }

    m.Save(ids, dirty);
    return 0;
}

static int ModRewrite(string mod, string output)
{
    var m = Medabots.Data.Mods.NativeMod.Open(mod, null);
    Directory.CreateDirectory(output);
    m.WriteAllMaps(output);
    Console.WriteLine($"{m.Id}: {m.ModAreas.Count} areas written to {output}");
    return 0;
}

// a picture into an area's tileset (as the Studio's Import PNG), kept as a stamp; with X Y also painted there (layer 2)
static int ModImportPng(string modDir, int id, string png, string[] at)
{
    var m = Medabots.Data.Mods.NativeMod.Open(modDir, null);
    var area = m.Areas.Areas[id];
    Medabots.Data.Maps.TilesetImportResult r;
    try
    {
        r = Medabots.Data.Maps.TilesetImport.ForArea(m.Areas, area, RgbaPng.Read(File.ReadAllBytes(png)));
    }
    catch (InvalidOperationException e)
    {
        Console.Error.WriteLine($"mbtool: {e.Message}");
        return 1;
    }

    var changed = m.AddPicture(area, r).ToHashSet();
    if (at is [var xs, var ys])
    {
        var (x0, y0) = (int.Parse(xs), int.Parse(ys));
        var layer = area.Tilemaps[1] ?? throw new InvalidDataException($"area {id} has no layer 2");
        for (var i = 0; i < r.Cells.Length; i++)
        {
            if ((r.Cells[i] & 0x3FF) != 0)
            {
                Medabots.Data.Maps.MapRenderer.SetMapCell(area, m.Areas.GfxData[layer], x0 + i % r.Width, y0 + i / r.Width, r.Cells[i]);
            }
        }

        changed.Add(layer);
    }

    m.Save([id], changed);
    var book = Medabots.Data.Maps.StampBook.Load(Path.Combine(modDir, "studio", "stamps.json"));
    book.Add(new Medabots.Data.Maps.SavedStamp(Path.GetFileNameWithoutExtension(png), Medabots.Data.Maps.StampBook.TilesetKey(area.Tiles!),
        r.Width, r.Height, [null, r.Cells, null], Imported: true));
    Console.WriteLine($"{Path.GetFileName(png)} into area {id}: {r.NewTiles} new tiles ({r.ReusedTiles} reused), tileset {r.Tiles.Length / 32}/" +
                      $"{Medabots.Data.Maps.TilesetImport.MaxTiles}, banks {string.Join(",", r.BanksFilled)}" +
                      (r.Reduced ? $", colours {r.ColoursBefore} -> {r.ColoursAfter}" : "") + (at.Length == 2 ? $", painted at {at[0]},{at[1]}" : ""));
    return 0;
}

// a new map with a tileset of its own made of the picture (as the Studio's New map > its own tileset); the picture
// painted on its ground at the top left
static int ModNewMap(string modDir, int like, string png, int w16, int h16, string title)
{
    var m = Medabots.Data.Mods.NativeMod.Open(modDir, null);
    var id = m.FreeAreaId() ?? throw new InvalidDataException("no free map id");
    Medabots.Data.Maps.TilesetImportResult r;
    try
    {
        r = Medabots.Data.Maps.TilesetImport.NewTileset(RgbaPng.Read(File.ReadAllBytes(png)));
    }
    catch (InvalidOperationException e)
    {
        Console.Error.WriteLine($"mbtool: {e.Message}");
        return 1;
    }

    var area = Medabots.Data.Maps.MapEditing.NewArea(m.Areas, m.Areas.Areas[like], title.Length > 0 ? title : "New map", w16, h16, 0, id,
        Medabots.Data.Mods.NativeMod.MaxAreas - 1);
    var changed = m.GiveOwnTileset(area, r).ToHashSet();
    var ground = m.Areas.GfxData[area.Tilemaps[2]!];
    for (var i = 0; i < r.Cells.Length; i++)
    {
        Medabots.Data.Maps.MapRenderer.SetMapCell(area, ground, i % r.Width, i / r.Width, r.Cells[i]);
    }

    changed.UnionWith(area.Tilemaps.Select(n => n!));
    m.Save([id], changed);
    var book = Medabots.Data.Maps.StampBook.Load(Path.Combine(modDir, "studio", "stamps.json"));
    book.Add(new Medabots.Data.Maps.SavedStamp(Path.GetFileNameWithoutExtension(png), Medabots.Data.Maps.StampBook.TilesetKey(area.Tiles!),
        r.Width, r.Height, [null, r.Cells, null], Imported: true));
    Console.WriteLine($"map {id} \"{area.Title}\" {w16}x{h16}: own tileset {r.Tiles.Length / 32} tiles, banks {string.Join(",", r.BanksFilled)}" +
                      (r.Reduced ? $", colours {r.ColoursBefore} -> {r.ColoursAfter}" : ""));
    return 0;
}

static int Usage()
{
    Console.Error.WriteLine("""
        mbtool info <rom>                                  which base game the ROM is (or looks like)
        mbtool extract <rom> <project>                     the areas of an original ROM into a pret-style project
        mbtool new <rom> <project> <template> <overlay>    create a project from an original ROM
        mbtool build <project> <make command with {tree}>  save, generate and build; out/<name>.gba + .bps
        mbtool bps|ups|ips create <src> <dst> <patch>      make a patch
        mbtool bps|ups|ips apply <src> <patch> <dst>       apply one
        mbtool diff-areas <romA> <romB>                    what differs between the areas of two ROMs (Rokusho US layout)
        mbtool build-maps <project> <decomp tree>          put the project's areas into the decomp tree (generated .s + graphics)
        mbtool mod rewrite <mod> <out>                     read a Meda2 ReCore mod's maps and write them again (a check)
        mbtool mod import-png <mod> <area> <png> [x y]     a picture into the area's tileset (+ a stamp); x y: paint it there
        mbtool mod new-map <mod> <like> <png> <w> <h> [title]  a map with its own tileset from the picture (music etc. of <like>)
        mbtool lzstat <rom>                                LZ77 blobs of the area tables vs our compressor
        mbtool lz compress|decompress <in> <out>           GBA LZ77 (type 0x10)
        mbtool gfx bpp2png <in.4bpp[.lz]> <out.png> [--pal p.pal] [--width tiles]
        mbtool gfx png2bpp <in.png> <out.4bpp[.lz]> [--tiles N]
        mbtool pal gba2jasc <in.gbapal> <out.pal>
        mbtool pal jasc2gba <in.pal> <out.gbapal>
        """);
    return 2;
}

static int Write(string path, object content)
{
    Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(path))!);
    if (content is byte[] bytes)
    {
        File.WriteAllBytes(path, bytes);
    }
    else
    {
        File.WriteAllText(path, (string)content);
    }

    return 0;
}

static string? Option(string[] rest, string name) =>
    Array.IndexOf(rest, name) is var i and >= 0 && i + 1 < rest.Length ? rest[i + 1] : null;

static int Bpp2Png(string input, string output, string[] rest)
{
    var data = File.ReadAllBytes(input);
    var tiles = input.EndsWith(".lz", StringComparison.OrdinalIgnoreCase) ? Lz77.Decompress(data) : data;
    var width = int.Parse(Option(rest, "--width") ?? "16");
    var palette = Option(rest, "--pal") is { } pal
        ? JascPalette.Read(File.ReadAllText(pal)).Take(16).ToArray()
        : Enumerable.Range(0, 16).Select(i => GbaColor.FromRgb(i * 17, i * 17, i * 17)).ToArray();   // grey ramp
    var pixels = Gba4bpp.ToPixels(tiles, width, out var w, out var h);
    return Write(output, IndexedPng.Write(new IndexedImage(w, h, pixels, palette)));
}

static int Png2Bpp(string input, string output, string[] rest)
{
    var image = IndexedPng.Read(File.ReadAllBytes(input));
    if (image.Width % 8 != 0 || image.Height % 8 != 0)
    {
        throw new InvalidDataException($"{input}: width and height must be multiples of 8.");
    }

    var count = int.Parse(Option(rest, "--tiles") ?? (image.Width / 8 * (image.Height / 8)).ToString());
    var tiles = Gba4bpp.FromPixels(image.Pixels, image.Width, count);
    return Write(output, output.EndsWith(".lz", StringComparison.OrdinalIgnoreCase) ? Lz77.Compress(tiles) : tiles);
}

static int Extract(string romPath, string project)
{
    var rom = File.ReadAllBytes(romPath);
    var id = RomIdentity.Read(rom);
    if (id.Base is null)
    {
        Console.Error.WriteLine("Not an original ROM: a project starts from an untouched base game (see mbtool info).");
        return 1;
    }

    var set = Medabots.Data.Maps.AreaCodec.Extract(rom, id.Base);
    Medabots.Data.Project.ProjectMaps.Write(set, project);
    Console.WriteLine($"{id.Base.Id}: {set.Areas.Count} areas, {set.Gfx.Count} graphics, {set.Segments.Count} record blocks -> {project}");
    return 0;
}

static int BuildMaps(string project, string tree)
{
    var set = Medabots.Data.Project.ProjectMaps.Read(project);
    Medabots.Data.Build.MapsInstaller.Install(tree, set);
    Console.WriteLine($"{set.Areas.Count} areas, {set.Gfx.Count} graphics -> {tree}");
    return 0;
}

static int DiffAreas(string pathA, string pathB)
{
    var game = RomIdentity.BaseGames.First(g => g.Id == "rokusho-us");
    // a built ROM: its tables by symbol, from the linker map next to it (they move when a region grows)
    Medabots.Data.Rom.AreaTables? Tables(string rom) =>
        File.Exists(Path.ChangeExtension(rom, ".map"))
            ? Medabots.Data.Rom.AreaTables.FromLinkerMap(Path.ChangeExtension(rom, ".map"), Medabots.Data.Rom.AreaTables.For(game)!)
            : null;
    var a = Medabots.Data.Maps.AreaCodec.ExtractLoose(File.ReadAllBytes(pathA), game, Tables(pathA));
    var b = Medabots.Data.Maps.AreaCodec.ExtractLoose(File.ReadAllBytes(pathB), game, Tables(pathB));
    var diffs = 0;
    for (var i = 0; i < a.Areas.Count; i++)
    {
        var (x, y) = (a.Areas[i], b.Areas[i]);
        var gx = new[] { x.Tiles, x.AnimTiles, x.Tilemaps[0], x.Tilemaps[1], x.Tilemaps[2], x.Palette };
        var gy = new[] { y.Tiles, y.AnimTiles, y.Tilemaps[0], y.Tilemaps[1], y.Tilemaps[2], y.Palette };
        string[] what = ["tiles", "anim tiles", "layer 1", "layer 2", "layer 3", "palette"];
        for (var k = 0; k < gx.Length; k++)
        {
            var dx = gx[k] is null ? [] : a.GfxData[gx[k]!];
            var dy = gy[k] is null ? [] : b.GfxData[gy[k]!];
            if (!dx.AsSpan().SequenceEqual(dy))
            {
                diffs++;
                var cells = k is >= 2 and <= 4 && dx.Length == dy.Length
                    ? $" ({Enumerable.Range(0, dx.Length / 2).Count(c => dx[c * 2] != dy[c * 2] || dx[c * 2 + 1] != dy[c * 2 + 1])} u16 differ)" : "";
                Console.WriteLine($"{x.Name}: {what[k]} differs{cells}");
            }
        }

        foreach (var kind in Enum.GetValues<Medabots.Data.Rom.AreaDataKind>())
        {
            var ox = x.Owners.GetValueOrDefault(kind, -1);
            var oy = y.Owners.GetValueOrDefault(kind, -1);
            if (kind is Medabots.Data.Rom.AreaDataKind.TileAnim or Medabots.Data.Rom.AreaDataKind.SpriteSheets)
            {
                continue;       // raw formats: their length is not known without the original layout
            }

            var sx = ox < 0 ? [] : Medabots.Data.Maps.AreaCodec.Serialize(a.Areas[ox], kind);
            var sy = oy < 0 ? [] : Medabots.Data.Maps.AreaCodec.Serialize(b.Areas[oy], kind);
            if (!sx.AsSpan().SequenceEqual(sy))
            {
                diffs++;
                Console.WriteLine($"{x.Name}: {kind} differs");
            }
        }

        if (x.Width != y.Width || x.Height != y.Height || x.Song != y.Song || x.Type != y.Type)
        {
            diffs++;
            Console.WriteLine($"{x.Name}: size/song/type differ");
        }
    }

    Console.WriteLine($"{diffs} differences");
    return diffs == 0 ? 0 : 1;
}

static int New(string rom, string project, string template, string overlay)
{
    var p = Medabots.Data.Project.StudioProject.Create(rom, project, template, overlay, new Progress<string>(Console.WriteLine));
    Console.WriteLine($"{p.Base?.Name}: project {p.Name} with {p.Areas.Areas.Count} maps");
    return 0;
}

static int BuildProject(string project, string make)
{
    var p = Medabots.Data.Project.StudioProject.Open(project);
    var r = p.BuildAsync(make, new Progress<string>(Console.WriteLine)).GetAwaiter().GetResult();
    if (r.Ok)
    {
        Console.WriteLine($"ROM {r.Rom}");
        Console.WriteLine($"patch {r.Patch}");
    }
    else
    {
        Console.WriteLine("build failed:");
        Console.WriteLine(r.Log[Math.Max(0, r.Log.Length - 2000)..]);
    }
    return r.Ok ? 0 : 1;
}

static int Info(string path)
{
    var id = RomIdentity.Read(File.ReadAllBytes(path));
    Console.WriteLine($"title {id.Title}  code {id.Code}  rev {id.Revision}  size {id.Size}  sha1 {id.Sha1}");
    Console.WriteLine(id.Base is { } b
        ? $"original: {b.Id} ({b.Name})"
        : id.LooksLike is { } l ? $"NOT an original: modified {l.Name}? (game code {id.Code})" : "unknown ROM");
    return id.IsOriginal ? 0 : 1;
}

static int LzStat(string path)
{
    var rom = File.ReadAllBytes(path);
    var id = RomIdentity.Read(rom);
    if (id.Base is null || AreaTables.For(id.Base) is not { } t)
    {
        Console.Error.WriteLine($"no area tables for this ROM yet ({id.Base?.Id ?? id.Code})");
        return 1;
    }

    var blobs = new SortedSet<int>();
    for (var area = 0; area < t.AreaCount; area++)
    {
        foreach (var slot in new[] { t.BgTiles + area * 4, t.AnimBgTiles + area * 4 }
                     .Concat(Enumerable.Range(0, 3).Select(l => t.BgTilemaps + area * 12 + l * 4)))
        {
            if (AreaTables.Pointer(rom, slot) is var p and >= 0 && rom[p] == Lz77.Type)
            {
                blobs.Add(p);
            }
        }
    }

    int same = 0;
    long originalBytes = 0, ourBytes = 0;
    foreach (var p in blobs)
    {
        var plain = Lz77.Decompress(rom, p, out var consumed);
        var packed = Lz77.Compress(plain, pad: false);
        originalBytes += consumed;
        ourBytes += packed.Length;
        same += packed.AsSpan().SequenceEqual(rom.AsSpan(p, consumed)) ? 1 : 0;
    }

    Console.WriteLine($"{id.Base.Id}: {blobs.Count} LZ77 blobs in the area tables; byte-identical {same}; original {originalBytes} bytes, ours {ourBytes}");
    return same == blobs.Count ? 0 : 1;
}
