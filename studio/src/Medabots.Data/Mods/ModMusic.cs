namespace Medabots.Data.Mods;

/// <summary>
/// A Meda2 ReCore mod's songs (docs/MODS.md of the Native, "Music"): music/NNN.ogg (Ogg Vorbis) plays in place of the
/// game's song NNN. 001-053 are the game's songs (000 is its silence: refused), 054-254 new ones only an .ogg plays.
/// The Studio checks what it can see (the name, the Ogg Vorbis header); the loop comments and the rest are the
/// engine's to check (--mod-check).
/// </summary>
public static class ModMusic
{
    public const int GameSongs = 54, MaxSong = 254;

    /// <summary>The song number of a file name (005.ogg, 120.ogg), or -1: three digits at least, no leading zero past three, 1-254.</summary>
    public static int NumberOf(string fileName)
    {
        if (!fileName.EndsWith(".ogg", StringComparison.OrdinalIgnoreCase))
        {
            return -1;
        }

        var d = fileName[..^4];
        if (d.Length < 3 || !d.All(char.IsAsciiDigit) || (d.Length > 3 && d[0] == '0') || !int.TryParse(d, out var n))
        {
            return -1;
        }

        return n is >= 1 and <= MaxSong ? n : -1;
    }

    public static string FileName(int n) => $"{n:D3}.ogg";

    /// <summary>The songs of a mod's music/ folder by number (other files left out).</summary>
    public static SortedDictionary<int, string> Files(string dir)
    {
        var found = new SortedDictionary<int, string>();
        if (!Directory.Exists(dir))
        {
            return found;
        }

        foreach (var f in Directory.EnumerateFiles(dir, "*.ogg"))
        {
            if (NumberOf(Path.GetFileName(f)) is var n and > 0)
            {
                found[n] = f;
            }
        }

        return found;
    }

    /// <summary>Null when the file starts as an Ogg Vorbis stream does, else the reason.</summary>
    public static string? Check(string path)
    {
        var head = new byte[64];
        int got;
        using (var f = File.OpenRead(path))
        {
            got = f.Read(head, 0, head.Length);
        }

        if (got < 35 || head[0] != 'O' || head[1] != 'g' || head[2] != 'g' || head[3] != 'S')
        {
            return "not an Ogg file";
        }

        // the first page's packet: 0x01 "vorbis" (after the 27-byte page header and its segment table)
        var at = 27 + head[26];
        return at + 7 <= got && head[at] == 1 && head.AsSpan(at + 1, 6).SequenceEqual("vorbis"u8) ? null : "an Ogg file but not Vorbis";
    }

    /// <summary>The next song number with no file in the folder from <paramref name="first"/> (new songs: 54).</summary>
    public static int NextFree(string dir, int first = GameSongs)
    {
        var have = Files(dir);
        for (var n = first; n <= MaxSong; n++)
        {
            if (!have.ContainsKey(n))
            {
                return n;
            }
        }

        return first;
    }
}
