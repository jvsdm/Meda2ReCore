using System.Security.Cryptography;
using System.Text;

namespace Medabots.Data.Rom;

/// <summary>A base game the Studio builds on (ARQUITETURA.md, A0): one of the six original ROMs.</summary>
public sealed record BaseGame(string Id, string Name, string Title, string Code, string Sha1, GameVersion Version, GameRegion Region);

public enum GameVersion { Metabee, Rokusho }

public enum GameRegion { Us, Eu, Jp }

/// <summary>What a ROM file is: its header and, when it is an untouched original, the base game.</summary>
public sealed record RomIdentity(string Title, string Code, int Revision, string Sha1, int Size, BaseGame? Base)
{
    public bool IsOriginal => Base is not null;

    /// <summary>The six originals. Kabuto = Metabee, Kuwagata = Rokusho (same beetle / stag pair).</summary>
    public static readonly IReadOnlyList<BaseGame> BaseGames =
    [
        new("metabee-us", "Medabots Metabee (USA)", "MEDABOTSMTBV", "A8BE", "ca185b65ab50ef89a10c8db00d9cd76626b81610", GameVersion.Metabee, GameRegion.Us),
        new("rokusho-us", "Medabots Rokusho (USA)", "MEDABOTSRKSV", "A9BE", "c4572428ea97b302f699a3b4eba2a1f0e87c1c9c", GameVersion.Rokusho, GameRegion.Us),
        new("metabee-eu", "Medabots Metabee (Europe)", "MEDABOTSMTBV", "A8BP", "74b72bfff8bdd668069d73263d73419f23781646", GameVersion.Metabee, GameRegion.Eu),
        new("rokusho-eu", "Medabots Rokusho (Europe)", "MEDABOTSRKSV", "A9BP", "fc44b80f3e71effc33d8e05a74888cb885c32eb0", GameVersion.Rokusho, GameRegion.Eu),
        new("kabuto-jp", "Medarot 2 Core Kabuto", "MEDACOREKBT", "A5KJ", "cb1e070c2cf9ba7c7ce7c102e69e7815941ca5f1", GameVersion.Metabee, GameRegion.Jp),
        new("kuwagata-jp", "Medarot 2 Core Kuwagata", "MEDACOREKWG", "A5QJ", "868157b4d047f7f5f2a9c30577d082dc59b763b2", GameVersion.Rokusho, GameRegion.Jp),
    ];

    public static RomIdentity Read(ReadOnlySpan<byte> rom)
    {
        if (rom.Length < 0xC0)
        {
            throw new InvalidDataException("Too small to be a GBA ROM.");
        }

        var title = Encoding.ASCII.GetString(rom.Slice(0xA0, 12)).TrimEnd('\0', ' ');
        var code = Encoding.ASCII.GetString(rom.Slice(0xAC, 4));
        var sha1 = Convert.ToHexStringLower(SHA1.HashData(rom));
        var known = BaseGames.FirstOrDefault(b => b.Sha1 == sha1);
        return new RomIdentity(title, code, rom[0xBC], sha1, rom.Length, known);
    }

    /// <summary>The base game a modified ROM was most likely made from (same game code), for a friendly warning.</summary>
    public BaseGame? LooksLike => Base ?? BaseGames.FirstOrDefault(b => b.Code == Code);
}
