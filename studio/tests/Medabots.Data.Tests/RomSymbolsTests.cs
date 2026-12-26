using Medabots.Data.Rom;

namespace Medabots.Data.Tests;

/// <summary>The ROM's names: what an address is, a name's address, and who points at a table (Rokusho US).</summary>
public class RomSymbolsTests
{
    [Fact]
    public void Names_addresses_and_pointers()
    {
        var syms = RomSymbols.RokushoUs;
        Assert.True(syms.All.Count > 5000);
        Assert.Equal(0x483E50, syms.Resolve("gShopStock"));
        Assert.Equal(0x483E50, syms.Resolve("gshopstock"));
        Assert.Equal(0x483E50, syms.Resolve("0x08483E50"));
        Assert.Equal(0x483E50, syms.Resolve("483e50"));
        Assert.Equal(-1, syms.Resolve("no such name"));
        Assert.Equal("gShopStock", syms.Describe(0x483E50));
        Assert.Equal("gShopStock + 0x8", syms.Describe(0x483E58));
        Assert.Equal(0x3B6E24, syms.Resolve("gAbilityHelpMessages"));
        Assert.Contains(syms.Search("ShopStock"), s => s.Name == "gShopStock");

        var path = Path.Combine(Environment.GetEnvironmentVariable("MEDABOTS_ROMS") ?? @"D:\claude-brain\Medabots", "Medabots - Rokusho (USA).gba");
        if (!File.Exists(path))
        {
            return;
        }

        var rom = File.ReadAllBytes(path);
        // the code that reads the shop's stock keeps its address in a literal pool
        var who = RomSymbols.PointersTo(rom, 0x483E50);
        Assert.NotEmpty(who);
        Assert.All(who, w => Assert.Equal(0, w % 4));
        // a function called through a table: a Thumb pointer (+1)
        var fn = syms.Resolve("shop_list_init");
        Assert.True(fn > 0);
        Assert.NotEmpty(RomSymbols.PointersTo(rom, fn));
        Assert.Contains(RomSymbols.PointersTo(rom, fn), w => syms.At(w)?.Name == "gShopListHandlers");
    }
}
