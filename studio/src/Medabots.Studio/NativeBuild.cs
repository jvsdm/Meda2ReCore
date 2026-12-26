namespace Medabots.Studio;

/// <summary>
/// Is the Meda2 ReCore the Studio runs (settings "native_exe") the right one? The two ship in the same release and must
/// stay together: the exe keeps its version as "MEDA2RECORE_VERSION=x.y" (port_main.c), the Studio's is its assembly
/// version. On a development machine the exe is also checked against the sources next to it (Medabots-Native, built by
/// tools/native/dev_build.py).
/// </summary>
public static class NativeBuild
{
    private static readonly byte[] Marker = "MEDA2RECORE_VERSION="u8.ToArray();

    /// <summary>This Studio's release, the csproj's Version ("1.0", "1.1-beta-1"); without the build's "+commit".</summary>
    public static string StudioVersion
    {
        get
        {
            var info = typeof(NativeBuild).Assembly
                .GetCustomAttributes(typeof(System.Reflection.AssemblyInformationalVersionAttribute), false)
                .OfType<System.Reflection.AssemblyInformationalVersionAttribute>().FirstOrDefault()?.InformationalVersion;
            if (!string.IsNullOrEmpty(info))
            {
                return info.Split('+')[0];
            }

            var v = typeof(NativeBuild).Assembly.GetName().Version;
            return v is null ? "?" : $"{v.Major}.{v.Minor}";
        }
    }

    /// <summary>The release the exe says it is, null when it has no version (older than 1.0) or is missing.</summary>
    public static string? GameVersion(string exe)
    {
        if (!File.Exists(exe))
        {
            return null;
        }

        var data = File.ReadAllBytes(exe).AsSpan();
        var at = data.IndexOf(Marker);
        if (at < 0)
        {
            return null;
        }

        var rest = data[(at + Marker.Length)..];
        var end = rest.IndexOf((byte)0);
        return System.Text.Encoding.ASCII.GetString(end < 0 ? rest[..Math.Min(16, rest.Length)] : rest[..end]);
    }

    /// <summary>Not the same release (Play refuses then): what to tell the user; null when they match or the exe is missing.</summary>
    public static string? Mismatch(string exe)
    {
        if (!File.Exists(exe))
        {
            return null;
        }

        var game = GameVersion(exe);
        return game == StudioVersion
            ? null
            : $"This Meda2Studio is {StudioVersion}, the Meda2 ReCore it uses is {game ?? "older than 1.0"} ({exe}). They go together: " +
              "download both from the same release and unzip them in the same place.";
    }

    /// <summary>What to tell the user, null when it is fine (or missing: each screen says that itself).</summary>
    public static string? Warning(string exe)
    {
        if (Mismatch(exe) is { } other)
        {
            return other;
        }

        if (!File.Exists(exe))
        {
            return null;
        }

        var built = File.GetLastWriteTimeUtc(exe);
        for (var d = Directory.GetParent(exe); d is not null; d = d.Parent)
        {
            var native = Path.Combine(d.FullName, "Medabots-Native");
            if (!File.Exists(Path.Combine(native, "platform", "pc", "port_main.c")))
            {
                continue;
            }

            var newer = new[] { "src", "include", Path.Combine("platform", "pc") }.Select(s => Path.Combine(native, s)).Where(Directory.Exists)
                .SelectMany(s => Directory.EnumerateFiles(s, "*.*", SearchOption.AllDirectories))
                .Any(f => f[^2..] is ".c" or ".h" && File.GetLastWriteTimeUtc(f) > built);
            return newer ? "Meda2 ReCore's code changed after the exe the Studio uses: run Medabots-Native/tools/native/dev_build.py." : null;
        }

        return null;
    }
}
