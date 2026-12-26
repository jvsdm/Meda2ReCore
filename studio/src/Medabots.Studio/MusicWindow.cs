using System.Diagnostics;
using System.Runtime.InteropServices;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Layout;
using Avalonia.Media;
using Avalonia.Platform.Storage;
using Medabots.Data.Mods;
using Medabots.Data.Project;

namespace Medabots.Studio;

/// <summary>
/// The songs: the game's 1-53 (each named by the maps that play it) and a Meda2 ReCore mod's music/NNN.ogg, which
/// replace a game song or add a new one (54-254). A song is heard through Meda2 ReCore (--song N, --song-mod: the
/// engine plays it alone and writes a WAV), so what plays here is what the game plays.
/// </summary>
public sealed class MusicWindow : Window
{
    private readonly StudioProject _project;
    private readonly StudioSettings _settings;
    private readonly Action<string> _status;
    private readonly TextBlock _note = new() { Opacity = 0.7, Margin = new Thickness(10, 0, 10, 6), TextWrapping = TextWrapping.Wrap };
    private readonly StackPanel _rows = new() { Margin = new Thickness(8), Spacing = 2 };
    private static readonly IBrush ModBrush = new SolidColorBrush(Color.FromArgb(0x40, 0x3E, 0x9E, 0x5A));
    private string? _playing;

    public MusicWindow() : this(null!, null!, _ => { })
    {
    }

    public MusicWindow(StudioProject project, StudioSettings settings, Action<string> status)
    {
        _project = project;
        _settings = settings;
        _status = status;
        Title = "Music — " + (project?.Name ?? "");
        Width = 980;
        Height = 720;
        WindowStartupLocation = WindowStartupLocation.CenterOwner;
        var add = new Button { Content = "Add a new song (.ogg)…" };
        add.Click += async (_, _) => await Replace(ModMusic.NextFree(MusicDir));
        var stop = new Button { Content = "■ Stop" };
        stop.Click += (_, _) => Stop();
        var bar = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8, Margin = new Thickness(10, 6) };
        bar.Children.Add(stop);
        if (project?.IsMod == true)
        {
            bar.Children.Add(add);
        }

