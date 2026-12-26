using System.Text.Json.Nodes;
using Medabots.Data.Database;

namespace Medabots.Data.Project;

/// <summary>data/medabots/NNN_name.json: one Medabot per file (name, and per part its name, model code and 16 stats).</summary>
public sealed class ProjectDatabase
{
    public required MedabotDatabase Bots { get; init; }
    public HashSet<int> Dirty { get; } = [];
    public bool HasChanges => Dirty.Count > 0;

    public static string Dir(string root) => Path.Combine(root, "data", "medabots");

    public static void Write(ReadOnlySpan<byte> rom, string root)
    {
        var db = new ProjectDatabase { Bots = MedabotDatabase.Extract(rom) };
        for (var i = 0; i < db.Bots.Count; i++)
        {
            db.Dirty.Add(i);
        }

        db.Save(root);
    }

    public static ProjectDatabase Load(string root)
    {
        var rom = File.ReadAllBytes(Path.Combine(root, "baserom.gba"));
        if (!Directory.Exists(Dir(root)))
        {
            Write(rom, root);
        }

        var db = new ProjectDatabase { Bots = MedabotDatabase.Extract(rom) };
        foreach (var file in Directory.GetFiles(Dir(root), "*.json").Order(StringComparer.Ordinal))
        {
            db.Bots.FromJson(JsonNode.Parse(File.ReadAllText(file))!, Path.GetFileName(file));
        }

        return db;
    }

    public void Save(string root)
    {
        Directory.CreateDirectory(Dir(root));
        foreach (var id in Dirty)
        {
            // the file name follows the name: drop the old file of this id first
            foreach (var old in Directory.GetFiles(Dir(root), $"{id:D3}_*.json"))
            {
                File.Delete(old);
            }

            File.WriteAllText(Path.Combine(Dir(root), MedabotDatabase.FileName(id, Bots.BotNames.Text(id))),
                Bots.ToJson(id).ToJsonString(MedabotDatabase.Pretty) + "\n");
        }

        Dirty.Clear();
    }
}
