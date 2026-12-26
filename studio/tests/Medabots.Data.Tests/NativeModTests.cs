using System.Text.Json.Nodes;
using Medabots.Data.Maps;
using Medabots.Data.Mods;
using Medabots.Data.Rom;

namespace Medabots.Data.Tests;

/// <summary>
/// Mods of Meda2 ReCore (NativeMod). The real mod is the remake's export (MEDABOTS_MOD_M1CORE, default the test tree of the
/// native build); the tests that need it pass without checking when it is not there, as the ROM tests.
/// </summary>
public class NativeModTests
{
    private static readonly string M1Core = Environment.GetEnvironmentVariable("MEDABOTS_MOD_M1CORE")
        ?? @"D:\claude-brain\Medabots\build\scratch\native_mods\build_native\mods\m1core";

    private static string TempDir()
    {
        var d = Path.Combine(Path.GetTempPath(), "mbstudio-test-" + Guid.NewGuid().ToString("N")[..8]);
        Directory.CreateDirectory(d);
        return d;
    }

    private static byte[] Seg(Area owner, AreaDataKind kind) => AreaCodec.Serialize(owner, kind)
        .Concat(kind == AreaDataKind.Exits ? (owner.Exits ?? []).Select(e => (byte)(e.Value >> 8)) : []).ToArray();

    [Fact]
    public void M1core_survives_a_write_and_a_read()
    {
        if (!File.Exists(Path.Combine(M1Core, "manifest.json")))
        {
            return;
        }

        var mod = NativeMod.Open(M1Core, null);
        Assert.Equal(141, mod.ModAreas.Count);
        Assert.Equal("m1", mod.FirstRuleset);
        Assert.Equal((2, 5, 5), mod.Start("m1"));

        var dir = TempDir();
        try
        {
            mod.WriteAllMaps(dir);
            var back = NativeMod.Open(dir, null);
            Assert.Equal(mod.ModAreas, back.ModAreas);
            foreach (var id in mod.ModAreas)
            {
                var (a, b) = (mod.Areas.Areas[id], back.Areas.Areas[id]);
                Assert.Equal((a.Width, a.Height, a.Song, a.Type, a.TownMapPlace), (b.Width, b.Height, b.Song, b.Type, b.TownMapPlace));
                Assert.Equal(a.BattleSettings, b.BattleSettings);
                Assert.Equal(a.EncounterGroups, b.EncounterGroups);
                Assert.Equal(a.Owners.OrderBy(k => k.Key), b.Owners.OrderBy(k => k.Key));
                foreach (var kind in a.Owners.Keys.Where(a.Owns))
                {
                    Assert.Equal(Seg(a, kind), Seg(b, kind));
                }

                foreach (var (na, nb) in new[] { a.Tiles, a.AnimTiles, a.Palette }.Concat(a.Tilemaps)
                             .Zip(new[] { b.Tiles, b.AnimTiles, b.Palette }.Concat(b.Tilemaps)))
                {
                    Assert.Equal(na, nb);
                    if (na is not null)
                    {
                        Assert.Equal(mod.Areas.GfxData[na], back.Areas.GfxData[nb!]);
                    }
                }
            }

            // fields of other tools (the remake's notes on each NPC) stay in the files
            var npcs = JsonNode.Parse(File.ReadAllText(Path.Combine(dir, "maps", "area_002", "npcs.json")))!;
            Assert.NotNull(npcs["npcs"]![0]!["shingata"]);
        }
        finally
        {
            Directory.Delete(dir, true);
        }
    }

