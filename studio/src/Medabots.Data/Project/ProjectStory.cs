using Medabots.Data.Scripts;
using Medabots.Data.Text;

namespace Medabots.Data.Project;

/// <summary>
/// The project's events and messages: data/scripts/NNNN.evt (one map script per file, <see cref="ScriptText"/>; a
/// script that shares its code with an earlier one has no file of its own) and data/text/bank_NN.txt
/// (<see cref="TextBanks"/>). Loading starts from the base ROM's layout and reads the files over it.
/// </summary>
public sealed class ProjectStory
{
    public required ScriptBank Scripts { get; init; }
    public required TextBanks Text { get; init; }
    public HashSet<int> DirtyScripts { get; } = [];
    public HashSet<int> DirtyBanks { get; } = [];
    public bool HasChanges => DirtyScripts.Count > 0 || DirtyBanks.Count > 0;

    public static string ScriptsDir(string root) => Path.Combine(root, "data", "scripts");
    public static string TextDir(string root) => Path.Combine(root, "data", "text");
    public static string ScriptPath(string root, int id) => Path.Combine(ScriptsDir(root), $"{id:D4}.evt");
    public static string BankPath(string root, int bank) => Path.Combine(TextDir(root), TextBanks.FileName(bank));

    /// <summary>Writes every file (a new project, or one made before F4).</summary>
    public static void Write(ReadOnlySpan<byte> rom, string root)
    {
        var story = new ProjectStory { Scripts = ScriptBank.Extract(rom), Text = TextBanks.Extract(rom) };
        Directory.CreateDirectory(ScriptsDir(root));
        Directory.CreateDirectory(TextDir(root));
        foreach (var s in story.Scripts.Scripts.Where(s => s.SharedWith is null))
        {
            story.DirtyScripts.Add(s.Id);
        }

        foreach (var b in story.Text.Banks)
        {
            story.DirtyBanks.Add(b.Index);
        }

        story.Save(root);
    }

    /// <summary>The game's scripts and messages as the ROM has them (a mod's reference: nothing is written).</summary>
    public static ProjectStory FromRom(ReadOnlySpan<byte> rom) => new() { Scripts = ScriptBank.Extract(rom), Text = TextBanks.Extract(rom) };

    public static ProjectStory Load(string root)
    {
        var rom = File.ReadAllBytes(Path.Combine(root, "baserom.gba"));
        if (!Directory.Exists(ScriptsDir(root)) || !Directory.Exists(TextDir(root)))
        {
            Write(rom, root);
        }

        var story = new ProjectStory { Scripts = ScriptBank.Extract(rom), Text = TextBanks.Extract(rom) };
        foreach (var s in story.Scripts.Scripts.Where(s => s.SharedWith is null))
        {
            var path = ScriptPath(root, s.Id);
            if (File.Exists(path))
            {
                var src = File.ReadAllText(path).Replace(((char)13).ToString(), "");
                s.Bytes = ScriptText.Assemble(src, Path.GetFileName(path));
                story._source[s.Id] = src;
            }
        }

        // scripts the game did not have: the next ids, one file each
        for (var id = story.Scripts.Scripts.Count; File.Exists(ScriptPath(root, id)); id++)
        {
            var src = File.ReadAllText(ScriptPath(root, id)).Replace(((char)13).ToString(), "");
            story.Scripts.Add(ScriptText.Assemble(src, Path.GetFileName(ScriptPath(root, id))));
            story._source[id] = src;
        }

        foreach (var b in story.Text.Banks)
        {
            var path = BankPath(root, b.Index);
            if (File.Exists(path))
            {
                TextBanks.Apply(b, File.ReadAllText(path), Path.GetFileName(path));
            }
        }

        return story;
    }

    private readonly Dictionary<int, string> _source = [];

    /// <summary>The text of a script as the user wrote it (labels and comments kept), or its disassembly.</summary>
    public string ScriptSource(int id)
    {
        var owner = Owner(id);
        return _source.TryGetValue(owner.Id, out var s) ? s : ScriptText.Disassemble(owner.Bytes);
    }

    /// <summary>New text for a script (or the one it shares its code with). Throws <see cref="FormatException"/> on errors.</summary>
    public void SetScript(int id, string text)
    {
        var owner = Owner(id);
        owner.Bytes = ScriptText.Assemble(text, $"script {owner.Id}");
        _source[owner.Id] = text.Replace(((char)13).ToString(), "");
        DirtyScripts.Add(owner.Id);
    }

    /// <summary>New text for a message (bank as the script writes it). Throws <see cref="FormatException"/> on errors.</summary>
    public void SetMessage(int scriptBank, int id, string text)
    {
        var bank = Text.Banks[scriptBank - 2];
        var e = bank.Entries[id];
        if (e.SameAs is { } same)
        {
            e = bank.Entries[same];
        }

        if (e.Raw is not null)
        {
            throw new FormatException($"bank {bank.Index} @{id} is not a message");
        }

        e.Bytes = TextCodec.Encode(text, $"bank {bank.Index} @{e.Id}");
        DirtyBanks.Add(bank.Index);
    }

    /// <summary>A new script (the next id): its text, saved as data/scripts/NNNN.evt.</summary>
    public int AddScript(string text)
    {
        var s = Scripts.Add(ScriptText.Assemble(text, "new script"));
        _source[s.Id] = text.Replace(((char)13).ToString(), "");
        DirtyScripts.Add(s.Id);
        return s.Id;
    }

    /// <summary>A new message at the end of a bank (bank as the script writes it); returns its id.</summary>
    public int AddMessage(int scriptBank, string text)
    {
        var bank = Text.Banks[scriptBank - 2];
        var e = bank.Add(TextCodec.Encode(text, $"bank {bank.Index} new"));
        DirtyBanks.Add(bank.Index);
        return e.Id;
    }

    public int MessageCount(int scriptBank) =>
        scriptBank - 2 is var b && b >= 0 && b < Text.Banks.Count ? Text.Banks[b].Entries.Count : 0;

    /// <summary>The script's text (the one it shares its code with, if any).</summary>
    public MapScript Owner(int id)
    {
        var s = Scripts.Scripts[id];
        return s.SharedWith is { } f ? Scripts.Scripts[f] : s;
    }

    public void Save(string root)
    {
        foreach (var id in DirtyScripts)
        {
            File.WriteAllText(ScriptPath(root, id), _source.TryGetValue(id, out var src) ? src : ScriptText.Disassemble(Scripts.Scripts[id].Bytes));
        }

        foreach (var b in DirtyBanks)
        {
            File.WriteAllText(BankPath(root, b), TextBanks.Serialize(Text.Banks[b]));
        }

        DirtyScripts.Clear();
        DirtyBanks.Clear();
    }

    /// <summary>A message for previews: bank as the script writes it (bank byte, 2 = the first table) and id.</summary>
    public string? Message(int scriptBank, int id)
    {
        var b = scriptBank - 2;
        if (b < 0 || b >= Text.Banks.Count || id >= Text.Banks[b].Entries.Count)
        {
            return null;
        }

        var e = Text.Banks[b].Entries[id];
        if (e.SameAs is { } same)
        {
            e = Text.Banks[b].Entries[same];
        }

        return e.Raw is null ? TextCodec.Decode(e.Bytes) : null;
    }
}