        var top = new StackPanel();
        top.Children.Add(bar);
        top.Children.Add(_note);
        var dock = new DockPanel();
        DockPanel.SetDock(top, Dock.Top);
        dock.Children.Add(top);
        dock.Children.Add(new ScrollViewer { Content = _rows });
        Content = dock;
        Closed += (_, _) => Stop();
        if (project is not null)
        {
            Fill();
        }
    }

    private string MusicDir => _project.IsMod ? Path.Combine(_project.Mod!.Root, "music") : Path.Combine(_project.Root, "music");

    /// <summary>"NNN  label" for each song id 0-254 of the project: the maps that play it, the mod's .ogg, silence.</summary>
    public static string[] Labels(StudioProject project)
    {
        var mine = project.IsMod ? ModMusic.Files(Path.Combine(project.Mod!.Root, "music")) : [];
        var users = project.Areas.Areas.GroupBy(a => (int)a.Song).ToDictionary(g => g.Key, g => g.Select(a => a.Title ?? a.Name).Distinct().ToList());
        var labels = new string[ModMusic.MaxSong + 1];
        for (var n = 0; n <= ModMusic.MaxSong; n++)
        {
            var what = n == 0 ? "silence (stops the music)"
                : mine.ContainsKey(n) ? (n < ModMusic.GameSongs ? "the mod's .ogg (replaces the game's)" : "the mod's .ogg")
                : n < ModMusic.GameSongs ? "the game's" : "new song: no .ogg (silence)";
            if (users.TryGetValue(n, out var maps))
            {
                what += " — " + string.Join(", ", maps.Take(3)) + (maps.Count > 3 ? $" +{maps.Count - 3}" : "");
            }

            labels[n] = $"{n:D3}  {what}";
        }

        return labels;
    }

    private void Fill()
    {
        _rows.Children.Clear();
        var mine = _project.IsMod ? ModMusic.Files(MusicDir) : [];
        var labels = Labels(_project);
        var bad = new List<string>();
        foreach (var (n, path) in mine)
        {
            if (ModMusic.Check(path) is { } err)
            {
                bad.Add($"music/{Path.GetFileName(path)}: {err}");
            }
        }

        for (var n = 1; n <= ModMusic.MaxSong; n++)
        {
            if (n < ModMusic.GameSongs || mine.ContainsKey(n))
            {
                _rows.Children.Add(Row(n, labels[n], mine.ContainsKey(n)));
            }
        }

        _note.Text = (_project.IsMod
                         ? $"The game's songs 001-053 and the mod's ({mine.Count}, green). A mod's music/NNN.ogg (Ogg Vorbis) plays in place of song NNN; " +
                           "054-254 are new songs: give one to a map (its Music) or play it from a script. Loop: the file's LOOPSTART and LOOPLENGTH comments " +
                           "(samples), else the whole song. "
                         : "The game's songs. Replacing a song with an .ogg is for Meda2 ReCore mods. ") +
                     "▶ plays the song through Meda2 ReCore (30 s), as the game plays it." +
                     (bad.Count > 0 ? "\nThe game refuses: " + string.Join("; ", bad) : "");
    }

    private Control Row(int n, string label, bool mine)
    {
        var grid = new Grid { ColumnDefinitions = new ColumnDefinitions("Auto,*,Auto,Auto,Auto") };
        var play = new Button { Content = "▶", Width = 40 };
        play.Click += async (_, _) => await Play(n, mine, 30, null);
        ToolTip.SetTip(play, "Plays 30 seconds of it (Meda2 ReCore renders it)");
        grid.Children.Add(play);
        var text = new TextBlock { Text = label, VerticalAlignment = VerticalAlignment.Center, Margin = new Thickness(8, 0), TextTrimming = TextTrimming.CharacterEllipsis };
        Grid.SetColumn(text, 1);
        grid.Children.Add(text);
        var wav = new Button { Content = "Save as WAV…" };
        ToolTip.SetTip(wav, "Two minutes of it as a WAV (a reference for a new version of the song)");
        wav.Click += async (_, _) =>
        {
            var file = await StorageProvider.SaveFilePickerAsync(new FilePickerSaveOptions
            {
                Title = $"Song {n:D3} as WAV", SuggestedFileName = $"song_{n:D3}.wav",
                FileTypeChoices = [new FilePickerFileType("WAV") { Patterns = ["*.wav"] }],
            });
            if (file?.TryGetLocalPath() is { } path)
            {
                await Play(n, mine, 120, path);
            }
        };
        Grid.SetColumn(wav, 2);
        grid.Children.Add(wav);
        if (_project.IsMod)
        {
            var replace = new Button { Content = mine ? "Other .ogg…" : "Replace with .ogg…", Margin = new Thickness(6, 0, 0, 0) };
            replace.Click += async (_, _) => await Replace(n);
            Grid.SetColumn(replace, 3);
            grid.Children.Add(replace);
            if (mine)
            {
                var remove = new Button { Content = "Remove", Margin = new Thickness(6, 0, 0, 0) };
                ToolTip.SetTip(remove, n < ModMusic.GameSongs ? "The game's song plays again" : "Takes the song out of the mod");
                remove.Click += (_, _) =>
                {
                    Stop();
                    File.Delete(Path.Combine(MusicDir, ModMusic.FileName(n)));
                    _status($"music/{ModMusic.FileName(n)} removed from the mod.");
                    Fill();
                };
                Grid.SetColumn(remove, 4);
                grid.Children.Add(remove);
            }
        }

        return new Border { Background = mine ? ModBrush : null, CornerRadius = new CornerRadius(4), Padding = new Thickness(4, 2), Child = grid };
    }

    private async Task Replace(int n)
    {
        var files = await StorageProvider.OpenFilePickerAsync(new FilePickerOpenOptions
        {
            Title = $"An .ogg for song {n:D3}", FileTypeFilter = [new FilePickerFileType("Ogg Vorbis") { Patterns = ["*.ogg"] }],
        });
        if (files.Count == 0 || files[0].TryGetLocalPath() is not { } file)
        {
            return;
        }

        if (ModMusic.Check(file) is { } err)
        {
            _status($"{Path.GetFileName(file)}: {err} (an Ogg Vorbis file is needed: export it as .ogg from Audacity, for example)");
            return;
        }

        Stop();
        Directory.CreateDirectory(MusicDir);
        File.Copy(file, Path.Combine(MusicDir, ModMusic.FileName(n)), true);
        _status($"music/{ModMusic.FileName(n)} added to the mod ({(n < ModMusic.GameSongs ? "in place of the game's song" : "a new song")}).");
        Fill();
    }

    /// <summary>Renders <paramref name="seconds"/> of song n with Meda2 ReCore; plays it, or keeps it as <paramref name="saveAs"/>.</summary>
    private async Task Play(int n, bool mine, int seconds, string? saveAs)
    {
        if (!File.Exists(_settings.NativeExe))
        {
            _status($"Meda2 ReCore not found ({_settings.NativeExe}): set \"native_exe\" in the settings.");
            return;
        }

        Stop();
        var temp = Path.Combine(Path.GetTempPath(), "mbstudio-music");
        Directory.CreateDirectory(Path.Combine(temp, "nomods"));
        var wav = saveAs ?? Path.Combine(temp, $"song_{n:D3}_{Environment.TickCount64}.wav");
        var psi = new ProcessStartInfo(_settings.NativeExe)
        {
            WorkingDirectory = Path.GetDirectoryName(_settings.NativeExe)!, UseShellExecute = false, CreateNoWindow = true,
            RedirectStandardError = true, RedirectStandardOutput = true,
            ArgumentList = { "--hidden", "--mute", "--scale", "1", "--mods", Path.Combine(temp, "nomods"), "--song", n.ToString(), "--frames", (seconds * 60).ToString(), "--wav", wav },
        };
        if (mine)
        {
            psi.ArgumentList.Add("--song-mod");
            psi.ArgumentList.Add(_project.Mod!.Root);
        }

        _status($"Song {n:D3}: rendering…");
        try
        {
            using var p = Process.Start(psi)!;
            var err = p.StandardError.ReadToEndAsync();
            _ = p.StandardOutput.ReadToEndAsync();
            using var timeout = new CancellationTokenSource(TimeSpan.FromSeconds(120));
            await p.WaitForExitAsync(timeout.Token);
            if (!File.Exists(wav) || new FileInfo(wav).Length < 1000)
            {
                var said = (await err).Split('\n').Select(l => l.Trim()).LastOrDefault(l => l.Length > 0) ?? "";
                _status($"Song {n:D3}: Meda2 ReCore wrote no sound ({said})");
                return;
            }
        }
        catch (Exception ex) when (ex is System.ComponentModel.Win32Exception or OperationCanceledException)
        {
            _status($"Song {n:D3}: {ex.Message}");
            return;
        }

        if (saveAs is not null)
        {
            _status($"Song {n:D3}: {seconds} s saved as {saveAs}");
            return;
        }

        _playing = wav;
        if (OperatingSystem.IsWindows())
        {
            PlaySound(wav, IntPtr.Zero, SndFilename | SndAsync);
            _status($"Song {n:D3}: playing 30 s (■ Stop)");
        }
        else
        {
            _status($"Song {n:D3}: written to {wav} (playing here is for Windows)");
        }
    }

    private void Stop()
    {
        if (OperatingSystem.IsWindows())
        {
            PlaySound(null, IntPtr.Zero, 0);
        }

        if (_playing is not null)
        {
            try
            {
                File.Delete(_playing);
            }
            catch (IOException)
            {
            }

            _playing = null;
        }
    }

    private const uint SndAsync = 0x0001, SndFilename = 0x00020000;

    [DllImport("winmm.dll", CharSet = CharSet.Unicode)]
    private static extern bool PlaySound(string? sound, IntPtr module, uint flags);
}