    [Fact]
    public void Areas_go_past_255()
    {
        if (!File.Exists(Path.Combine(M1Core, "manifest.json")))
        {
            return;
        }

        var dir = TempDir();
        try
        {
            NativeMod.Open(M1Core, null).WriteAllMaps(dir);
            var mod = NativeMod.Open(dir, null);
            Assert.Equal(NativeMod.GameAreas, mod.Areas.Areas.Count);   // no 65535 empty areas: only up to the last id
            var far = MapEditing.NewArea(mod.Areas, mod.Areas.Areas[2], "Far", 15, 10, 0, 1300, NativeMod.MaxAreas - 1);
            Assert.Equal(1301, mod.Areas.Areas.Count);
            Assert.Same(far, mod.Areas.Areas[1300]);
            Assert.Throws<InvalidOperationException>(() =>
                MapEditing.NewArea(mod.Areas, mod.Areas.Areas[2], "Too far", 15, 10, 0, NativeMod.MaxAreas, NativeMod.MaxAreas - 1));
            // a warp of area 2 to it: past 255 the id's high byte is in the unused bytes, to_area the whole id in the file
            var a2 = mod.Areas.Areas[2];
            var w = a2.Warps![0].WithTarget(1300);
            Assert.Equal((1300 & 0xFF, Warp.FarMark, 1300 >> 8, 1300), (w.ToArea, w.Unused0, w.Unused1, w.Target));
            Assert.Equal((0, 0, 7), (w.WithTarget(7).Unused0, w.WithTarget(7).Unused1, w.WithTarget(7).Target));
            a2.Warps[0] = w;
            var file = Path.Combine(dir, "maps", "area_002", "warps.json");
            mod.Save([2, 1300], far.Tilemaps.Where(n => n is not null).Select(n => n!));
            var j = JsonNode.Parse(File.ReadAllText(file))!["warps"]![0]!;
            Assert.Equal((1300, 0, 0), ((int)j["to_area"]!, (int)j["unused"]![0]!, (int)j["unused"]![1]!));
            Assert.True(Directory.Exists(Path.Combine(dir, "maps", "area_1300")));

            var back = NativeMod.Open(dir, null);
            Assert.Contains(1300, back.ModAreas);
            Assert.Equal(1301, back.Areas.Areas.Count);
            Assert.Equal(w, back.Areas.Areas[2].Warps![0]);
            Assert.Equal(141, back.FreeAreaId());   // the first id without a map (the M1 mod has 0-140)
            Assert.Equal((int?)300, NativeMod.FolderAreaId("area_300"));
            Assert.Null(NativeMod.FolderAreaId("area_0300"));
            Assert.Null(NativeMod.FolderAreaId("area_65535"));
            Assert.Null(NativeMod.FolderAreaId("area_12"));
        }
        finally
        {
            Directory.Delete(dir, true);
        }
    }

    [Fact]
    public void Random_battles_as_a_list_with_their_own_chances()
    {
        // the 4 groups as a list: a battle in two groups is one row with both chances
        var rows = RandomBattles.FromGroups([7, 9, 7, 12]);
        Assert.Equal([(7, 60), (9, 30), (12, 10)], rows.Select(r => (r.Battle, r.Chance)));
        Assert.Null(RandomBattles.Check(rows, _ => false));
        rows[0].Chance = 50;
        Assert.Contains("add up to 90, not 100", RandomBattles.Check(rows, _ => false));
        rows[0].Chance = 60;
        rows.Add(new RandomBattle { Battle = 300, Chance = 0 });
        Assert.Contains("\"chance\" is 1-100", RandomBattles.Check(rows, _ => true));
        rows[3].Chance = 10;
        rows[2].Chance = 0;
        rows.RemoveAt(2);
        Assert.Contains("battle 300 is not the game's (0-245) nor a battles/300.json", RandomBattles.Check(rows, _ => false));
        Assert.Null(RandomBattles.Check(rows, id => id == 300));
        Assert.Null(RandomBattles.Read(new JsonArray(1, 2, 3, 4)));   // the 4 numbers are not the list

        if (!File.Exists(Path.Combine(M1Core, "manifest.json")))
        {
            return;
        }

        var dir = TempDir();
        try
        {
            NativeMod.Open(M1Core, null).WriteAllMaps(dir);
            var mod = NativeMod.Open(dir, null);
            mod.Areas.Areas[2].RandomBattles = [new RandomBattle { Battle = 5, Chance = 75 }, new RandomBattle { Battle = 300, Chance = 25 }];
            mod.Save([2], []);
            var j = JsonNode.Parse(File.ReadAllText(Path.Combine(dir, "maps", "area_002", "area.json")))!["encounter_groups"]!;
            Assert.Equal((300, 25), ((int)j[1]!["battle"]!, (int)j[1]!["chance"]!));
            var back = NativeMod.Open(dir, null).Areas.Areas[2];
            Assert.Equal([(5, 75), (300, 25)], back.RandomBattles!.Select(r => (r.Battle, r.Chance)));
            var again = NativeMod.Open(dir, null);   // back to the 4 groups: the numbers are written again
            again.Areas.Areas[2].RandomBattles = null;
            again.Save([2], []);
            Assert.Null(NativeMod.Open(dir, null).Areas.Areas[2].RandomBattles);
            Assert.Equal(4, JsonNode.Parse(File.ReadAllText(Path.Combine(dir, "maps", "area_002", "area.json")))!["encounter_groups"]!.AsArray().Count);
        }
        finally
        {
            Directory.Delete(dir, true);
        }
    }

