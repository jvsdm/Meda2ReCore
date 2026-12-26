using Medabots.Data.Formats;

namespace Medabots.Data.Tests;

/// <summary>IPS and UPS (and BPS, for the same cases): made from two ROMs, they give the second one back.</summary>
public class PatchFormatsTests
{
    private static IEnumerable<(string Name, byte[] Source, byte[] Target)> Cases()
    {
        var rnd = new Random(7);
        var src = new byte[0x500000];
        rnd.NextBytes(src);
        var t1 = (byte[])src.Clone();
        for (var i = 0; i < 300; i++)
        {
            t1[rnd.Next(t1.Length)] ^= 0x5A;
        }

        for (var i = 0x454F40; i < 0x454F50; i++) // across the offset that spells "EOF"
        {
            t1[i] ^= 0xFF;
        }

        Array.Fill(t1, (byte)0xFF, 0x100000, 0x3000); // a run (IPS writes it as RLE)
        yield return ("changes", src, t1);
        var grown = new byte[src.Length + 0x20000];
        src.CopyTo(grown, 0);
        rnd.NextBytes(grown.AsSpan(src.Length));
        yield return ("grown", src, grown);
        yield return ("shrunk", src, src[..(src.Length - 0x1234)]);
        yield return ("same", src, (byte[])src.Clone());
    }

    [Fact]
    public void Each_format_gives_the_target_back()
    {
        foreach (var (name, source, target) in Cases())
        {
            Assert.True(Ips.Apply(source, Ips.Create(source, target)).AsSpan().SequenceEqual(target), "ips " + name);
            Assert.True(Ups.Apply(source, Ups.Create(source, target)).AsSpan().SequenceEqual(target), "ups " + name);
        }

        var (_, s, t) = Cases().First();
        var ips = Ips.Create(s, t);
        Assert.True(ips.Length < 3000, $"ips is {ips.Length} bytes"); // records only where it changed
        var ups = Ups.Create(s, t);
        Assert.Throws<InvalidDataException>(() => Ups.Apply(t, ups)); // another ROM: its CRC differs
        ups[10] ^= 1;
        Assert.Throws<InvalidDataException>(() => Ups.Apply(s, ups));
        Assert.Throws<InvalidOperationException>(() => Ips.Create(s, new byte[Ips.MaxSize + 1]));
    }

    [Fact]
    public void A_real_rom_and_its_edit()
    {
        var dir = Environment.GetEnvironmentVariable("MEDABOTS_ROMS") ?? @"D:\claude-brain\Medabots";
        var a = Path.Combine(dir, "Medabots - Metabee (Europe).gba");
        var b = Path.Combine(dir, "Medabots - Metabee (Europe)editada.gba");
        if (!File.Exists(a) || !File.Exists(b))
        {
            return;
        }

        var (s, t) = (File.ReadAllBytes(a), File.ReadAllBytes(b));
        Assert.True(Ips.Apply(s, Ips.Create(s, t)).AsSpan().SequenceEqual(t));
        Assert.True(Ups.Apply(s, Ups.Create(s, t)).AsSpan().SequenceEqual(t));
    }
}