    [Fact]
    public void Saving_writes_only_what_changed()
    {
        if (!File.Exists(Path.Combine(M1Core, "manifest.json")))
        {
            return;
        }

        var dir = TempDir();
        try
        {
            NativeMod.Open(M1Core, null).WriteAllMaps(dir);
            var mod = NativeMod.Open(dir, null);
            var area = mod.Areas.Areas[2];
            var layer = area.Tilemaps[0]!;
            var before = Directory.GetFiles(dir, "*", SearchOption.AllDirectories).ToDictionary(f => f, File.GetLastWriteTimeUtc);
            Thread.Sleep(20);

            var data = mod.Areas.GfxData[layer];
            data[MapLayer.HeaderBytes] ^= 1;                // one cell of layer 1
            area.Collision![0] = 1;
            mod.Save([2], [layer]);

            var changed = before.Where(kv => File.GetLastWriteTimeUtc(kv.Key) != kv.Value).Select(kv => Path.GetRelativePath(dir, kv.Key).Replace('\\', '/')).ToHashSet();
            Assert.Contains("maps/gfx/" + layer[NativeMod.GfxPrefix.Length..] + ".lz", changed);
            Assert.Contains("maps/area_002/collision.txt", changed);
            Assert.DoesNotContain("maps/area_003/area.json", changed);
            Assert.All(changed, f => Assert.True(f.StartsWith("maps/area_002/", StringComparison.Ordinal) || f.StartsWith("maps/gfx/", StringComparison.Ordinal), f));

            var back = NativeMod.Open(dir, null);
            Assert.Equal(data, back.Areas.GfxData[layer]);
            Assert.Equal(1, back.Areas.Areas[2].Collision![0]);
        }
        finally
        {
            Directory.Delete(dir, true);
        }
    }

    [Fact]
    public void A_new_mod_has_a_manifest_the_game_reads()
    {
        var dir = Path.Combine(TempDir(), "meu_mod");
        try
        {
            var mod = NativeMod.Create(dir, "meu_mod", "Meu mod", "eu", null);
            Assert.Empty(mod.ModAreas);
            Assert.Equal("meu_mod", mod.FirstRuleset);
            var json = JsonNode.Parse(File.ReadAllText(Path.Combine(dir, "manifest.json")))!;
            Assert.Equal(2, (int)json["api"]!);
            Assert.Equal("none", (string)json["rulesets"]![0]!["base"]!);
            Assert.Throws<IOException>(() => NativeMod.Create(dir, "meu_mod", "x", "x", null));
            Assert.Throws<InvalidDataException>(() => NativeMod.Create(Path.Combine(dir, "..", "b"), "Mod Ruim", "x", "x", null));
        }
        finally
        {
            Directory.Delete(Path.GetDirectoryName(dir)!, true);
        }
    }
}
